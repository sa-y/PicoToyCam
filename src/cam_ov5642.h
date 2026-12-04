#ifndef CAM_OV5642_H
#define CAM_OV5642_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Maximum accepted JPEG payload size in the ArduChip FIFO (512 KB - 1).
 * Note: The ArduChip FIFO_SIZE1..3 registers span 23 bits (0x7FFFFF), but
 * Arducam Mini 5MP Plus FIFO buffer capacity is treated as 512 KB here to
 * reject corrupted or overflowing frames.
 */
#define OV5642_MAX_FIFO_SIZE 0x7FFFFu

typedef enum {
  OV5642_RES_320x240 = 0,
  OV5642_RES_640x480,
  OV5642_RES_1024x768,
  OV5642_RES_1280x960,
  OV5642_RES_1600x1200,
  OV5642_RES_2048x1536,
  OV5642_RES_2592x1944,
  OV5642_RES_COUNT,
} ov5642_resolution_t;

typedef enum {
  ARDUCAM_CAPTURE_OK = 0,
  ARDUCAM_CAPTURE_ERR_TIMEOUT,
  ARDUCAM_CAPTURE_ERR_FIFO,
  ARDUCAM_CAPTURE_ERR_JPEG_INVALID,
  ARDUCAM_CAPTURE_ERR_WRITE,
} arducam_capture_status_t;

/**
 * Callback invoked to consume chunks of JPEG data streamed from the FIFO.
 * Must return true if all len bytes were written successfully.
 */
typedef bool (*arducam_write_cb_t)(const uint8_t *data, size_t len, void *ctx);

/**
 * Return a human-readable string (e.g. "1600x1200") for the given resolution.
 */
const char *arducam_ov5642_resolution_str(ov5642_resolution_t res);

/**
 * Select the capture resolution and JPEG quality scale used by the next
 * configuration pass. Takes effect on the next arducam_ov5642_init() call.
 * Out-of-range resolutions fall back to 1600x1200.
 */
void arducam_ov5642_set_config(ov5642_resolution_t resolution,
                               uint8_t jpeg_quality);

/**
 * Return the currently selected resolution / JPEG quality scale.
 */
ov5642_resolution_t arducam_ov5642_get_resolution(void);
uint8_t arducam_ov5642_get_jpeg_quality(void);

/**
 * Initialize SPI1, I2C1, ArduChip CPLD, and OV5642 sensor in JPEG mode
 * using the selected resolution and JPEG quality (see arducam_ov5642_set_config).
 * Safe to call repeatedly for recovery; bus/GPIO setup is performed once.
 * Returns true if SPI communication and OV5642 chip ID check succeed.
 */
bool arducam_ov5642_init(void);

/**
 * Trigger a single frame capture and stream the framed JPEG payload (SOI..EOI)
 * from the ArduChip FIFO to write_cb.
 * Writes the total byte count to *bytes_written (if non-NULL).
 */
arducam_capture_status_t arducam_ov5642_capture(arducam_write_cb_t write_cb,
                                                void *ctx,
                                                uint32_t *bytes_written);

#endif /* CAM_OV5642_H */
