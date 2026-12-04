// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define ALBUM_ART_MAX_SIZE (256U * 1024U)

esp_err_t album_art_store(const uint8_t *data, size_t len,
                          const char *mime_type);
void album_art_clear(void);
void album_art_get_info(bool *available, uint32_t *version);
esp_err_t album_art_copy(uint8_t **data, size_t *len, const char **mime_type,
                         uint32_t *version);
void album_art_free(uint8_t *data);
