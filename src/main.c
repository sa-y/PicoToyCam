#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "app_config.h"
#include "cam_ov5642.h"
#include "mode_switch.h"
#include "photo_storage.h"
#include "rtc_pcf8523.h"
#include "web_server.h"
#include "wifi_manager.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

/* Application timing and LED blink patterns */
#define USB_ENUM_DELAY_MS 1500
#define STARTUP_BLINK_MS 200
#define ERROR_BLINK_MS 120
#define INIT_RETRY_DELAY_MS 5000
#define RTC_POLL_INTERVAL_MS 200
#define MODE_POLL_STEP_MS 50
#define VIEWER_CONNECT_BLINK_MS 150
#define CAM_REINIT_FAILURE_THRESHOLD 3

typedef enum {
  LED_ERR_CAPTURE = 2,
  LED_ERR_SD_MOUNT = 3,
  LED_ERR_CAM_INIT = 5,
} led_error_pattern_t;

typedef struct {
  bool rtc_ok;
  int last_shot_min;
  absolute_time_t next_fallback_shot;
} capture_scheduler_t;

static bool g_led_available = false;

static void set_led(bool on) {
  if (g_led_available) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on ? 1 : 0);
  }
}

static void blink_error(led_error_pattern_t count) {
  for (int i = 0; i < (int)count; i++) {
    set_led(true);
    sleep_ms(ERROR_BLINK_MS);
    set_led(false);
    sleep_ms(ERROR_BLINK_MS);
  }
}

static bool sleep_ms_check_mode(uint32_t ms, app_mode_t expected_mode) {
  absolute_time_t until = make_timeout_time_ms(ms);
  while (!time_reached(until)) {
    app_mode_t cur;
    mode_switch_poll(&cur);
    if (cur != expected_mode) {
      return false;
    }
    sleep_ms(MODE_POLL_STEP_MS);
  }
  return true;
}

static photo_date_t photo_date_from_rtc(const pcf8523_time_t *t) {
  photo_date_t d = {
      .year = t->year,
      .month = t->month,
      .day = t->day,
      .valid = true,
  };
  return d;
}

static void scheduler_init(capture_scheduler_t *sched,
                           photo_date_t *out_initial_date) {
  sched->rtc_ok = false;
  sched->last_shot_min = -1;
  if (out_initial_date != NULL) {
    *out_initial_date = (photo_date_t){0};
  }

  bool clock_integrity_lost = false;
  if (pcf8523_init(&clock_integrity_lost)) {
    sched->rtc_ok = true;
    if (clock_integrity_lost) {
      printf("Warning: PCF8523 oscillator stop flag was set; RTC time may be "
             "uninitialized.\n");
    }
    pcf8523_time_t t;
    if (pcf8523_read_time(&t)) {
      printf("PCF8523 RTC ready: %04u-%02u-%02u %02u:%02u:%02u\n", t.year,
             t.month, t.day, t.hour, t.min, t.sec);
      pcf8523_sync_aon_timer(&t);
      if (out_initial_date != NULL) {
        *out_initial_date = photo_date_from_rtc(&t);
      }
      if (t.sec != 0) {
        sched->last_shot_min = (int)t.min;
      }
    } else {
      printf("Warning: PCF8523 returned invalid time.\n");
    }
  } else {
    printf("Warning: PCF8523 RTC not found, falling back to %d ms timer\n",
           CAPTURE_INTERVAL_MS);
  }

  sched->next_fallback_shot = make_timeout_time_ms(CAPTURE_INTERVAL_MS);
}

static void scheduler_resync_after_viewer(capture_scheduler_t *sched) {
  sched->last_shot_min = -1;
  pcf8523_time_t t;
  if (pcf8523_read_time(&t)) {
    sched->rtc_ok = true;
    pcf8523_sync_aon_timer(&t);
    if (t.sec != 0) {
      sched->last_shot_min = (int)t.min;
    }
  }
  sched->next_fallback_shot = make_timeout_time_ms(CAPTURE_INTERVAL_MS);
}

