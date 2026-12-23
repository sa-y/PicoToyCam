#ifndef APP_CONFIG_H
#define APP_CONFIG_H

/*
 * ============================================================================
 * Hardware Pinout & Bus Configuration
 * ============================================================================
 * Adafruit PiCowbell Adalogger uses SPI0 (microSD) and I2C0 (PCF8523 RTC).
 * Arducam Mini 5MP Plus (OV5642) is connected to SPI1 and I2C1.
 */

/* --- microSD Card (SPI0 on PiCowbell Adalogger) --- */
#define SD_SPI_PORT spi0
#define SD_PIN_MISO 16
#define SD_PIN_CS 17
#define SD_PIN_SCK 18
#define SD_PIN_MOSI 19
#define SD_SPI_BAUDRATE (15625 * 1000) /* ~15.6 MHz */

/* --- PCF8523 RTC (I2C0 on PiCowbell Adalogger) --- */
#define PCF8523_I2C_PORT i2c0
#define PCF8523_PIN_SDA 4
#define PCF8523_PIN_SCL 5
#define PCF8523_I2C_ADDR 0x68
#define PCF8523_I2C_BAUDRATE (100 * 1000) /* 100 kHz */

/* --- Arducam Mini 5MP Plus OV5642 (SPI1 & I2C1) --- */
#define CAM_SPI_PORT spi1
#define CAM_PIN_SCK 10
#define CAM_PIN_MOSI 11
#define CAM_PIN_MISO 12
#define CAM_PIN_CS 13
#define CAM_SPI_BAUDRATE (4 * 1000 * 1000) /* 4 MHz */

#define CAM_I2C_PORT i2c1
#define CAM_PIN_SDA 6
#define CAM_PIN_SCL 7
#define OV5642_I2C_ADDR 0x3C
#define CAM_I2C_BAUDRATE (100 * 1000) /* 100 kHz */

/*
 * ============================================================================
 * Application & Camera Capture Settings
 * ============================================================================
 */
#ifndef CAM_DEFAULT_RESOLUTION
#define CAM_DEFAULT_RESOLUTION OV5642_RES_1600x1200
#endif

/* JPEG quantization scale (0x02=high, 0x04=normal, 0x08=low) */
#ifndef CAM_DEFAULT_JPEG_QUALITY
#define CAM_DEFAULT_JPEG_QUALITY 0x04u
#endif

/* Resolution / JPEG scale used in timer capture mode */
#ifndef CAM_TIMER_RESOLUTION
#define CAM_TIMER_RESOLUTION CAM_DEFAULT_RESOLUTION
#endif
#ifndef CAM_TIMER_JPEG_QUALITY
#define CAM_TIMER_JPEG_QUALITY CAM_DEFAULT_JPEG_QUALITY
#endif

/* Resolution / JPEG scale used in shutter button capture mode.
 * The ArduChip FIFO guard (OV5642_MAX_FIFO_SIZE) rejects frames of 512 KB or
 * more, so the high resolution default pairs with the lower quality setting. */
#ifndef CAM_SHUTTER_RESOLUTION
#define CAM_SHUTTER_RESOLUTION OV5642_RES_2592x1944
#endif
#ifndef CAM_SHUTTER_JPEG_QUALITY
#define CAM_SHUTTER_JPEG_QUALITY 0x08u
#endif

#define PHOTO_DCIM_DIR "DCIM"
#define PHOTO_FALLBACK_DATE_DIR "00000000"
#define PHOTO_PREFIX "IMG_"
#define PHOTO_EXT ".JPG"
#define PHOTO_INDEX_DIGITS 4u
#define PHOTO_MAX_INDEX 9999u

/* Max photos per date folder before rolling over to YYYYMMDD_02.._99 */
#ifndef PHOTO_MAX_FILES_PER_DIR
#define PHOTO_MAX_FILES_PER_DIR 1000u
#endif
#define PHOTO_MAX_DIR_PARTS 99u

#define CAPTURE_INTERVAL_MS (60 * 1000)
#define RTC_WAIT_TIMEOUT_MS (65 * 1000)

