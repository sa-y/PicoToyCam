#ifndef SHUTTER_BUTTON_H
#define SHUTTER_BUTTON_H

#include <stdbool.h>

/**
 * Initialize the shutter button input (SHUTTER_GPIO, internal pull-up,
 * button wired to GND).
 */
void shutter_init(void);

/**
 * Poll the shutter button (debounced). Returns true exactly once per press:
 * the button has to be released before the next press is reported.
 * Call it on every iteration of the capture loop.
 */
bool shutter_poll(void);

/**
 * Return the debounced pressed state of the button.
 */
bool shutter_is_pressed(void);

/**
 * Drop any pending press, e.g. after a capture finished while the button was
 * still held down. The next accepted press requires a release first, and is
 * ignored until SHUTTER_COOLDOWN_MS has elapsed.
 */
void shutter_flush(void);

#endif /* SHUTTER_BUTTON_H */