static bool scheduler_wait_next_shot(capture_scheduler_t *sched,
                                     photo_date_t *out_date) {
  if (out_date != NULL) {
    *out_date = (photo_date_t){0};
  }

  if (!sched->rtc_ok) {
    while (!time_reached(sched->next_fallback_shot)) {
      app_mode_t cur;
      mode_switch_poll(&cur);
      if (cur != APP_MODE_VAL_CAPTURE) {
        return false;
      }
      sleep_ms(MODE_POLL_STEP_MS);
    }
    sched->next_fallback_shot =
        delayed_by_ms(sched->next_fallback_shot, CAPTURE_INTERVAL_MS);
    return true;
  }

  absolute_time_t deadline = make_timeout_time_ms(RTC_WAIT_TIMEOUT_MS);
  absolute_time_t next_rtc_poll = get_absolute_time();
  pcf8523_time_t now;

  while (!time_reached(deadline)) {
    app_mode_t cur;
    mode_switch_poll(&cur);
    if (cur != APP_MODE_VAL_CAPTURE) {
      return false;
    }

    if (time_reached(next_rtc_poll)) {
      next_rtc_poll = make_timeout_time_ms(RTC_POLL_INTERVAL_MS);
      if (pcf8523_read_time(&now)) {
        if ((int)now.min != sched->last_shot_min &&
            (now.sec == 0 || sched->last_shot_min != -1)) {
          sched->last_shot_min = (int)now.min;
          pcf8523_sync_aon_timer(&now);
          if (out_date != NULL) {
            *out_date = photo_date_from_rtc(&now);
          }
          return true;
        }
      }
    }

    sleep_ms(MODE_POLL_STEP_MS);
  }

  printf("Warning: RTC wait timed out, triggering fallback capture.\n");
  if (out_date != NULL && pcf8523_read_time(&now)) {
    *out_date = photo_date_from_rtc(&now);
  }
  return true;
}

static bool ensure_camera_initialized(bool *cam_ready) {
  if (*cam_ready) {
    return true;
  }
  while (!arducam_ov5642_init()) {
    printf("Arducam OV5642 init failed. Retrying...\n");
    blink_error(LED_ERR_CAM_INIT);
    if (!sleep_ms_check_mode(INIT_RETRY_DELAY_MS, APP_MODE_VAL_CAPTURE)) {
      return false;
    }
  }
  printf("Arducam OV5642 initialized (%s JPEG).\n",
         arducam_ov5642_resolution_str(CAM_DEFAULT_RESOLUTION));
  *cam_ready = true;
  return true;
}

static bool viewer_abort_check(void) {
  static absolute_time_t next_blink;
  static bool led_on = false;

  if (time_reached(next_blink)) {
    led_on = !led_on;
    set_led(led_on);
    next_blink = make_timeout_time_ms(VIEWER_CONNECT_BLINK_MS);
  }

  app_mode_t cur;
  mode_switch_poll(&cur);
  return cur != APP_MODE_VAL_VIEWER;
}

static void update_viewer_led(wifi_state_t st) {
  uint32_t ms = to_ms_since_boot(get_absolute_time());
  bool on = false;
  if (st == WIFI_STATE_STA_READY) {
    on = (ms % 1000u) < 100u;
  } else if (st == WIFI_STATE_AP_READY) {
    uint32_t phase = ms % 1500u;
    on = (phase < 100u) || (phase >= 250u && phase < 350u);
  }
  set_led(on);
}

static void run_viewer_mode(void) {
  printf("Entering VIEWER mode...\n");
  if (wifi_manager_start(viewer_abort_check)) {
    if (!web_server_start()) {
      printf("Error: Web server failed to start.\n");
    }
    while (true) {
      wifi_manager_poll();
      update_viewer_led(wifi_manager_get_state());

      app_mode_t cur;
      mode_switch_poll(&cur);
      if (cur != APP_MODE_VAL_VIEWER) {
        break;
      }
      cyw43_arch_wait_for_work_until(make_timeout_time_ms(5));
    }
    web_server_stop();
  }
  wifi_manager_stop();
  set_led(false);
  printf("Exited VIEWER mode.\n");
}

