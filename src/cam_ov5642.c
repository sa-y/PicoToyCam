#include "cam_ov5642.h"

#include <stdio.h>

#include "app_config.h"
#include "cam_ov5642_regs.h"
#include "hardware/i2c.h"
#include "hardware/spi.h"
#include "pico/stdlib.h"

/* ArduChip register definitions */
#define ARDUCHIP_TEST1 0x00u
#define ARDUCHIP_FRAMES 0x01u
#define ARDUCHIP_TIM 0x03u
#define VSYNC_LEVEL_MASK 0x02u

#define ARDUCHIP_FIFO 0x04u
#define FIFO_CLEAR_MASK 0x01u
#define FIFO_START_MASK 0x02u

#define ARDUCHIP_RESET 0x07u
#define ARDUCHIP_RESET_CPLD_MASK 0x80u
#define ARDUCHIP_TEST_PATTERN 0x55u

#define ARDUCHIP_TRIG 0x41u
#define CAP_DONE_MASK 0x08u

#define FIFO_SIZE1 0x42u
#define FIFO_SIZE2 0x43u
#define FIFO_SIZE3 0x44u
#define FIFO_SIZE_MASK 0x07FFFFFu /* 23-bit ArduChip FIFO counter width */

#define BURST_FIFO_READ 0x3Cu
#define WRITE_BIT 0x80u

/* Timing & buffer constants */
#define CAPTURE_TIMEOUT_MS 5000
#define CAPTURE_POLL_INTERVAL_MS 5
#define FIFO_CHUNK_SIZE 4096
#define CAM_I2C_TIMEOUT_US 10000
#define CAM_INIT_MAX_ATTEMPTS 5
#define CAM_INIT_RETRY_DELAY_MS 200
#define CAM_CPLD_RESET_DELAY_MS 100
#define CAM_SENSOR_SETTLE_DELAY_MS 100
#define CAM_AE_AWB_STABILIZE_MS 1000

/* JPEG markers */
#define JPEG_MARKER_PREFIX 0xFFu
#define JPEG_MARKER_SOI 0xD8u
#define JPEG_MARKER_EOI 0xD9u

typedef struct {
  const char *name;
  const struct sensor_reg *regs;
} resolution_entry_t;

static const resolution_entry_t k_resolutions[OV5642_RES_COUNT] = {
    [OV5642_RES_320x240] = {"320x240", ov5642_320x240},
    [OV5642_RES_640x480] = {"640x480", ov5642_640x480},
    [OV5642_RES_1024x768] = {"1024x768", ov5642_1024x768},
    [OV5642_RES_1280x960] = {"1280x960", ov5642_1280x960},
    [OV5642_RES_1600x1200] = {"1600x1200", ov5642_1600x1200},
    [OV5642_RES_2048x1536] = {"2048x1536", ov5642_2048x1536},
    [OV5642_RES_2592x1944] = {"2592x1944", ov5642_2592x1944},
};

typedef struct {
  bool found_soi;
  bool found_eoi;
  bool has_prev_byte;
  uint8_t prev_byte;
  uint32_t total_written;
} jpeg_stream_filter_t;

static bool s_bus_initialized = false;
static ov5642_resolution_t s_resolution = CAM_TIMER_RESOLUTION;
static uint8_t s_jpeg_quality = CAM_TIMER_JPEG_QUALITY;

static inline void cs_low(void) { gpio_put(CAM_PIN_CS, 0); }

static inline void cs_high(void) { gpio_put(CAM_PIN_CS, 1); }

static uint8_t arducam_read_reg(uint8_t addr) {
  uint8_t reg = addr & 0x7Fu;
  uint8_t val = 0;
  cs_low();
  spi_write_blocking(CAM_SPI_PORT, &reg, 1);
  spi_read_blocking(CAM_SPI_PORT, 0x00, &val, 1);
  cs_high();
  return val;
}

static void arducam_write_reg(uint8_t addr, uint8_t data) {
  uint8_t buf[2] = {(uint8_t)(addr | WRITE_BIT), data};
  cs_low();
  spi_write_blocking(CAM_SPI_PORT, buf, 2);
  cs_high();
}

