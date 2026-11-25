#ifndef CAM_OV5642_REGS_H
#define CAM_OV5642_REGS_H

#include <stdint.h>

/* Register table entry for OV5642 initialization sequences */
struct sensor_reg {
  uint16_t reg;
  uint8_t val;
};

#define SENSOR_REG_TERM_16BIT 0xFFFFu
#define SENSOR_VAL_TERM_8BIT 0xFFu

/* OV5642 register addresses */
#define OV5642_REG_BANK_SELECT 0x00FFu
#define OV5642_REG_SYS_CTRL0 0x3008u
#define OV5642_SYS_CTRL0_SW_RESET 0x80u

#define OV5642_CHIPID_HIGH 0x300Au
#define OV5642_CHIPID_LOW 0x300Bu
#define OV5642_CHIPID_HIGH_EXPECTED 0x56u
#define OV5642_CHIPID_LOW_EXPECTED 0x42u

#define OV5642_REG_ARRAY_CTRL01 0x3621u
#define OV5642_REG_TIMING_HS_LOW 0x3801u
#define OV5642_REG_TIMING_TC_REG18 0x3818u
#define OV5642_REG_JPEG_CTRL07 0x4407u /* Quantization scale (quality) */

/* Default post-configuration tuning values */
#define OV5642_TIMING_TC_REG18_JPEG 0xA8u /* Mirror off, compression enabled */
#define OV5642_ARRAY_CTRL01_DEFAULT 0x10u /* Horizontal binning / array ctrl */
#define OV5642_TIMING_HS_LOW_DEFAULT 0xB0u /* Horizontal start low byte */

extern const struct sensor_reg OV5642_QVGA_Preview[];
extern const struct sensor_reg OV5642_JPEG_Capture_QSXGA[];

extern const struct sensor_reg ov5642_320x240[];
extern const struct sensor_reg ov5642_640x480[];
extern const struct sensor_reg ov5642_1024x768[];
extern const struct sensor_reg ov5642_1280x960[];
extern const struct sensor_reg ov5642_1600x1200[];
extern const struct sensor_reg ov5642_2048x1536[];
extern const struct sensor_reg ov5642_2592x1944[];

#endif /* CAM_OV5642_REGS_H */
