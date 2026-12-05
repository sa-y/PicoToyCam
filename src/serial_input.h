#ifndef SERIAL_INPUT_H
#define SERIAL_INPUT_H

#include <stdbool.h>

typedef enum {
  SERIAL_MODE_CMD_NONE = 0,
  SERIAL_MODE_CMD_CYCLE,   /* 'm' */
  SERIAL_MODE_CMD_CAPTURE, /* 'c' */
  SERIAL_MODE_CMD_SHUTTER, /* 's' */
  SERIAL_MODE_CMD_VIEWER,  /* 'v' */
} serial_mode_cmd_t;

/**
 * Drain available bytes from USB CDC stdin and buffer the latest mode/shutter
 * commands. Unrecognized characters (including '\r' and '\n') are discarded.
 */
void serial_input_poll(void);

/**
 * Return and clear the pending mode command, or SERIAL_MODE_CMD_NONE if none.
 */
serial_mode_cmd_t serial_input_take_mode_cmd(void);

/**
 * Return true once if a serial shutter command is pending and the cooldown has
 * elapsed, clearing the pending flag and starting a new cooldown window.
 */
bool serial_input_take_shutter_cmd(void);

/**
 * Drain incoming serial bytes, discard any pending shutter command, and start
 * a new cooldown window while preserving any mode switch command.
 */
void serial_input_flush_shutter(void);

#endif /* SERIAL_INPUT_H */
