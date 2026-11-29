#ifndef RTC_PCF8523_H
#define RTC_PCF8523_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
  uint8_t sec;
  uint8_t min;
  uint8_t hour;
  uint8_t day;
  uint8_t wday;
  uint8_t month;
  uint16_t year;
} pcf8523_time_t;

/**
 * Initialize I2C0 and probe the PCF8523 RTC.
 * Ensures 24-hour mode and clears STOP / oscillator-stop (OS) flags so
 * timekeeping runs. If clock_integrity_lost is non-NULL, sets it to true when
 * the OS flag was set (indicating the stored time may be invalid).
 * Returns true if the RTC responded on I2C0, false otherwise.
 */
bool pcf8523_init(bool *clock_integrity_lost);

/**
 * Validate calendar and time fields (including leap-year day-of-month bounds).
 */
bool pcf8523_is_valid_time(const pcf8523_time_t *time);

/**
 * Read and validate the current date/time from the PCF8523.
 * Returns true on success with valid calendar fields.
 */
bool pcf8523_read_time(pcf8523_time_t *time);

/**
 * Write date/time to the PCF8523 atomically (stopping/restarting oscillator
 * gate), computing weekday automatically and enabling standard battery
 * switch-over mode.
 */
bool pcf8523_set_time(const pcf8523_time_t *time);

/**
 * Synchronize RP2040's always-on timer (FatFs timestamp source) from time.
 */
void pcf8523_sync_aon_timer(const pcf8523_time_t *time);

#endif /* RTC_PCF8523_H */
