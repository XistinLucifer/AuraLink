// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

/**
 * Playback controls for the active source.
 *
 * AirPlay volume is controlled by the sender and stored per RTSP session.
 * This module handles transport commands and the local pause fallback.
 */

#include "playback_control.h"

#include "dacp_client.h"
#include "playback_events.h"
#include "rtsp_server.h"

#include "esp_log.h"

static const char *TAG = "playback_ctrl";
static playback_source_t s_source = PLAYBACK_SOURCE_NONE;
static bool s_muted = false;

esp_err_t playback_control_init(void) {
  dacp_init();
  ESP_LOGI(TAG, "Playback control initialized");
  return ESP_OK;
}

void playback_control_set_source(playback_source_t source) {
  // A mute fallback belongs to the previous source, never the next one.
  s_muted = false;
  s_source = source;
  ESP_LOGI(TAG, "Source set to %d", source);
}

playback_source_t playback_control_get_source(void) {
  return s_source;
}

void playback_control_play_pause(void) {
  if (s_source != PLAYBACK_SOURCE_AIRPLAY) {
    ESP_LOGI(TAG, "Play/pause: no controllable source (source=%d)", s_source);
    return;
  }

  if (dacp_is_active()) {
    // AirPlay 1 may expose DACP controls. AirPlay 2 normally does not.
    rtsp_server_request_resume();
    dacp_send_playpause();
    ESP_LOGI(TAG, "AirPlay play/pause sent via DACP");
  } else {
    // AirPlay 2 has no local DACP control channel. Silence the output as a
    // fallback without changing the sender's per-session volume.
    playback_control_set_muted(!s_muted);
  }
}

void playback_control_next(void) {
  if (s_source == PLAYBACK_SOURCE_AIRPLAY) {
    dacp_send_next();
    ESP_LOGI(TAG, "AirPlay next track via DACP");
  }
}

void playback_control_prev(void) {
  if (s_source == PLAYBACK_SOURCE_AIRPLAY) {
    dacp_send_prev();
    ESP_LOGI(TAG, "AirPlay previous track via DACP");
  }
}

void playback_control_set_muted(bool muted) {
  if (muted == s_muted) {
    return;
  }
  s_muted = muted;
  playback_events_emit(s_source,
                       muted ? PLAYBACK_EVENT_PAUSED : PLAYBACK_EVENT_PLAYING,
                       NULL);
  ESP_LOGI(TAG, "Local playback fallback %s", muted ? "muted" : "unmuted");
}

void playback_control_toggle_mute(void) {
  if (s_source == PLAYBACK_SOURCE_AIRPLAY) {
    playback_control_set_muted(!s_muted);
  }
}

bool playback_control_is_muted(void) {
  return s_muted;
}
