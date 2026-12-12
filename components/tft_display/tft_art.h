// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"

#include <stddef.h>
#include <stdint.h>

/**
 * Decode a JPEG cover into a size x size native RGB565 square (centre
 * cropped, area-averaged down or bilinearly up), using the ESP32-S3 ROM's
 * TJpgDec. Baseline JPEG only; PNG and progressive JPEG return
 * ESP_ERR_NOT_SUPPORTED and the screen shows the placeholder instead.
 *
 * Temporary buffers go to PSRAM and are freed before returning.
 */
esp_err_t tft_art_decode(const uint8_t *jpeg, size_t len, const char *mime,
                         uint16_t *out, int size);