static uint32_t arducam_read_fifo_length(void) {
  uint32_t len1 = arducam_read_reg(FIFO_SIZE1);
  uint32_t len2 = arducam_read_reg(FIFO_SIZE2);
  uint32_t len3 = arducam_read_reg(FIFO_SIZE3) & 0x7Fu;
  return ((len3 << 16) | (len2 << 8) | len1) & FIFO_SIZE_MASK;
}

static bool wr_sensor_reg16_8(uint16_t reg_id, uint8_t reg_dat) {
  uint8_t buf[3] = {
      (uint8_t)((reg_id >> 8) & 0xFFu),
      (uint8_t)(reg_id & 0xFFu),
      reg_dat,
  };
  int ret = i2c_write_timeout_us(CAM_I2C_PORT, OV5642_I2C_ADDR, buf, 3, false,
                                 CAM_I2C_TIMEOUT_US);
  if (reg_id == OV5642_REG_SYS_CTRL0 &&
      (reg_dat & OV5642_SYS_CTRL0_SW_RESET) != 0) {
    sleep_ms(5);
  }
  return ret == 3;
}

static bool rd_sensor_reg16_8(uint16_t reg_id, uint8_t *reg_dat) {
  uint8_t buf[2] = {
      (uint8_t)((reg_id >> 8) & 0xFFu),
      (uint8_t)(reg_id & 0xFFu),
  };
  if (i2c_write_timeout_us(CAM_I2C_PORT, OV5642_I2C_ADDR, buf, 2, true,
                           CAM_I2C_TIMEOUT_US) != 2) {
    return false;
  }
  return i2c_read_timeout_us(CAM_I2C_PORT, OV5642_I2C_ADDR, reg_dat, 1, false,
                             CAM_I2C_TIMEOUT_US) == 1;
}

static bool wr_sensor_regs16_8(const struct sensor_reg reglist[]) {
  for (size_t i = 0;; i++) {
    uint16_t reg_addr = reglist[i].reg;
    uint8_t reg_val = reglist[i].val;
    if (reg_addr == SENSOR_REG_TERM_16BIT && reg_val == SENSOR_VAL_TERM_8BIT) {
      break;
    }
    if (!wr_sensor_reg16_8(reg_addr, reg_val)) {
      return false;
    }
  }
  return true;
}

static const struct sensor_reg *
get_resolution_reglist(ov5642_resolution_t res) {
  if ((unsigned)res < OV5642_RES_COUNT) {
    return k_resolutions[res].regs;
  }
  return k_resolutions[OV5642_RES_1600x1200].regs;
}

const char *arducam_ov5642_resolution_str(ov5642_resolution_t res) {
  if ((unsigned)res < OV5642_RES_COUNT) {
    return k_resolutions[res].name;
  }
  return "unknown";
}

void arducam_ov5642_set_config(ov5642_resolution_t resolution,
                               uint8_t jpeg_quality) {
  if ((unsigned)resolution >= OV5642_RES_COUNT) {
    resolution = CAM_TIMER_RESOLUTION;
  }
  s_resolution = resolution;
  s_jpeg_quality = jpeg_quality;
}

ov5642_resolution_t arducam_ov5642_get_resolution(void) { return s_resolution; }

uint8_t arducam_ov5642_get_jpeg_quality(void) { return s_jpeg_quality; }

static void arducam_bus_init(void) {
  if (s_bus_initialized) {
    return;
  }

  /* Initialize I2C1 for OV5642 SCCB */
  i2c_init(CAM_I2C_PORT, CAM_I2C_BAUDRATE);
  gpio_set_function(CAM_PIN_SDA, GPIO_FUNC_I2C);
  gpio_set_function(CAM_PIN_SCL, GPIO_FUNC_I2C);
  gpio_pull_up(CAM_PIN_SDA);
  gpio_pull_up(CAM_PIN_SCL);

  /* Initialize SPI1 for ArduChip */
  spi_init(CAM_SPI_PORT, CAM_SPI_BAUDRATE);
  gpio_set_function(CAM_PIN_MISO, GPIO_FUNC_SPI);
  gpio_set_function(CAM_PIN_SCK, GPIO_FUNC_SPI);
  gpio_set_function(CAM_PIN_MOSI, GPIO_FUNC_SPI);

  gpio_init(CAM_PIN_CS);
  gpio_set_dir(CAM_PIN_CS, GPIO_OUT);
  cs_high();

  s_bus_initialized = true;
}

