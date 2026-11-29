#ifndef MODE_SWITCH_H
#define MODE_SWITCH_H

#include <stdbool.h>

#include "app_config.h"

typedef enum {
  APP_MODE_VAL_CAPTURE = APP_MODE_CAPTURE,
  APP_MODE_VAL_VIEWER = APP_MODE_VIEWER,
} app_mode_t;

/**
 * Initialize the mode switch GPIO (internal pull-up) and initial mode state.
 */
void mode_switch_init(void);

/**
 * Poll the mode switch (with debounce) and USB serial ('m'/'M' toggle).
 * Returns true if the active mode changed since the previous poll.
 */
bool mode_switch_poll(app_mode_t *out_mode);

/**
 * Return the current active application mode.
 */
app_mode_t mode_switch_get_mode(void);

#endif /* MODE_SWITCH_H */
