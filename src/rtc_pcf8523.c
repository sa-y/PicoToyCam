#include "rtc_pcf8523.h"

#include <time.h>

#include "app_config.h"
#include "hardware/i2c.h"
#include "pico/aon_timer.h"
#include "pico/stdlib.h"

#define PCF8523_REG_CONTROL_1 0x00u
#define PCF8523_REG_CONTROL_3 0x02u
#define PCF8523_REG_SECONDS 0x03u

#define PCF8523_CTRL1_12_24_BIT (1u << 3) /* 0 = 24-hour mode, 1 = 12-hour */
#define PCF8523_CTRL1_STOP_BIT (1u << 5)
#define PCF8523_CTRL3_PM_MASK 0xE0u /* 000 = standard battery switch-over */
#define PCF8523_SECONDS_OS_BIT (1u << 7)

#define PCF8523_SEC_MASK 0x7Fu
#define PCF8523_MIN_MASK 0x7Fu
#define PCF8523_HOUR_MASK 0x3Fu
#define PCF8523_DAY_MASK 0x3Fu
#define PCF8523_WDAY_MASK 0x07u
#define PCF8523_MONTH_MASK 0x1Fu

#define PCF8523_I2C_TIMEOUT_US 10000

static uint8_t bcd_to_bin(uint8_t val) {
  return (uint8_t)(((val >> 4) * 10u) + (val & 0x0Fu));
}

static uint8_t bin_to_bcd(uint8_t val) {
  return (uint8_t)(((val / 10u) << 4) | (val % 10u));
}

static uint8_t days_in_month(uint16_t year, uint8_t month) {
  static const uint8_t k_days[12] = {31u, 28u, 31u, 30u, 31u, 30u,
                                     31u, 31u, 30u, 31u, 30u, 31u};
  if (month < 1u || month > 12u) {
    return 0u;
  }
  uint8_t d = k_days[month - 1u];
  if (month == 2u &&
      ((year % 4u == 0u && year % 100u != 0u) || (year % 400u == 0u))) {
    d = 29u;
  }
  return d;
}

static uint8_t calc_weekday(uint16_t year, uint8_t month, uint8_t day) {
  static const uint8_t t[12] = {0u, 3u, 2u, 5u, 0u, 3u, 5u, 1u, 4u, 6u, 2u, 4u};
  uint16_t y = year;
  if (month < 3u) {
    y--;
  }
  return (uint8_t)((y + y / 4u - y / 100u + y / 400u + t[month - 1u] + day) %
                   7u);
}

static bool pcf8523_write_reg(uint8_t reg, uint8_t val) {
  uint8_t buf[2] = {reg, val};
  int ret = i2c_write_timeout_us(PCF8523_I2C_PORT, PCF8523_I2C_ADDR, buf, 2,
                                 false, PCF8523_I2C_TIMEOUT_US);
  return ret == 2;
}

static bool pcf8523_write_regs(uint8_t start_reg, const uint8_t *src,
                               size_t len) {
  if (len > 15u) {
    return false;
  }
  uint8_t buf[16];
  buf[0] = start_reg;
  for (size_t i = 0u; i < len; i++) {
    buf[i + 1u] = src[i];
  }
  int ret = i2c_write_timeout_us(PCF8523_I2C_PORT, PCF8523_I2C_ADDR, buf,
                                 len + 1u, false, PCF8523_I2C_TIMEOUT_US);
  return ret == (int)(len + 1u);
}

static bool pcf8523_read_regs(uint8_t start_reg, uint8_t *dst, size_t len) {
  int ret = i2c_write_timeout_us(PCF8523_I2C_PORT, PCF8523_I2C_ADDR, &start_reg,
                                 1, true, PCF8523_I2C_TIMEOUT_US);
  if (ret != 1) {
    return false;
  }
  ret = i2c_read_timeout_us(PCF8523_I2C_PORT, PCF8523_I2C_ADDR, dst, len, false,
                            PCF8523_I2C_TIMEOUT_US);
  return ret == (int)len;
}

static bool pcf8523_enable_battery_switchover(void) {
  uint8_t ctrl3 = 0u;
  if (!pcf8523_read_regs(PCF8523_REG_CONTROL_3, &ctrl3, 1u)) {
    return false;
  }
  if ((ctrl3 & PCF8523_CTRL3_PM_MASK) != 0u) {
    if (!pcf8523_write_reg(PCF8523_REG_CONTROL_3,
                           (uint8_t)(ctrl3 & ~PCF8523_CTRL3_PM_MASK))) {
      return false;
    }
  }
  return true;
}

bool pcf8523_is_valid_time(const pcf8523_time_t *t) {
  if (t == NULL) {
    return false;
  }
  uint8_t max_day = days_in_month(t->year, t->month);
  return t->sec <= 59u && t->min <= 59u && t->hour <= 23u && max_day > 0u &&
         t->day >= 1u && t->day <= max_day && t->wday <= 6u &&
         t->year >= 2000u && t->year <= 2099u;
}

