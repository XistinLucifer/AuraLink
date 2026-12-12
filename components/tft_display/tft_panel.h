// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "driver/spi_master.h"
#include "esp_err.h"

#include <stdbool.h>
#include <stdint.h>

/** Initialise the SPI bus (shared with touch) and the ILI9341 panel. */
esp_err_t tft_panel_init(spi_host_device_t host);

/**
 * Send the rectangle [x0..x1] x [y0..y1) of a full-screen, big-endian RGB565
 * image. Returns once the last transfer is queued; tft_panel_sync() waits for
 * it.
 */
esp_err_t tft_panel_push(const uint16_t *frame, int x0, int x1, int y0, int y1);

/** Wait until every queued pixel transfer has finished (frees the bus). */
esp_err_t tft_panel_sync(void);

void tft_panel_backlight(bool on);

#define TFT_PANEL_STRIP_ROWS 8
