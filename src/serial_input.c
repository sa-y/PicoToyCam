#include "serial_input.h"

#include <stdio.h>

#include "app_config.h"
#include "pico/stdlib.h"

#define SERIAL_INPUT_POLL_MAX_BYTES 64

static serial_mode_cmd_t g_pending_mode_cmd = SERIAL_MODE_CMD_NONE;
static bool g_pending_shutter = false;
static bool g_shutter_cooldown_active = false;
static absolute_time_t g_shutter_cooldown_until;

static bool shutter_cooldown_elapsed(void) {
  if (!g_shutter_cooldown_active) {
    return true;
  }
  if (time_reached(g_shutter_cooldown_until)) {
    g_shutter_cooldown_active = false;
    return true;
  }
  return false;
}

void serial_input_poll(void) {
  for (int i = 0; i < SERIAL_INPUT_POLL_MAX_BYTES; i++) {
    int key = getchar_timeout_us(0);
    if (key == PICO_ERROR_TIMEOUT) {
      break;
    }

    switch (key) {
      case 'm':
        g_pending_mode_cmd = SERIAL_MODE_CMD_CYCLE;
        break;
      case 'c':
        g_pending_mode_cmd = SERIAL_MODE_CMD_CAPTURE;
        break;
      case 's':
        g_pending_mode_cmd = SERIAL_MODE_CMD_SHUTTER;
        break;
      case 'v':
        g_pending_mode_cmd = SERIAL_MODE_CMD_VIEWER;
        break;
      case SHUTTER_SERIAL_KEY:
        if (shutter_cooldown_elapsed()) {
          g_pending_shutter = true;
        }
        break;
      default:
        break;
    }
  }
}

serial_mode_cmd_t serial_input_take_mode_cmd(void) {
  serial_mode_cmd_t cmd = g_pending_mode_cmd;
  g_pending_mode_cmd = SERIAL_MODE_CMD_NONE;
  return cmd;
}

bool serial_input_take_shutter_cmd(void) {
  if (!g_pending_shutter) {
    return false;
  }
  g_pending_shutter = false;

  if (!shutter_cooldown_elapsed()) {
    return false;
  }

  g_shutter_cooldown_until = make_timeout_time_ms(SHUTTER_COOLDOWN_MS);
  g_shutter_cooldown_active = true;
  return true;
}

void serial_input_flush_shutter(void) {
  /* Drain incoming bytes first so a mode key sent during capture survives. */
  serial_input_poll();
  g_pending_shutter = false;
  g_shutter_cooldown_until = make_timeout_time_ms(SHUTTER_COOLDOWN_MS);
  g_shutter_cooldown_active = true;
}
