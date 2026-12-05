// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "esp_err.h"
#include "playback_events.h"
#include <stdbool.h>

esp_err_t playback_control_init(void);
void playback_control_set_source(playback_source_t source);
playback_source_t playback_control_get_source(void);
void playback_control_play_pause(void);
void playback_control_next(void);
void playback_control_prev(void);
void playback_control_toggle_mute(void);
void playback_control_set_muted(bool muted);
bool playback_control_is_muted(void);
