#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#include "app_config.h"
#include "cam_ov5642.h"
#include "mode_switch.h"
#include "photo_storage.h"
#include "rtc_pcf8523.h"
#include "serial_input.h"
#include "shutter_button.h"
#include "web_server.h"
#include "wifi_manager.h"
#include "hardware/gpio.h"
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

#if STATUS_LED_GPIO < 0
static bool g_led_available = false;
#endif

static void set_led(bool on) {
#if STATUS_LED_GPIO >= 0
#if STATUS_LED_ACTIVE_LOW
  gpio_put(STATUS_LED_GPIO, on ? 0 : 1);
#else
  gpio_put(STATUS_LED_GPIO, on ? 1 : 0);
#endif
#else
  if (g_led_available) {
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, on ? 1 : 0);
  }
#endif
}

static void led_init(void) {
#if STATUS_LED_GPIO >= 0
  gpio_init(STATUS_LED_GPIO);
  set_led(false);
  gpio_set_dir(STATUS_LED_GPIO, GPIO_OUT);
#endif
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

/* Restart the minute boundary tracking after leaving the capture loop. */
static void scheduler_resync(capture_scheduler_t *sched) {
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

/*
 * Make sure the camera is initialized with the resolution and JPEG quality
 * configured for the given mode (CAM_SHUTTER_* for shutter capture,
 * CAM_TIMER_* otherwise). Reinitializes the sensor when the mode config differs
 * from the active one. Returns false if the mode changed while retrying.
 */
static bool ensure_camera_ready(app_mode_t mode, bool *cam_ready) {
  bool shutter_mode = (mode == APP_MODE_VAL_SHUTTER);
  ov5642_resolution_t resolution =
      shutter_mode ? CAM_SHUTTER_RESOLUTION : CAM_TIMER_RESOLUTION;
  uint8_t quality =
      shutter_mode ? CAM_SHUTTER_JPEG_QUALITY : CAM_TIMER_JPEG_QUALITY;

  if (*cam_ready && arducam_ov5642_get_resolution() == resolution &&
      arducam_ov5642_get_jpeg_quality() == quality) {
    return true;
  }

  arducam_ov5642_set_config(resolution, quality);
  *cam_ready = false;

  while (!arducam_ov5642_init()) {
    printf("Arducam OV5642 init failed. Retrying...\n");
    blink_error(LED_ERR_CAM_INIT);
    if (!sleep_ms_check_mode(INIT_RETRY_DELAY_MS, mode)) {
      return false;
    }
  }
  printf("Arducam OV5642 initialized (%s JPEG, quality 0x%02x).\n",
         arducam_ov5642_resolution_str(resolution), quality);
  *cam_ready = true;
  return true;
}

/* Capture one frame and store it on the SD card, with LED indication. */
static photo_save_result_t take_photo(photo_storage_state_t *state,
                                      const photo_date_t *date) {
  set_led(true);
  photo_save_result_t res = photo_storage_save_capture(state, date);
  set_led(false);
  return res;
}

static void handle_capture_result(photo_save_result_t res,
                                  unsigned int *consecutive_cam_errors) {
  if (res == PHOTO_SAVE_OK) {
    *consecutive_cam_errors = 0;
    return;
  }

  blink_error(LED_ERR_CAPTURE);

  if (res == PHOTO_SAVE_ERR_CAMERA) {
    (*consecutive_cam_errors)++;
    if (*consecutive_cam_errors >= CAM_REINIT_FAILURE_THRESHOLD) {
      printf("Camera failed %u times consecutively; reinitializing...\n",
             *consecutive_cam_errors);
      if (arducam_ov5642_init()) {
        printf("Arducam OV5642 reinitialized.\n");
        *consecutive_cam_errors = 0;
      }
    }
  } else {
    *consecutive_cam_errors = 0;
  }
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

/*
 * SHUTTER mode: take exactly one photo per shutter button press using the
 * CAM_SHUTTER_* resolution / JPEG quality. The button has to be released
 * between shots. Returns when the mode switch leaves APP_MODE_VAL_SHUTTER.
 */
static void run_shutter_mode(photo_storage_state_t *storage_state,
                             bool *cam_ready,
                             unsigned int *consecutive_cam_errors) {
  printf("Entering SHUTTER mode (button on GP%d, serial key '%c')...\n",
         SHUTTER_GPIO, SHUTTER_SERIAL_KEY);
  if (!ensure_camera_ready(APP_MODE_VAL_SHUTTER, cam_ready)) {
    printf("Exited SHUTTER mode.\n");
    return;
  }
  /* Ignore held buttons or serial triggers sent before the camera was ready. */
  shutter_flush();
  serial_input_flush_shutter();

  while (true) {
    app_mode_t cur;
    mode_switch_poll(&cur);
    if (cur != APP_MODE_VAL_SHUTTER) {
      break;
    }

    if (!ensure_camera_ready(cur, cam_ready)) {
      break;
    }

    bool by_button = shutter_poll();
    bool by_serial = serial_input_take_shutter_cmd();
    if (!by_button && !by_serial) {
      sleep_ms(SHUTTER_POLL_STEP_MS);
      continue;
    }

    printf("Shutter triggered (%s).\n", by_button ? "button" : "serial");

    photo_date_t shot_date = {0};
    pcf8523_time_t now;
    if (pcf8523_read_time(&now)) {
      shot_date = photo_date_from_rtc(&now);
      pcf8523_sync_aon_timer(&now);
    } else {
      printf("Warning: PCF8523 time unavailable, saving under /%s/%s.\n",
             PHOTO_DCIM_DIR, PHOTO_FALLBACK_DATE_DIR);
    }

    char target_path[64];
    photo_storage_format_next_path(storage_state, target_path,
                                   sizeof(target_path));

    photo_save_result_t res = take_photo(storage_state, &shot_date);
    handle_capture_result(res, consecutive_cam_errors);
    printf("%s %s\n", res == PHOTO_SAVE_OK ? "Saved" : "Capture failed:",
           target_path);

    /* Require a fresh trigger; drop inputs made during capture. */
    shutter_flush();
    serial_input_flush_shutter();
  }

  printf("Exited SHUTTER mode.\n");
}

int main(void) {
  stdio_init_all();
  sleep_ms(USB_ENUM_DELAY_MS); /* Brief delay for USB CDC enumeration */
  printf("PicoToyCam starting...\n");

  bool cyw43_ok = (cyw43_arch_init_with_country(WIFI_COUNTRY_CODE) == 0);
  if (!cyw43_ok) {
    printf("Warning: CYW43 init failed; Wi-Fi will be unavailable.\n");
  }
#if STATUS_LED_GPIO < 0
  g_led_available = cyw43_ok;
#endif

  led_init();
#if STATUS_LED_GPIO >= 0
  printf("Status LED: GP%d (active-%s)\n", STATUS_LED_GPIO,
         STATUS_LED_ACTIVE_LOW ? "low" : "high");
#else
  printf("Status LED: onboard CYW43 LED\n");
#endif

  /* Quick startup blink */
  set_led(true);
  sleep_ms(STARTUP_BLINK_MS);
  set_led(false);

  mode_switch_init();
  shutter_init();
  printf("Initial mode: %s (select switches on GP%d/GP%d, default=%s)\n",
         mode_switch_name(mode_switch_get_mode()), MODE_SWITCH_GPIO,
         MODE_SHUTTER_SWITCH_GPIO,
         mode_switch_name((app_mode_t)APP_DEFAULT_MODE));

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
      scheduler_resync(&scheduler);
      photo_storage_state_init(&storage_state);
      continue;
    }

    if (cur == APP_MODE_VAL_SHUTTER) {
      run_shutter_mode(&storage_state, &cam_ready, &consecutive_cam_errors);
      /* Avoid an immediate shot when the timer mode is re-entered. */
      scheduler_resync(&scheduler);
      continue;
    }

    if (!ensure_camera_ready(cur, &cam_ready)) {
      continue;
    }

    printf("Waiting for :00 second...\n");
    photo_date_t shot_date;
    if (!scheduler_wait_next_shot(&scheduler, &shot_date)) {
      continue;
    }

    photo_save_result_t res = take_photo(&storage_state, &shot_date);
    handle_capture_result(res, &consecutive_cam_errors);
  }

  return 0;
}