static bool arducam_reset_and_check_spi(void) {
  /* Reset the ArduChip CPLD */
  arducam_write_reg(ARDUCHIP_RESET, ARDUCHIP_RESET_CPLD_MASK);
  sleep_ms(CAM_CPLD_RESET_DELAY_MS);
  arducam_write_reg(ARDUCHIP_RESET, 0x00);
  sleep_ms(CAM_CPLD_RESET_DELAY_MS);

  for (int attempt = 0; attempt < CAM_INIT_MAX_ATTEMPTS; attempt++) {
    arducam_write_reg(ARDUCHIP_TEST1, ARDUCHIP_TEST_PATTERN);
    if (arducam_read_reg(ARDUCHIP_TEST1) == ARDUCHIP_TEST_PATTERN) {
      return true;
    }
    sleep_ms(CAM_INIT_RETRY_DELAY_MS);
  }

  printf("Arducam SPI interface check failed!\n");
  return false;
}

static bool ov5642_verify_chip_id(void) {
  uint8_t vid = 0;
  uint8_t pid = 0;

  for (int attempt = 0; attempt < CAM_INIT_MAX_ATTEMPTS; attempt++) {
    if (wr_sensor_reg16_8(OV5642_REG_BANK_SELECT, 0x01) &&
        rd_sensor_reg16_8(OV5642_CHIPID_HIGH, &vid) &&
        rd_sensor_reg16_8(OV5642_CHIPID_LOW, &pid) &&
        vid == OV5642_CHIPID_HIGH_EXPECTED &&
        pid == OV5642_CHIPID_LOW_EXPECTED) {
      return true;
    }
    sleep_ms(CAM_INIT_RETRY_DELAY_MS);
  }

  printf("OV5642 not detected (vid=0x%02x, pid=0x%02x)\n", vid, pid);
  return false;
}

static bool ov5642_configure_jpeg(void) {
  if (!wr_sensor_reg16_8(OV5642_REG_SYS_CTRL0, OV5642_SYS_CTRL0_SW_RESET) ||
      !wr_sensor_regs16_8(OV5642_QVGA_Preview)) {
    printf("OV5642 preview config failed!\n");
    return false;
  }
  sleep_ms(CAM_SENSOR_SETTLE_DELAY_MS);

  if (!wr_sensor_regs16_8(OV5642_JPEG_Capture_QSXGA) ||
      !wr_sensor_regs16_8(get_resolution_reglist(s_resolution))) {
    printf("OV5642 JPEG capture config failed!\n");
    return false;
  }
  sleep_ms(CAM_SENSOR_SETTLE_DELAY_MS);

  if (!wr_sensor_reg16_8(OV5642_REG_TIMING_TC_REG18,
                         OV5642_TIMING_TC_REG18_JPEG) ||
      !wr_sensor_reg16_8(OV5642_REG_ARRAY_CTRL01,
                         OV5642_ARRAY_CTRL01_DEFAULT) ||
      !wr_sensor_reg16_8(OV5642_REG_TIMING_HS_LOW,
                         OV5642_TIMING_HS_LOW_DEFAULT) ||
      !wr_sensor_reg16_8(OV5642_REG_JPEG_CTRL07, s_jpeg_quality)) {
    printf("OV5642 register tuning failed!\n");
    return false;
  }

  arducam_write_reg(ARDUCHIP_TIM, VSYNC_LEVEL_MASK); /* VSYNC active HIGH */
  sleep_ms(CAM_AE_AWB_STABILIZE_MS); /* Allow AE/AWB to stabilize */

  arducam_write_reg(ARDUCHIP_FIFO, FIFO_CLEAR_MASK);
  arducam_write_reg(ARDUCHIP_FRAMES, 0x00); /* Capture 1 frame */

  return true;
}

bool arducam_ov5642_init(void) {
  arducam_bus_init();

  if (!arducam_reset_and_check_spi()) {
    return false;
  }
  if (!ov5642_verify_chip_id()) {
    return false;
  }
  return ov5642_configure_jpeg();
}

