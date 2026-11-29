#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <time.h>

#include "app_config.h"
#include "cam_ov5642.h"
#include "photo_storage.h"
#include "rtc_pcf8523.h"
#include "pico/aon_timer.h"
#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

/* Application timing and LED blink patterns */
#define USB_ENUM_DELAY_MS 1500
#define STARTUP_BLINK_MS 200
#define ERROR_BLINK_MS 120
#define INIT_RETRY_DELAY_MS 5000
#define RTC_POLL_INTERVAL_MS 200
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

static void sync_aon_timer_from_rtc(const pcf8523_time_t *t) {
  struct tm tm_val = {
      .tm_sec = t->sec,
      .tm_min = t->min,
      .tm_hour = t->hour,
      .tm_mday = t->day,
      .tm_mon = (int)t->month - 1,
      .tm_year = (int)t->year - 1900,
      .tm_wday = t->wday,
      .tm_isdst = 0,
  };
  if (aon_timer_is_running()) {
    aon_timer_set_time_calendar(&tm_val);
  } else {
    aon_timer_start_calendar(&tm_val);
  }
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
      sync_aon_timer_from_rtc(&t);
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

static void scheduler_wait_next_shot(capture_scheduler_t *sched,
                                     photo_date_t *out_date) {
  if (out_date != NULL) {
    *out_date = (photo_date_t){0};
  }

  if (!sched->rtc_ok) {
    sleep_until(sched->next_fallback_shot);
    sched->next_fallback_shot =
        delayed_by_ms(sched->next_fallback_shot, CAPTURE_INTERVAL_MS);
    return;
  }

  absolute_time_t deadline = make_timeout_time_ms(RTC_WAIT_TIMEOUT_MS);
  pcf8523_time_t now;
  while (!time_reached(deadline)) {
    if (pcf8523_read_time(&now)) {
      if ((int)now.min != sched->last_shot_min &&
          (now.sec == 0 || sched->last_shot_min != -1)) {
        sched->last_shot_min = (int)now.min;
        sync_aon_timer_from_rtc(&now);
        if (out_date != NULL) {
          *out_date = photo_date_from_rtc(&now);
        }
        return;
      }
    }
    sleep_ms(RTC_POLL_INTERVAL_MS);
  }

  printf("Warning: RTC wait timed out, triggering fallback capture.\n");
  if (out_date != NULL && pcf8523_read_time(&now)) {
    *out_date = photo_date_from_rtc(&now);
  }
}

int main(void) {
  stdio_init_all();
  sleep_ms(USB_ENUM_DELAY_MS); /* Brief delay for USB CDC enumeration */
  printf("PicoToyCam starting...\n");

  if (cyw43_arch_init() == 0) {
    g_led_available = true;
  }

  /* Quick startup blink */
  set_led(true);
  sleep_ms(STARTUP_BLINK_MS);
  set_led(false);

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

  /* Initialize Arducam Mini 5MP Plus (OV5642) */
  while (!arducam_ov5642_init()) {
    printf("Arducam OV5642 init failed. Retrying...\n");
    blink_error(LED_ERR_CAM_INIT);
    sleep_ms(INIT_RETRY_DELAY_MS);
  }
  printf("Arducam OV5642 initialized (%s JPEG).\n",
         arducam_ov5642_resolution_str(CAM_DEFAULT_RESOLUTION));

  /* Reset fallback timer right before entering the capture loop */
  scheduler.next_fallback_shot = make_timeout_time_ms(CAPTURE_INTERVAL_MS);

  unsigned int consecutive_cam_errors = 0;

  while (true) {
    printf("Waiting for :00 second...\n");
    photo_date_t shot_date;
    scheduler_wait_next_shot(&scheduler, &shot_date);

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
