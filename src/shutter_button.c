#include "shutter_button.h"

#include "app_config.h"
#include "hardware/gpio.h"
#include "pico/stdlib.h"

static bool g_last_raw = false;
static bool g_pressed = false;
static bool g_reported = false;
static absolute_time_t g_last_raw_change;
static absolute_time_t g_cooldown_until;

void shutter_init(void) {
  gpio_init(SHUTTER_GPIO);
  gpio_set_dir(SHUTTER_GPIO, GPIO_IN);
  gpio_pull_up(SHUTTER_GPIO);
  sleep_ms(2);

  absolute_time_t now = get_absolute_time();
  bool raw = !gpio_get(SHUTTER_GPIO);

  /* A button that is already held at boot is ignored until it is released. */
  g_last_raw = raw;
  g_pressed = raw;
  g_reported = raw;
  g_last_raw_change = now;
  g_cooldown_until = now;
}

bool shutter_poll(void) {
  absolute_time_t now = get_absolute_time();
  bool raw = !gpio_get(SHUTTER_GPIO);

  if (raw != g_last_raw) {
    g_last_raw = raw;
    g_last_raw_change = now;
    return false;
  }
  if (raw == g_pressed) {
    return false;
  }
  if (absolute_time_diff_us(g_last_raw_change, now) <
      (int64_t)SHUTTER_DEBOUNCE_MS * 1000) {
    return false;
  }

  g_pressed = raw;

  if (!raw) {
    g_reported = false; /* Released: the next press is accepted */
    return false;
  }

  if (g_reported || !time_reached(g_cooldown_until)) {
    return false;
  }

  g_reported = true;
  g_cooldown_until = make_timeout_time_ms(SHUTTER_COOLDOWN_MS);
  return true;
}

bool shutter_is_pressed(void) { return g_pressed; }

void shutter_flush(void) {
  absolute_time_t now = get_absolute_time();
  bool raw = !gpio_get(SHUTTER_GPIO);

  g_last_raw = raw;
  g_pressed = raw;
  g_reported = raw;
  g_last_raw_change = now;
  g_cooldown_until = make_timeout_time_ms(SHUTTER_COOLDOWN_MS);
}
