// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"

/**
 * 2.8-inch ILI9341 SPI TFT with XPT2046 resistive touch, an additional
 * display beside the SSD1306 OLED.
 *
 * It shows the AirPlay album cover beside a music visualizer, with the
 * plant's soil moisture underneath, and has one touch control: local mute,
 * which silences AuraLink's own output through
 * playback_control_toggle_mute() and sends nothing to the sender. While the
 * OLED is in standby it shows a flip clock instead, until AirPlay is heard.
 *
 * Everything runs in one low-priority task that owns the SPI bus. A failure
 * (bad pin configuration, no PSRAM for the frame buffers) is logged and the
 * TFT stays off; it never stops audio, AirPlay, HomeKit or the OLED.
 */

/** Start the TFT. Call once, after playback_control_init(). */
esp_err_t tft_display_init(void);
