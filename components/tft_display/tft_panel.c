// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * ILI9341 over the native esp_lcd SPI panel IO.
 *
 * esp_lcd has no ILI9341 panel driver of its own and its ST7789 driver sends
 * controller-specific commands, so this file issues the (MIPI DCS) init
 * sequence and window commands itself through esp_lcd_panel_io_tx_param()
 * and streams pixels with esp_lcd_panel_io_tx_color().
 *
 * Pixels go out through two small DMA-capable strip buffers in internal RAM:
 * the frame itself stays in PSRAM, and each strip is copied out while the
 * previous one is still on the wire. esp_lcd waits for an in-flight colour
 * transfer before it sends the next command, so a buffer is never refilled
 * while the DMA is still reading it.
 */

#include "tft_panel.h"

#include "tft_ui.h"

#include "driver/gpio.h"
#include "esp_heap_caps.h"
#include "esp_lcd_io_spi.h"
#include "esp_lcd_panel_io.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sdkconfig.h"

#include <string.h>

static const char *TAG = "tft_panel";

#define LCD_CMD_NOP 0x00
#define LCD_CMD_SWRESET 0x01
#define LCD_CMD_SLPOUT 0x11
#define LCD_CMD_INVON 0x21
#define LCD_CMD_DISPON 0x29
#define LCD_CMD_CASET 0x2A
#define LCD_CMD_RASET 0x2B
#define LCD_CMD_RAMWR 0x2C
#define LCD_CMD_MADCTL 0x36
#define LCD_CMD_COLMOD 0x3A

#define MADCTL_MY 0x80
#define MADCTL_MX 0x40
#define MADCTL_MV 0x20
#define MADCTL_BGR 0x08

#define STRIP_PIXELS (TFT_UI_WIDTH * TFT_PANEL_STRIP_ROWS)

static esp_lcd_panel_io_handle_t s_io;
static uint16_t *s_strip[2];
static int s_next;

typedef struct {
  uint8_t cmd;
  uint8_t len;
  uint8_t data[15];
  uint16_t delay_ms;
} init_cmd_t;

// The widely used ILI9341 power-on sequence (power, VCOM, frame rate and
// gamma settings for the common 2.8" glass), then sleep out and display on.
static const init_cmd_t k_init[] = {
    {0xEF, 3, {0x03, 0x80, 0x02}, 0},
    {0xCF, 3, {0x00, 0xC1, 0x30}, 0},             // power control B
    {0xED, 4, {0x64, 0x03, 0x12, 0x81}, 0},       // power-on sequence
    {0xE8, 3, {0x85, 0x00, 0x78}, 0},             // driver timing A
    {0xCB, 5, {0x39, 0x2C, 0x00, 0x34, 0x02}, 0}, // power control A
    {0xF7, 1, {0x20}, 0},                         // pump ratio
    {0xEA, 2, {0x00, 0x00}, 0},                   // driver timing B
    {0xC0, 1, {0x23}, 0},                         // power control 1
    {0xC1, 1, {0x10}, 0},                         // power control 2
    {0xC5, 2, {0x3E, 0x28}, 0},                   // VCOM 1
    {0xC7, 1, {0x86}, 0},                         // VCOM 2
    {LCD_CMD_COLMOD, 1, {0x55}, 0},               // 16 bit/pixel
    {0xB1, 2, {0x00, 0x18}, 0},                   // frame rate 79 Hz
    {0xB6, 3, {0x08, 0x82, 0x27}, 0},             // display function
    {0xF2, 1, {0x00}, 0},                         // 3-gamma off
    {0x26, 1, {0x01}, 0},                         // gamma curve 1
    {0xE0, 15, {0x0F, 0x31, 0x2B, 0x0C, 0x0E, 0x08, 0x4E, 0xF1, 0x37, 0x07,
                0x10, 0x03, 0x0E, 0x09, 0x00}, 0},
    {0xE1, 15, {0x00, 0x0E, 0x14, 0x03, 0x11, 0x07, 0x31, 0xC1, 0x48, 0x08,
                0x0F, 0x0C, 0x31, 0x36, 0x0F}, 0},
};

static uint8_t madctl(void) {
  uint8_t v;
#ifdef CONFIG_TFT_ROTATION_LANDSCAPE_INVERTED
  v = MADCTL_MX | MADCTL_MY | MADCTL_MV;
#else
  v = MADCTL_MV;
#endif
#ifdef CONFIG_TFT_COLOR_ORDER_BGR
  v |= MADCTL_BGR;
#endif
  return v;
}

static esp_err_t tx(uint8_t cmd, const void *data, size_t len) {
  return esp_lcd_panel_io_tx_param(s_io, cmd, data, len);
}

void tft_panel_backlight(bool on) {
#if CONFIG_TFT_BL_GPIO >= 0
  gpio_set_level(CONFIG_TFT_BL_GPIO, on ? 1 : 0);
#else
  (void)on;
#endif
}

esp_err_t tft_panel_init(spi_host_device_t host) {
  esp_err_t err;

#if CONFIG_TFT_BL_GPIO >= 0
  {
    const gpio_config_t bl = {
        .pin_bit_mask = 1ULL << CONFIG_TFT_BL_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    err = gpio_config(&bl);
    if (err != ESP_OK) {
      return err;
    }
    tft_panel_backlight(false); // no garbage on screen before the first frame
  }
#endif

  const spi_bus_config_t bus = {
      .sclk_io_num = CONFIG_TFT_SPI_SCLK_GPIO,
      .mosi_io_num = CONFIG_TFT_SPI_MOSI_GPIO,
      .miso_io_num = CONFIG_TFT_SPI_MISO_GPIO,
      .quadwp_io_num = -1,
      .quadhd_io_num = -1,
      .max_transfer_sz = STRIP_PIXELS * sizeof(uint16_t),
  };
  err = spi_bus_initialize(host, &bus, SPI_DMA_CH_AUTO);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "SPI bus init failed: %s", esp_err_to_name(err));
    return err;
  }
