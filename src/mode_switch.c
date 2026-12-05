#include "mode_switch.h"

#include "hardware/gpio.h"
#include "pico/stdlib.h"
#include "serial_input.h"

static app_mode_t g_current_mode = APP_MODE_VAL_CAPTURE;

/* SW_MODE (MODE_SWITCH_GPIO): closed selects the viewer mode */
static bool g_mode_sw_last_raw = false;
static bool g_mode_sw_active = false;
static absolute_time_t g_mode_sw_raw_change;

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
/* SW_SHUTTER (MODE_SHUTTER_SWITCH_GPIO): closed selects the shutter mode */
static bool g_shutter_sw_last_raw = false;
static bool g_shutter_sw_active = false;
static absolute_time_t g_shutter_sw_raw_change;

static app_mode_t g_serial_mode = APP_MODE_VAL_CAPTURE;
static bool g_serial_override = false;

static app_mode_t mode_from_switches(void) {
  if (g_mode_sw_active) {
    return APP_MODE_VAL_VIEWER;
  }
  if (g_shutter_sw_active) {
    return APP_MODE_VAL_SHUTTER;
  }
  return (app_mode_t)APP_DEFAULT_MODE;
}
#endif

static app_mode_t next_mode_in_cycle(app_mode_t mode) {
  switch (mode) {
    case APP_MODE_VAL_SHUTTER:
      return APP_MODE_VAL_VIEWER;
    case APP_MODE_VAL_VIEWER:
      return APP_MODE_VAL_CAPTURE;
    case APP_MODE_VAL_CAPTURE:
    default:
      return APP_MODE_VAL_SHUTTER;
  }
}

/*
 * Debounce one switch input: the raw level must stay unchanged for
 * MODE_SWITCH_DEBOUNCE_MS before the debounced state is updated.
 * Returns true when the debounced state changed.
 */
static bool debounce_switch(bool raw, bool *last_raw, bool *active,
                            absolute_time_t *raw_change,
                            absolute_time_t now) {
  if (raw != *last_raw) {
    *last_raw = raw;
    *raw_change = now;
    return false;
  }
  if (raw != *active && absolute_time_diff_us(*raw_change, now) >=
                            (int64_t)MODE_SWITCH_DEBOUNCE_MS * 1000) {
    *active = raw;
    return true;
  }
  return false;
}

static void init_switch_pin(uint gpio, bool *last_raw, bool *active,
                            absolute_time_t *raw_change,
                            absolute_time_t now) {
  gpio_init(gpio);
  gpio_set_dir(gpio, GPIO_IN);
  gpio_pull_up(gpio);

  bool raw = !gpio_get(gpio);
  *last_raw = raw;
  *active = raw;
  *raw_change = now;
}

void mode_switch_init(void) {
  absolute_time_t now = get_absolute_time();

  init_switch_pin(MODE_SWITCH_GPIO, &g_mode_sw_last_raw, &g_mode_sw_active,
                  &g_mode_sw_raw_change, now);

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  init_switch_pin(MODE_SHUTTER_SWITCH_GPIO, &g_shutter_sw_last_raw,
                  &g_shutter_sw_active, &g_shutter_sw_raw_change, now);

  g_serial_override = false;
  g_serial_mode = mode_from_switches();
  g_current_mode = g_serial_mode;
#else
  g_current_mode = (app_mode_t)APP_DEFAULT_MODE;
#endif
}

bool mode_switch_poll(app_mode_t *out_mode) {
  absolute_time_t now = get_absolute_time();
  bool switch_changed = false;

  switch_changed |=
      debounce_switch(!gpio_get(MODE_SWITCH_GPIO), &g_mode_sw_last_raw,
                      &g_mode_sw_active, &g_mode_sw_raw_change, now);

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  switch_changed |=
      debounce_switch(!gpio_get(MODE_SHUTTER_SWITCH_GPIO), &g_shutter_sw_last_raw,
                      &g_shutter_sw_active, &g_shutter_sw_raw_change, now);
#endif

  serial_input_poll();
  serial_mode_cmd_t cmd = serial_input_take_mode_cmd();
  bool key_used = false;
  app_mode_t next_mode = g_current_mode;

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  /* Moving a switch cancels a serial mode override. */
  if (switch_changed) {
    g_serial_override = false;
  }
  next_mode = g_serial_override ? g_serial_mode : mode_from_switches();
#else
  /* Tact switch: each press steps to the next mode. */
  if (switch_changed && g_mode_sw_active) {
    next_mode = next_mode_in_cycle(next_mode);
  }
#endif

  switch (cmd) {
    case SERIAL_MODE_CMD_CYCLE:
      next_mode = next_mode_in_cycle(next_mode);
      key_used = true;
      break;
    case SERIAL_MODE_CMD_CAPTURE:
      next_mode = APP_MODE_VAL_CAPTURE;
      key_used = true;
      break;
    case SERIAL_MODE_CMD_SHUTTER:
      next_mode = APP_MODE_VAL_SHUTTER;
      key_used = true;
      break;
    case SERIAL_MODE_CMD_VIEWER:
      next_mode = APP_MODE_VAL_VIEWER;
      key_used = true;
      break;
    case SERIAL_MODE_CMD_NONE:
    default:
      break;
  }

#if MODE_SWITCH_TYPE == MODE_SWITCH_LEVEL
  if (key_used) {
    g_serial_override = true;
    g_serial_mode = next_mode;
  }
#else
  (void)key_used;
#endif

  bool changed = (next_mode != g_current_mode);
  g_current_mode = next_mode;

  if (out_mode != NULL) {
    *out_mode = next_mode;
  }
  return changed;
}

app_mode_t mode_switch_get_mode(void) { return g_current_mode; }

const char *mode_switch_name(app_mode_t mode) {
  switch (mode) {
    case APP_MODE_VAL_SHUTTER:
      return "SHUTTER";
    case APP_MODE_VAL_VIEWER:
      return "VIEWER";
    case APP_MODE_VAL_CAPTURE:
    default:
      return "CAPTURE";
  }
}
