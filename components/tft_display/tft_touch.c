// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * XPT2046 resistive touch controller (also ADS7843 / TSC2046 / HR2046,
 * which share its command set), on the TFT's SPI bus with its own CS.
 *
 * Each read is a 24-clock transfer: a control byte selecting the channel in
 * 12-bit differential mode with power-down between conversions (PD = 00,
 * which keeps PENIRQ armed), then the 12-bit result left-aligned in the next
 * two bytes.
 *
 * A press counts once it has been seen on two consecutive polls with enough
 * pressure and a plausible position; it is released after two consecutive
 * polls without. Samples pinned at 0 or 4095 are rejected, which is what an
 * absent controller reads as, so a TFT without touch never produces taps.
 */

#include "tft_touch.h"

#include "tft_ui.h"

#include "driver/gpio.h"
#include "esp_log.h"
#include "sdkconfig.h"

#include <stdlib.h>
#include <string.h>

static const char *TAG = "tft_touch";

#define CMD_X 0xD0  // A2..A0 = 101: X position
#define CMD_Y 0x90  // A2..A0 = 001: Y position
#define CMD_Z1 0xB0 // A2..A0 = 011
#define CMD_Z2 0xC0 // A2..A0 = 100

#define SAMPLES 5
#define MAX_SPREAD 120 // raw units between the middle samples
#define RAW_MIN_VALID 40
#define RAW_MAX_VALID 4060

static spi_device_handle_t s_dev;
static bool s_pressed;
static int s_press_polls;
static int s_release_polls;

esp_err_t tft_touch_init(spi_host_device_t host) {
#if CONFIG_TFT_TOUCH_IRQ_GPIO >= 0
  const gpio_config_t irq = {
      .pin_bit_mask = 1ULL << CONFIG_TFT_TOUCH_IRQ_GPIO,
      .mode = GPIO_MODE_INPUT,
      .pull_up_en = GPIO_PULLUP_ENABLE, // PENIRQ is open drain, low = touched
  };
  esp_err_t err = gpio_config(&irq);
  if (err != ESP_OK) {
    return err;
  }
#endif

  const spi_device_interface_config_t dev = {
      .clock_speed_hz = CONFIG_TFT_TOUCH_SPI_CLOCK_HZ,
      .mode = 0,
      .spics_io_num = CONFIG_TFT_TOUCH_CS_GPIO,
      .queue_size = 1,
  };
  esp_err_t ret = spi_bus_add_device(host, &dev, &s_dev);
  if (ret != ESP_OK) {
    ESP_LOGE(TAG, "Touch SPI device failed: %s", esp_err_to_name(ret));
    return ret;
  }
  ESP_LOGI(TAG, "XPT2046 touch on CS=%d IRQ=%d @ %d Hz",
           CONFIG_TFT_TOUCH_CS_GPIO, CONFIG_TFT_TOUCH_IRQ_GPIO,
           CONFIG_TFT_TOUCH_SPI_CLOCK_HZ);
  return ESP_OK;
}

static int read_channel(uint8_t cmd) {
  spi_transaction_t t;
  memset(&t, 0, sizeof(t));
  t.length = 24;
  t.flags = SPI_TRANS_USE_TXDATA | SPI_TRANS_USE_RXDATA;
  t.tx_data[0] = cmd;
  if (spi_device_polling_transmit(s_dev, &t) != ESP_OK) {
    return -1;
  }
  return ((t.rx_data[1] << 8) | t.rx_data[2]) >> 3;
}

static int cmp_int(const void *a, const void *b) {
  return *(const int *)a - *(const int *)b;
}

// Median-ish filter: sort, reject if the middle three disagree, average them.
static int read_axis(uint8_t cmd) {
  int v[SAMPLES];
  read_channel(cmd); // the first conversion after switching channels settles
  for (int i = 0; i < SAMPLES; i++) {
    v[i] = read_channel(cmd);
    if (v[i] < RAW_MIN_VALID || v[i] > RAW_MAX_VALID) {
      return -1;
    }
  }
  qsort(v, SAMPLES, sizeof(int), cmp_int);
  if (v[3] - v[1] > MAX_SPREAD) {
    return -1;
  }
  return (v[1] + v[2] + v[3]) / 3;
}

static int map_axis(int raw, int lo, int hi, int size) {
  if (hi == lo) {
    return 0;
  }
  int v = (raw - lo) * (size - 1) / (hi - lo);
  return v < 0 ? 0 : (v >= size ? size - 1 : v);
}

// One poll: true if a valid, firm touch is present right now.
static bool sample(int *x, int *y, int *raw_a, int *raw_b, int *z) {
#if CONFIG_TFT_TOUCH_IRQ_GPIO >= 0
  if (gpio_get_level(CONFIG_TFT_TOUCH_IRQ_GPIO) != 0) {
    return false; // PENIRQ idle: skip the bus entirely
  }
#endif
  const int z1 = read_channel(CMD_Z1);
  const int z2 = read_channel(CMD_Z2);
  if (z1 < 0 || z2 < 0) {
    return false;
  }
  *z = z1 + 4095 - z2;
  if (z1 < RAW_MIN_VALID || z1 > RAW_MAX_VALID ||
      *z < CONFIG_TFT_TOUCH_PRESSURE_THRESHOLD) {
    return false;
  }
  const int rx = read_axis(CMD_X);
  const int ry = read_axis(CMD_Y);
  if (rx < 0 || ry < 0) {
    return false;
  }
#ifdef CONFIG_TFT_TOUCH_SWAP_XY
  *raw_a = ry;
  *raw_b = rx;
#else
  *raw_a = rx;
  *raw_b = ry;
#endif
  int sx = map_axis(*raw_a, CONFIG_TFT_TOUCH_RAW_X_MIN,
                    CONFIG_TFT_TOUCH_RAW_X_MAX, TFT_UI_WIDTH);
  int sy = map_axis(*raw_b, CONFIG_TFT_TOUCH_RAW_Y_MIN,
                    CONFIG_TFT_TOUCH_RAW_Y_MAX, TFT_UI_HEIGHT);
#ifdef CONFIG_TFT_TOUCH_INVERT_X
  sx = TFT_UI_WIDTH - 1 - sx;
#endif
#ifdef CONFIG_TFT_TOUCH_INVERT_Y
  sy = TFT_UI_HEIGHT - 1 - sy;
#endif
  *x = sx;
  *y = sy;
  return true;
}

bool tft_touch_poll_press(int *x, int *y) {
  if (s_dev == NULL) {
    return false;
  }
  int sx, sy, ra, rb, z;
  if (sample(&sx, &sy, &ra, &rb, &z)) {
    s_release_polls = 0;
    if (!s_pressed && ++s_press_polls >= 2) {
      s_pressed = true;
      *x = sx;
      *y = sy;
      // Logged on every tap so the raw ranges can be read off for the
      // CONFIG_TFT_TOUCH_RAW_* calibration settings.
      ESP_LOGI(TAG, "Tap at %d,%d (raw %d,%d z=%d)", sx, sy, ra, rb, z);
      return true;
    }
  } else {
    s_press_polls = 0;
    if (s_pressed && ++s_release_polls >= 2) {
      s_pressed = false;
    }
  }
  return false;
}