#if CONFIG_TFT_SPI_MISO_GPIO >= 0
  // With no touch controller answering, a floating MISO reads as noise; a
  // pull-up makes it read as all ones, which the touch driver rejects.
  gpio_set_pull_mode(CONFIG_TFT_SPI_MISO_GPIO, GPIO_PULLUP_ONLY);
#endif

  const esp_lcd_panel_io_spi_config_t io_cfg = {
      .cs_gpio_num = CONFIG_TFT_CS_GPIO,
      .dc_gpio_num = CONFIG_TFT_DC_GPIO,
      .spi_mode = 0,
      .pclk_hz = CONFIG_TFT_SPI_CLOCK_HZ,
      .trans_queue_depth = 2,
      .lcd_cmd_bits = 8,
      .lcd_param_bits = 8,
  };
  err = esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)host, &io_cfg,
                                 &s_io);
  if (err != ESP_OK) {
    ESP_LOGE(TAG, "Panel IO init failed: %s", esp_err_to_name(err));
    spi_bus_free(host);
    return err;
  }

  for (int i = 0; i < 2; i++) {
    s_strip[i] = heap_caps_malloc(STRIP_PIXELS * sizeof(uint16_t),
                                  MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (s_strip[i] == NULL) {
      ESP_LOGE(TAG, "No internal DMA memory for strip buffers");
      return ESP_ERR_NO_MEM;
    }
  }

#if CONFIG_TFT_RST_GPIO >= 0
  {
    const gpio_config_t rst = {
        .pin_bit_mask = 1ULL << CONFIG_TFT_RST_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&rst);
    gpio_set_level(CONFIG_TFT_RST_GPIO, 0);
    vTaskDelay(pdMS_TO_TICKS(10));
    gpio_set_level(CONFIG_TFT_RST_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(120));
  }
#else
  tx(LCD_CMD_SWRESET, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(150));
#endif

  for (size_t i = 0; i < sizeof(k_init) / sizeof(k_init[0]); i++) {
    err = tx(k_init[i].cmd, k_init[i].data, k_init[i].len);
    if (err != ESP_OK) {
      ESP_LOGE(TAG, "Init command 0x%02x failed: %s", k_init[i].cmd,
               esp_err_to_name(err));
      return err;
    }
  }
  const uint8_t mad = madctl();
  tx(LCD_CMD_MADCTL, &mad, 1);
#ifdef CONFIG_TFT_INVERT_COLORS
  tx(LCD_CMD_INVON, NULL, 0);
#endif
  tx(LCD_CMD_SLPOUT, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(120));
  err = tx(LCD_CMD_DISPON, NULL, 0);
  vTaskDelay(pdMS_TO_TICKS(20));

  ESP_LOGI(TAG, "ILI9341 ready: %dx%d, SPI%d @ %d Hz, MADCTL 0x%02x",
           TFT_UI_WIDTH, TFT_UI_HEIGHT, (int)host + 1, CONFIG_TFT_SPI_CLOCK_HZ,
           mad);
  return err;
}

esp_err_t tft_panel_push(const uint16_t *frame, int x0, int x1, int y0,
                         int y1) {
  const int w = x1 - x0 + 1;
  if (w <= 0 || y1 <= y0) {
    return ESP_OK;
  }
  const int rows_per_strip = STRIP_PIXELS / w < TFT_UI_HEIGHT
                                 ? STRIP_PIXELS / w
                                 : TFT_UI_HEIGHT;

  for (int y = y0; y < y1; y += rows_per_strip) {
    const int rows = (y + rows_per_strip <= y1) ? rows_per_strip : y1 - y;
    uint16_t *buf = s_strip[s_next];
    s_next ^= 1;
    for (int r = 0; r < rows; r++) {
      memcpy(buf + r * w, frame + (size_t)(y + r) * TFT_UI_WIDTH + x0,
             (size_t)w * sizeof(uint16_t));
    }

    // CASET waits for the previous strip's transfer, so `buf` (the other
    // buffer) was free to fill while it ran.
    const uint8_t col[4] = {(uint8_t)(x0 >> 8), (uint8_t)x0,
                            (uint8_t)(x1 >> 8), (uint8_t)x1};
    const int ye = y + rows - 1;
    const uint8_t row[4] = {(uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(ye >> 8),
                            (uint8_t)ye};
    esp_err_t err = tx(LCD_CMD_CASET, col, sizeof(col));
    if (err == ESP_OK) {
      err = tx(LCD_CMD_RASET, row, sizeof(row));
    }
    if (err == ESP_OK) {
      err = esp_lcd_panel_io_tx_color(s_io, LCD_CMD_RAMWR, buf,
                                      (size_t)w * rows * sizeof(uint16_t));
    }
    if (err != ESP_OK) {
      return err;
    }
  }
  return ESP_OK;
}

esp_err_t tft_panel_sync(void) {
  // A parameterless NOP is sent in polling mode, and esp_lcd first collects
  // every queued colour transfer, so on return the bus is idle.
  return tx(LCD_CMD_NOP, NULL, 0);
}
