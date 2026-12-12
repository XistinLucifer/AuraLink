// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "driver/spi_master.h"
#include "esp_err.h"

#include <stdbool.h>

/** Add the XPT2046 to the already initialised TFT SPI bus. */
esp_err_t tft_touch_init(spi_host_device_t host);

/**
 * Poll the controller. Returns true exactly once per press (on the
 * debounced press edge) with the screen coordinates in *x / *y. Must be
 * called from the task that owns the bus, with no panel transfer in flight.
 */
bool tft_touch_poll_press(int *x, int *y);
