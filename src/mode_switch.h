#ifndef MODE_SWITCH_H
#define MODE_SWITCH_H

#include <stdbool.h>

#include "app_config.h"

typedef enum {
  APP_MODE_VAL_CAPTURE = APP_MODE_CAPTURE,
  APP_MODE_VAL_SHUTTER = APP_MODE_SHUTTER,
  APP_MODE_VAL_VIEWER = APP_MODE_VIEWER,
} app_mode_t;

/**
 * Initialize the mode select switch GPIO(s) with internal pull-ups and read
 * the initial switch positions.
 */
void mode_switch_init(void);

/**
 * Poll the mode select switches (debounced) and the serial console
 * ('m' cycles CAPTURE -> SHUTTER -> VIEWER, 'c'/'s'/'v' select a mode).
 * Returns true if the mode changed. The current mode is written to
 * *out_mode when it is non-NULL.
 */
bool mode_switch_poll(app_mode_t *out_mode);

/**
 * Return the current mode without polling the inputs.
 */
app_mode_t mode_switch_get_mode(void);

/**
 * Return a human readable mode name ("CAPTURE", "SHUTTER" or "VIEWER").
 */
const char *mode_switch_name(app_mode_t mode);

#endif /* MODE_SWITCH_H */
