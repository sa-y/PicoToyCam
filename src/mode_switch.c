#include "mode_switch.h"

#include <stdio.h>

#include "hardware/gpio.h"
#include "pico/stdlib.h"

static app_mode_t g_current_mode = (app_mode_t)APP_DEFAULT_MODE;
static bool g_debounced_active = false;
static bool g_last_raw_active = false;
static absolute_time_t g_last_raw_change;

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
static bool g_serial_override = false;
#endif

static app_mode_t alternate_mode(app_mode_t mode) {
  return (mode == APP_MODE_VAL_CAPTURE) ? APP_MODE_VAL_VIEWER
                                        : APP_MODE_VAL_CAPTURE;
}

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
static app_mode_t mode_from_level(bool active) {
  app_mode_t def_mode = (app_mode_t)APP_DEFAULT_MODE;
  return active ? alternate_mode(def_mode) : def_mode;
}
#endif

void mode_switch_init(void) {
  gpio_init(MODE_SWITCH_GPIO);
  gpio_set_dir(MODE_SWITCH_GPIO, GPIO_IN);
  gpio_pull_up(MODE_SWITCH_GPIO);
  sleep_ms(2);

  bool active = !gpio_get(MODE_SWITCH_GPIO);
  g_debounced_active = active;
  g_last_raw_active = active;
  g_last_raw_change = get_absolute_time();

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  g_serial_override = false;
  g_current_mode = mode_from_level(active);
#else
  g_current_mode = (app_mode_t)APP_DEFAULT_MODE;
#endif
}

bool mode_switch_poll(app_mode_t *out_mode) {
  app_mode_t next_mode = g_current_mode;

  bool raw_active = !gpio_get(MODE_SWITCH_GPIO);
  absolute_time_t now = get_absolute_time();

  if (raw_active != g_last_raw_active) {
    g_last_raw_active = raw_active;
    g_last_raw_change = now;
  } else if (raw_active != g_debounced_active &&
             absolute_time_diff_us(g_last_raw_change, now) >=
                 (int64_t)MODE_SWITCH_DEBOUNCE_MS * 1000) {
    g_debounced_active = raw_active;
#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
    g_serial_override = false;
    next_mode = mode_from_level(g_debounced_active);
#else
    if (g_debounced_active) {
      next_mode = alternate_mode(g_current_mode);
    }
#endif
  }

  int ch = getchar_timeout_us(0);
  if (ch == 'm' || ch == 'M') {
    next_mode = alternate_mode(next_mode);
#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
    g_serial_override = (next_mode != mode_from_level(g_debounced_active));
#endif
  }

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  if (!g_serial_override) {
    next_mode = mode_from_level(g_debounced_active);
  }
#endif

  bool changed = (next_mode != g_current_mode);
  g_current_mode = next_mode;

  if (out_mode != NULL) {
    *out_mode = g_current_mode;
  }
  return changed;
}

app_mode_t mode_switch_get_mode(void) { return g_current_mode; }