/*
 * ============================================================================
 * Operation Mode & Mode Switch Settings
 * ============================================================================
 * Both mode select switches are wired between the GPIO and GND and use the
 * internal pull-up, so a closed switch means "selected" and an unwired pin
 * means "not selected".
 *
 *   SW_MODE (GP15)  SW_SHUTTER (GP21)  Selected mode
 *   open            open               APP_DEFAULT_MODE (CAPTURE by default)
 *   open            closed             APP_MODE_SHUTTER
 *   closed          (don't care)       APP_MODE_VIEWER
 *
 * Note: GP15 is shared with the optional SD card detect jumper ("SD Det") on
 * the Adafruit PiCowbell Adalogger. Keep that jumper open.
 */
#define APP_MODE_CAPTURE 0 /* Timer capture every minute at :00 */
#define APP_MODE_SHUTTER 1 /* Single capture triggered by the shutter button */
#define APP_MODE_VIEWER 2  /* Wi-Fi web viewer */

#ifndef APP_DEFAULT_MODE
#define APP_DEFAULT_MODE APP_MODE_CAPTURE
#endif

#define MODE_SWITCH_LEVEL 0
#define MODE_SWITCH_TOGGLE 1

#ifndef MODE_SWITCH_TYPE
#define MODE_SWITCH_TYPE MODE_SWITCH_LEVEL
#endif

#ifndef MODE_SWITCH_GPIO
#define MODE_SWITCH_GPIO 15
#endif
#ifndef MODE_SHUTTER_SWITCH_GPIO
#define MODE_SHUTTER_SWITCH_GPIO 21
#endif
#define MODE_SWITCH_DEBOUNCE_MS 50

/*
 * ============================================================================
 * Shutter Button (shutter capture mode)
 * ============================================================================
 * Wired between SHUTTER_GPIO and GND with the internal pull-up enabled.
 * One press takes exactly one photo: the button has to be released again
 * before the next capture is accepted.
 */
#ifndef SHUTTER_GPIO
#define SHUTTER_GPIO 20
#endif
#define SHUTTER_DEBOUNCE_MS 30  /* Press/release debounce window */
#define SHUTTER_COOLDOWN_MS 300 /* Minimum time between accepted presses */
#define SHUTTER_POLL_STEP_MS 20 /* Idle wait step of the shutter loop */
#ifndef SHUTTER_SERIAL_KEY
#define SHUTTER_SERIAL_KEY 'p' /* Serial console key to take a photo in SHUTTER mode */
#endif

/*
 * ============================================================================
 * Status LED Settings
 * ============================================================================
 * External status LED wired between STATUS_LED_GPIO and GND (with a
 * current-limiting resistor or built-in resistor).
 * Set STATUS_LED_GPIO to -1 to use the Pico W onboard CYW43 LED instead.
 */
#ifndef STATUS_LED_GPIO
#define STATUS_LED_GPIO 2
#endif
#ifndef STATUS_LED_ACTIVE_LOW
#define STATUS_LED_ACTIVE_LOW 0
#endif

/*
 * ============================================================================
 * Hybrid Wi-Fi & Web Photo Viewer Settings
 * ============================================================================
 */
#ifndef WIFI_COUNTRY_CODE
#define WIFI_COUNTRY_CODE CYW43_COUNTRY_JAPAN
#endif

#define WIFI_CONFIG_PATH "/wifi.cfg"

#ifndef WIFI_STA_SSID
#define WIFI_STA_SSID ""
#endif
#ifndef WIFI_STA_PASSWORD
#define WIFI_STA_PASSWORD ""
#endif
#ifndef WIFI_STA_CONNECT_TIMEOUT_MS
#define WIFI_STA_CONNECT_TIMEOUT_MS 15000
#endif

#ifndef WIFI_AP_SSID
#define WIFI_AP_SSID "PicoToyCam"
#endif
#ifndef WIFI_AP_PASSWORD
#define WIFI_AP_PASSWORD "picotoycam"
#endif
#ifndef WIFI_HOSTNAME
#define WIFI_HOSTNAME "picotoycam"
#endif

#define WEB_SERVER_PORT 80
#define WEB_MAX_CONNECTIONS 4
#define WEB_FILE_CHUNK_SIZE 2048

#endif /* APP_CONFIG_H */
