#include "hw_config.h"

#include "app_config.h"

/*
 * Adafruit PiCowbell Adalogger microSD SPI0 configuration
 */
static spi_t sd_spi = {
    .hw_inst = SD_SPI_PORT,
    .miso_gpio = SD_PIN_MISO,
    .mosi_gpio = SD_PIN_MOSI,
    .sck_gpio = SD_PIN_SCK,
    .baud_rate = SD_SPI_BAUDRATE,
};

static sd_spi_if_t sd_spi_if = {
    .spi = &sd_spi,
    .ss_gpio = SD_PIN_CS,
};

static sd_card_t sd_card = {
    .type = SD_IF_SPI,
    .spi_if_p = &sd_spi_if,
};

size_t sd_get_num(void) { return 1; }

sd_card_t *sd_get_by_num(size_t num) {
  if (num == 0) {
    return &sd_card;
  }
  return NULL;
}