int main(void) {
  stdio_init_all();
  sleep_ms(USB_ENUM_DELAY_MS); /* Brief delay for USB CDC enumeration */
  printf("PicoToyCam starting...\n");

  if (cyw43_arch_init_with_country(WIFI_COUNTRY_CODE) == 0) {
    g_led_available = true;
  }

  /* Quick startup blink */
  set_led(true);
  sleep_ms(STARTUP_BLINK_MS);
  set_led(false);

  mode_switch_init();
  printf("Initial mode: %s (GPIO%d, default=%s)\n",
         mode_switch_get_mode() == APP_MODE_VAL_VIEWER ? "VIEWER" : "CAPTURE",
         MODE_SWITCH_GPIO,
         APP_DEFAULT_MODE == APP_MODE_VIEWER ? "VIEWER" : "CAPTURE");

  /* Initialize PCF8523 RTC and capture scheduler */
  capture_scheduler_t scheduler;
  photo_date_t initial_date;
  scheduler_init(&scheduler, &initial_date);

  /* Mount microSD card */
  while (!photo_storage_mount()) {
    printf("Retrying microSD mount...\n");
    blink_error(LED_ERR_SD_MOUNT);
    sleep_ms(INIT_RETRY_DELAY_MS);
  }
  printf("microSD mounted.\n");

  photo_storage_state_t storage_state;
  photo_storage_state_init(&storage_state);
  photo_index_result_t idx_res =
      photo_storage_prepare_date(&storage_state, &initial_date);
  if (idx_res == PHOTO_INDEX_OK) {
    char next_path[64];
    photo_storage_format_next_path(&storage_state, next_path,
                                   sizeof(next_path));
    printf("Next photo path: %s\n", next_path);
  } else if (idx_res == PHOTO_INDEX_FULL) {
    printf("Warning: All photo indices for current date are already used!\n");
  } else {
    printf("Warning: Failed to scan /DCIM directory; will retry on capture.\n");
  }

  bool cam_ready = false;
  unsigned int consecutive_cam_errors = 0;

  /* Reset fallback timer right before entering the main loop */
  scheduler.next_fallback_shot = make_timeout_time_ms(CAPTURE_INTERVAL_MS);

  while (true) {
    app_mode_t cur;
    mode_switch_poll(&cur);

    if (cur == APP_MODE_VAL_VIEWER) {
      run_viewer_mode();
      scheduler_resync_after_viewer(&scheduler);
      photo_storage_state_init(&storage_state);
      continue;
    }

    if (!ensure_camera_initialized(&cam_ready)) {
      continue;
    }

    printf("Waiting for :00 second...\n");
    photo_date_t shot_date;
    if (!scheduler_wait_next_shot(&scheduler, &shot_date)) {
      continue;
    }

    set_led(true);
    photo_save_result_t res =
        photo_storage_save_capture(&storage_state, &shot_date);
    set_led(false);

    if (res == PHOTO_SAVE_OK) {
      consecutive_cam_errors = 0;
      continue;
    }

    blink_error(LED_ERR_CAPTURE);

    if (res == PHOTO_SAVE_ERR_CAMERA) {
      consecutive_cam_errors++;
      if (consecutive_cam_errors >= CAM_REINIT_FAILURE_THRESHOLD) {
        printf("Camera failed %u times consecutively; reinitializing...\n",
               consecutive_cam_errors);
        if (arducam_ov5642_init()) {
          printf("Arducam OV5642 reinitialized.\n");
          consecutive_cam_errors = 0;
        }
      }
    } else {
      consecutive_cam_errors = 0;
    }
  }

  return 0;
}