static bool arducam_trigger_and_wait_capture(void) {
  /* Clear FIFO write-done flag and trigger single-frame capture */
  arducam_write_reg(ARDUCHIP_FIFO, FIFO_CLEAR_MASK);
  arducam_write_reg(ARDUCHIP_FIFO, FIFO_START_MASK);

  absolute_time_t deadline = make_timeout_time_ms(CAPTURE_TIMEOUT_MS);
  while (!time_reached(deadline)) {
    if (arducam_read_reg(ARDUCHIP_TRIG) & CAP_DONE_MASK) {
      return true;
    }
    sleep_ms(CAPTURE_POLL_INTERVAL_MS);
  }

  printf("Capture timeout!\n");
  arducam_write_reg(ARDUCHIP_FIFO, FIFO_CLEAR_MASK);
  return false;
}

static bool jpeg_stream_process_chunk(jpeg_stream_filter_t *filter,
                                      const uint8_t *chunk, size_t len,
                                      arducam_write_cb_t write_cb, void *ctx) {
  size_t write_start = 0;
  size_t write_end = len;

  for (size_t i = 0; i < len; i++) {
    uint8_t cur = chunk[i];
    if (!filter->found_soi) {
      if (filter->has_prev_byte && filter->prev_byte == JPEG_MARKER_PREFIX &&
          cur == JPEG_MARKER_SOI) {
        filter->found_soi = true;
        if (i == 0) {
          /* Leading 0xFF was the last byte of the previous chunk */
          uint8_t prefix = JPEG_MARKER_PREFIX;
          if (!write_cb(&prefix, 1, ctx)) {
            return false;
          }
          filter->total_written += 1;
          write_start = 0;
        } else {
          write_start = i - 1;
        }
      }
    } else if (filter->prev_byte == JPEG_MARKER_PREFIX &&
               cur == JPEG_MARKER_EOI) {
      filter->found_eoi = true;
      write_end = i + 1;
      break;
    }

    filter->prev_byte = cur;
    filter->has_prev_byte = true;
  }

  if (filter->found_soi && write_end > write_start) {
    size_t span = write_end - write_start;
    if (!write_cb(&chunk[write_start], span, ctx)) {
      return false;
    }
    filter->total_written += (uint32_t)span;
  }

  return true;
}

arducam_capture_status_t arducam_ov5642_capture(arducam_write_cb_t write_cb,
                                                void *ctx,
                                                uint32_t *bytes_written) {
  if (bytes_written != NULL) {
    *bytes_written = 0;
  }
  if (write_cb == NULL) {
    return ARDUCAM_CAPTURE_ERR_WRITE;
  }

  if (!arducam_trigger_and_wait_capture()) {
    return ARDUCAM_CAPTURE_ERR_TIMEOUT;
  }

  uint32_t length = arducam_read_fifo_length();
  if (length == 0 || length >= OV5642_MAX_FIFO_SIZE) {
    printf("Invalid FIFO length: %lu\n", (unsigned long)length);
    arducam_write_reg(ARDUCHIP_FIFO, FIFO_CLEAR_MASK);
    return ARDUCAM_CAPTURE_ERR_FIFO;
  }

  static uint8_t chunk_buf[FIFO_CHUNK_SIZE];
  jpeg_stream_filter_t filter = {0};
  uint32_t remaining = length;
  arducam_capture_status_t status = ARDUCAM_CAPTURE_OK;

  cs_low();
  uint8_t burst_cmd = BURST_FIFO_READ;
  spi_write_blocking(CAM_SPI_PORT, &burst_cmd, 1);

  while (remaining > 0 && !filter.found_eoi) {
    uint32_t to_read =
        (remaining > FIFO_CHUNK_SIZE) ? FIFO_CHUNK_SIZE : remaining;
    spi_read_blocking(CAM_SPI_PORT, 0x00, chunk_buf, to_read);
    remaining -= to_read;

    if (!jpeg_stream_process_chunk(&filter, chunk_buf, to_read, write_cb,
                                   ctx)) {
      status = ARDUCAM_CAPTURE_ERR_WRITE;
      break;
    }
  }
  cs_high();

  arducam_write_reg(ARDUCHIP_FIFO, FIFO_CLEAR_MASK);

  if (status == ARDUCAM_CAPTURE_OK && (!filter.found_soi || !filter.found_eoi)) {
    printf("Invalid JPEG stream (SOI=%d, EOI=%d, FIFO=%lu)\n",
           filter.found_soi, filter.found_eoi, (unsigned long)length);
    status = ARDUCAM_CAPTURE_ERR_JPEG_INVALID;
  }

  if (bytes_written != NULL) {
    *bytes_written = filter.total_written;
  }
  return status;
}