bool pcf8523_init(bool *clock_integrity_lost) {
  if (clock_integrity_lost != NULL) {
    *clock_integrity_lost = false;
  }

  i2c_init(PCF8523_I2C_PORT, PCF8523_I2C_BAUDRATE);
  gpio_set_function(PCF8523_PIN_SDA, GPIO_FUNC_I2C);
  gpio_set_function(PCF8523_PIN_SCL, GPIO_FUNC_I2C);
  gpio_pull_up(PCF8523_PIN_SDA);
  gpio_pull_up(PCF8523_PIN_SCL);

  uint8_t ctrl1 = 0;
  if (!pcf8523_read_regs(PCF8523_REG_CONTROL_1, &ctrl1, 1)) {
    return false;
  }

  /* Ensure STOP bit (bit 5) and 12/24 bit (bit 3) are cleared */
  const uint8_t ctrl1_clear_mask =
      (uint8_t)(PCF8523_CTRL1_STOP_BIT | PCF8523_CTRL1_12_24_BIT);
  if (ctrl1 & ctrl1_clear_mask) {
    if (!pcf8523_write_reg(PCF8523_REG_CONTROL_1,
                           (uint8_t)(ctrl1 & ~ctrl1_clear_mask))) {
      return false;
    }
  }

  if (!pcf8523_enable_battery_switchover()) {
    return false;
  }

  /* Clear oscillator stop (OS) flag in Seconds register if set */
  uint8_t sec = 0;
  if (!pcf8523_read_regs(PCF8523_REG_SECONDS, &sec, 1)) {
    return false;
  }
  if (sec & PCF8523_SECONDS_OS_BIT) {
    if (clock_integrity_lost != NULL) {
      *clock_integrity_lost = true;
    }
    if (!pcf8523_write_reg(PCF8523_REG_SECONDS,
                           (uint8_t)(sec & ~PCF8523_SECONDS_OS_BIT))) {
      return false;
    }
  }

  return true;
}

bool pcf8523_read_time(pcf8523_time_t *time) {
  if (time == NULL) {
    return false;
  }

  uint8_t raw[7] = {0};
  if (!pcf8523_read_regs(PCF8523_REG_SECONDS, raw, sizeof(raw))) {
    return false;
  }

  pcf8523_time_t decoded = {
      .sec = bcd_to_bin(raw[0] & PCF8523_SEC_MASK),
      .min = bcd_to_bin(raw[1] & PCF8523_MIN_MASK),
      .hour = bcd_to_bin(raw[2] & PCF8523_HOUR_MASK),
      .day = bcd_to_bin(raw[3] & PCF8523_DAY_MASK),
      .wday = (uint8_t)(raw[4] & PCF8523_WDAY_MASK),
      .month = bcd_to_bin(raw[5] & PCF8523_MONTH_MASK),
      .year = (uint16_t)(2000u + bcd_to_bin(raw[6])),
  };

  if (!pcf8523_is_valid_time(&decoded)) {
    return false;
  }

  *time = decoded;
  return true;
}

bool pcf8523_set_time(const pcf8523_time_t *time) {
  if (time == NULL) {
    return false;
  }

  pcf8523_time_t normalized = *time;
  normalized.wday = calc_weekday(time->year, time->month, time->day);
  if (!pcf8523_is_valid_time(&normalized)) {
    return false;
  }

  uint8_t ctrl1 = 0u;
  if (!pcf8523_read_regs(PCF8523_REG_CONTROL_1, &ctrl1, 1u)) {
    return false;
  }

  /* Stop timekeeping temporarily while writing all 7 calendar registers */
  uint8_t ctrl1_stopped =
      (uint8_t)((ctrl1 | PCF8523_CTRL1_STOP_BIT) & ~PCF8523_CTRL1_12_24_BIT);
  if (!pcf8523_write_reg(PCF8523_REG_CONTROL_1, ctrl1_stopped)) {
    return false;
  }

  const uint8_t regs[7] = {
      (uint8_t)(bin_to_bcd(normalized.sec) & PCF8523_SEC_MASK), /* OS bit = 0 */
      bin_to_bcd(normalized.min),
      bin_to_bcd(normalized.hour),
      bin_to_bcd(normalized.day),
      (uint8_t)(normalized.wday & PCF8523_WDAY_MASK),
      bin_to_bcd(normalized.month),
      bin_to_bcd((uint8_t)(normalized.year - 2000u)),
  };

  bool ok = pcf8523_write_regs(PCF8523_REG_SECONDS, regs, sizeof(regs)) &&
            pcf8523_enable_battery_switchover();

  /* Resume timekeeping even if register write failed */
  uint8_t ctrl1_running = (uint8_t)(ctrl1_stopped & ~PCF8523_CTRL1_STOP_BIT);
  if (!pcf8523_write_reg(PCF8523_REG_CONTROL_1, ctrl1_running)) {
    return false;
  }

  return ok;
}

void pcf8523_sync_aon_timer(const pcf8523_time_t *time) {
  if (!pcf8523_is_valid_time(time)) {
    return;
  }
  struct tm tm_val = {
      .tm_sec = time->sec,
      .tm_min = time->min,
      .tm_hour = time->hour,
      .tm_mday = time->day,
      .tm_mon = (int)time->month - 1,
      .tm_year = (int)time->year - 1900,
      .tm_wday = (int)calc_weekday(time->year, time->month, time->day),
      .tm_isdst = 0,
  };
  if (aon_timer_is_running()) {
    aon_timer_set_time_calendar(&tm_val);
  } else {
    aon_timer_start_calendar(&tm_val);
  }
}
