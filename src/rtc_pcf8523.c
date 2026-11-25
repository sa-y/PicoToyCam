#include "rtc_pcf8523.h"

#include "app_config.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define PCF8523_REG_CONTROL_1 0x00u
#define PCF8523_REG_SECONDS 0x03u

#define PCF8523_CTRL1_12_24_BIT (1u << 3) /* 0 = 24-hour mode, 1 = 12-hour */
#define PCF8523_CTRL1_STOP_BIT (1u << 5)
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

static bool pcf8523_time_is_valid(const pcf8523_time_t *t) {
  return t->sec <= 59u && t->min <= 59u && t->hour <= 23u && t->day >= 1u &&
         t->day <= 31u && t->wday <= 6u && t->month >= 1u && t->month <= 12u &&
         t->year >= 2000u && t->year <= 2099u;
}

static bool pcf8523_write_reg(uint8_t reg, uint8_t val) {
  uint8_t buf[2] = {reg, val};
  int ret = i2c_write_timeout_us(PCF8523_I2C_PORT, PCF8523_I2C_ADDR, buf, 2,
                                 false, PCF8523_I2C_TIMEOUT_US);
  return ret == 2;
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

  if (!pcf8523_time_is_valid(&decoded)) {
    return false;
  }

  *time = decoded;
  return true;
}
