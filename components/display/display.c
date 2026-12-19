// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display.h"
#include "display_screens.h"
#include "playback_events.h"

#include "u8g2.h"
#include "u8g2_esp32_hal.h"

#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include <stdio.h>
#include <string.h>

static const char *TAG = "display";

// ============================================================================
// Display state (protected by copy-on-event, read by render task)
// ============================================================================

// Playback state, from the playback events. Whether the panel shows it is
// decided separately by pick_screen().
typedef enum {
  DISPLAY_STATE_STANDBY,
  DISPLAY_STATE_CONNECTED,
  DISPLAY_STATE_PLAYING,
  DISPLAY_STATE_PAUSED,
} display_state_t;

static u8g2_t s_u8g2;

// Written from whichever task emits the RTSP event (RTSP server, Bluedroid
// AVRCP callback, button action task, DACP client), read by the render task.
static portMUX_TYPE s_display_mux = portMUX_INITIALIZER_UNLOCKED;

static struct {
  char title[METADATA_STRING_MAX];
  char artist[METADATA_STRING_MAX];
  char album[METADATA_STRING_MAX];
  uint32_t duration_secs;
  uint32_t position_secs;
  display_state_t state;
  bool dirty;           // set by event callback, cleared by render
  int64_t sync_time_us; // esp_timer_get_time() when position was last synced
  bool radio;

  // Everything below is also written under s_display_mux by event sources.
  int64_t activity_us;     // last user-visible activity, for standby
  bool connect_anim;       // play the device-connected animation
  int volume_percent;      // last AirPlay volume, 0 = mute
  float volume_db;         // last AirPlay volume as received
  bool volume_seen;        // volume_db is valid
  int64_t volume_until_us; // overlay shown until then (0 = not shown)
  bool hk_pairing;         // a controller is pairing now
  int64_t hk_until_us;     // give up waiting for the end of pairing
  char hk_code[12];        // "XXX-XX-XXX"
} s_display;

static TaskHandle_t s_task;
static const display_status_ops_t *s_status;
static bool s_standby; // written by the display task, read by others

// Wake the display task. Safe from any task; never blocks.
static void display_wake(void) {
  if (s_task) {
    xTaskNotifyGive(s_task);
  }
}

// Consistent copy of s_display taken once per frame, so widths measured for a
// string always match the string that then gets drawn.
typedef struct {
  char title[METADATA_STRING_MAX];
  char artist[METADATA_STRING_MAX];
  char album[METADATA_STRING_MAX];
  uint32_t duration_secs;
  uint32_t position_secs;
  display_state_t state;
  bool radio;
} display_snapshot_t;

// Scroll configuration. The interval is picked so the step lands on a whole
// pixel; a fractional step quantises and reads as jitter.
#define SCROLL_PX_PER_SEC  25  // 3 px per frame at the interval below
#define SCROLL_GAP_PX      30  // pixel gap before text wraps
#define SCROLL_PAUSE_TICKS 3   // pause before scrolling restarts
#define SCROLL_INTERVAL_MS 120 // render interval during active scroll
#define PAUSE_INDICATOR_W  14  // reserved width for "||" + gap

#if defined(CONFIG_DISPLAY_HEIGHT_32)
#define NUM_SCROLL_LINES 1
#else
#define NUM_SCROLL_LINES 3
#endif

static struct {
  int offset[NUM_SCROLL_LINES];
  int pause_ticks[NUM_SCROLL_LINES];
  int step;    // pixels to advance this frame
  bool active; // true if any line is scrolling
} s_scroll;

// Advance on elapsed time, not per frame, so a late frame steps further rather
// than scrolling slower.
static void scroll_tick(void) {
  static int64_t last_us;
  static int carry_subpx;

  const int64_t now = esp_timer_get_time();
  const int64_t interval_us = (int64_t)SCROLL_INTERVAL_MS * 1000;
  int64_t dt = (last_us == 0) ? interval_us : (now - last_us);
  last_us = now;
  if (dt > 4 * interval_us) {
    dt = 4 * interval_us; // resuming, not catching up
  }
  carry_subpx += (int)((dt * SCROLL_PX_PER_SEC * 256) / 1000000);
  s_scroll.step = carry_subpx / 256;
  carry_subpx -= s_scroll.step * 256;
}

static void scroll_reset(void) {
  memset(&s_scroll, 0, sizeof(s_scroll));
}

static void scroll_restart(void) {
  for (int i = 0; i < NUM_SCROLL_LINES; i++) {
    s_scroll.offset[i] = 0;
    s_scroll.pause_ticks[i] = SCROLL_PAUSE_TICKS;
  }
}

// ============================================================================
// Helpers
// ============================================================================

/**
 * Draw a separator bar in the gap between wrapped copies of the text.
 */
static void draw_scroll_separator(u8g2_t *u8g2, int x, int y) {
  int ascent = u8g2_GetAscent(u8g2);
  int h = ascent;
  u8g2_DrawVLine(u8g2, x, y - h + 1, h);
}

/**
 * Draw a text line with continuous horizontal scrolling when content exceeds
 * max_w.  The text wraps seamlessly: a vertical bar separator and the text's
 * beginning scroll in from the right before the end scrolls off the left,
 * creating a smooth loop with no snap-back.
 */
static void draw_scrolling_line(u8g2_t *u8g2, int idx, int y, const char *str,
                                int max_w) {
  if (!str || !str[0]) {
    return;
  }

  int text_w = u8g2_GetUTF8Width(u8g2, str);

  if (text_w <= max_w) {
    u8g2_DrawUTF8(u8g2, 0, y, str);
    s_scroll.offset[idx] = 0;
    return;
  }

  // Total loop length: text + gap (the gap holds the separator bar)
  int loop_w = text_w + SCROLL_GAP_PX;

  s_scroll.active = true;
  int ascent = u8g2_GetAscent(u8g2);
  int descent = u8g2_GetDescent(u8g2);
  u8g2_SetClipWindow(u8g2, 0, y - ascent, max_w, y - descent + 1);

  int off = s_scroll.offset[idx];

  // Draw the primary copy
  u8g2_DrawUTF8(u8g2, -off, y, str);
  // Draw separator bar in the gap
  draw_scroll_separator(u8g2, text_w + SCROLL_GAP_PX / 2 - off, y);
  // Draw the wrapped copy (appears from the right)
  u8g2_DrawUTF8(u8g2, loop_w - off, y, str);

  u8g2_SetMaxClipWindow(u8g2);

  if (s_scroll.pause_ticks[idx] > 0) {
    s_scroll.pause_ticks[idx]--;
  } else {
    s_scroll.offset[idx] += s_scroll.step;
    if (s_scroll.offset[idx] >= loop_w) {
      s_scroll.offset[idx] -= loop_w;
    }
  }
}

/**
 * Draw the progress bar: [====>          ] with time on each side.
 */
/**
 * Get the estimated playback position based on wall-clock interpolation.
 * Caller must hold s_display_mux.
 */
static uint32_t estimated_position_locked(void) {
  uint32_t pos = s_display.position_secs;
  if (s_display.state == DISPLAY_STATE_PLAYING && s_display.sync_time_us > 0) {
    int64_t elapsed_us = esp_timer_get_time() - s_display.sync_time_us;
    uint32_t elapsed_secs = (uint32_t)(elapsed_us / 1000000);
    pos += elapsed_secs;
    if (s_display.duration_secs > 0 && pos > s_display.duration_secs) {
      pos = s_display.duration_secs;
    }
  }
  return pos;
}

static void draw_progress(u8g2_t *u8g2, int y, uint32_t pos, uint32_t dur) {
  char pos_str[8], dur_str[8];
  playback_format_time_mmss(pos, pos_str, sizeof(pos_str));
  playback_format_time_mmss(dur, dur_str, sizeof(dur_str));

  // Measure time string widths
  int pos_w = u8g2_GetUTF8Width(u8g2, pos_str);
  int dur_w = u8g2_GetUTF8Width(u8g2, dur_str);

  // Draw position time on the left
  u8g2_DrawUTF8(u8g2, 0, y, pos_str);
  // Draw duration time on the right
  u8g2_DrawUTF8(u8g2, 128 - dur_w, y, dur_str);

  // Progress bar between the time strings
  int bar_x = pos_w + 3;
  int bar_w = 128 - dur_w - 3 - bar_x;
  int bar_y = y - 5; // bar height ~5px, top-aligned to text baseline
  int bar_h = 5;

  if (bar_w > 0) {
    // Outline
    u8g2_DrawFrame(u8g2, bar_x, bar_y, bar_w, bar_h);
    // Fill proportional to position
    if (dur > 0 && pos <= dur) {
      int fill = (int)((uint64_t)(bar_w - 2) * pos / dur);
      if (fill > 0) {
        u8g2_DrawBox(u8g2, bar_x + 1, bar_y + 1, fill, bar_h - 2);
      }
    }
  }
}

// ============================================================================
// Rendering
// ============================================================================

static uint8_t s_shadow[1024];
static bool s_shadow_valid;

// Each tile row is a separate blocking I2C transfer, and waiting for those is
// most of a frame, so resend only the rows whose pixels moved.
static void send_dirty_rows(void) {
  const uint8_t *buf = u8g2_GetBufferPtr(&s_u8g2);
  const uint8_t tiles_w = u8g2_GetBufferTileWidth(&s_u8g2);
  const uint8_t tiles_h = u8g2_GetBufferTileHeight(&s_u8g2);
  const size_t row_bytes = (size_t)tiles_w * 8;
  const size_t total = row_bytes * tiles_h;
  const uint32_t errors_before = u8g2_esp32_i2c_error_count();

  if (total > sizeof(s_shadow)) {
    u8g2_SendBuffer(&s_u8g2);
    return;
  }

  if (!s_shadow_valid) {
    u8g2_SendBuffer(&s_u8g2);
  } else {
    uint8_t row = 0;
    while (row < tiles_h) {
      const size_t off = (size_t)row * row_bytes;
      if (memcmp(buf + off, s_shadow + off, row_bytes) == 0) {
        row++;
        continue;
      }
      const uint8_t first = row;
      while (row < tiles_h) {
        const size_t run = (size_t)row * row_bytes;
        if (memcmp(buf + run, s_shadow + run, row_bytes) == 0) {
          break;
        }
        row++;
      }
      u8g2_UpdateDisplayArea(&s_u8g2, 0, first, tiles_w,
                             (uint8_t)(row - first));
    }
  }

  // A dropped transfer leaves the panel showing something other than what was
  // sent, so keep the shadow invalid and repaint in full next frame rather
  // than recording rows that never landed as clean.
  if (u8g2_esp32_i2c_error_count() != errors_before) {
    s_shadow_valid = false;
    return;
  }

  memcpy(s_shadow, buf, total);
  s_shadow_valid = true;
}

// The display now belongs to another kind of input (radio <-> AirPlay): forget
// the previous input's track and layout, so a radio station's LIVE line and
// title don't outlive the stream that produced them. Caller must hold
// s_display_mux.
static void switch_source_locked(bool radio) {
  s_display.radio = radio;
  memset(s_display.title, 0, sizeof(s_display.title));
  memset(s_display.artist, 0, sizeof(s_display.artist));
  memset(s_display.album, 0, sizeof(s_display.album));
  s_display.duration_secs = 0;
  s_display.position_secs = 0;
  s_display.sync_time_us = 0;
  s_display.dirty = true;
  scroll_reset();
}

static void snapshot_playback(display_snapshot_t *snap_out) {
  display_snapshot_t snap;

  // The aggregate playback events don't announce a change of input while the
  // device stays connected (an AirPlay sender connects while the radio plays,
  // then the radio is stopped: nothing new is reported), so ask which input
  // holds the display.
  const bool radio_active =
      playback_events_active_source() == PLAYBACK_SOURCE_RADIO;

  taskENTER_CRITICAL(&s_display_mux);
  if (s_display.state != DISPLAY_STATE_STANDBY &&
      s_display.radio != radio_active) {
    switch_source_locked(radio_active);
  }
  memcpy(snap.title, s_display.title, sizeof(snap.title));
  memcpy(snap.artist, s_display.artist, sizeof(snap.artist));
  memcpy(snap.album, s_display.album, sizeof(snap.album));
  snap.duration_secs = s_display.duration_secs;
  snap.position_secs = estimated_position_locked();
  snap.state = s_display.state;
  snap.radio = s_display.radio;
  taskEXIT_CRITICAL(&s_display_mux);
  *snap_out = snap;
}

// Draw the existing playback screens, unchanged.
static void draw_playback(const display_snapshot_t *psnap) {
  const display_snapshot_t snap = *psnap;

  // The status screens leave their pixels in the buffer; start from blank.
  u8g2_ClearBuffer(&s_u8g2);
  s_scroll.active = false;
  scroll_tick();

  switch (snap.state) {
  case DISPLAY_STATE_STANDBY:
    break; // never shown: pick_screen() chooses the idle or standby screen

  case DISPLAY_STATE_CONNECTED:
    u8g2_SetFont(&s_u8g2, u8g2_font_7x14_tf);
#if defined(CONFIG_DISPLAY_HEIGHT_32)
    u8g2_DrawUTF8(&s_u8g2, 0, 20, "Connected");
#else
    u8g2_DrawUTF8(&s_u8g2, 0, 32, "Connected");
#endif
    break;

  case DISPLAY_STATE_PLAYING:
  case DISPLAY_STATE_PAUSED: {
    bool paused = (snap.state == DISPLAY_STATE_PAUSED);
    int disp_w = u8g2_GetDisplayWidth(&s_u8g2);
    int top_max_w = paused ? disp_w - PAUSE_INDICATOR_W : disp_w;

#if defined(CONFIG_DISPLAY_HEIGHT_32)
    // Compact 2-line layout: "Title - Artist" (scrolling) + progress bar
    char line[METADATA_STRING_MAX * 2 + 4];
    const char *title = snap.title[0] ? snap.title : "---";
    const char *artist = snap.artist[0] ? snap.artist : "";
    if (artist[0]) {
      snprintf(line, sizeof(line), "%s - %s", title, artist);
    } else {
      snprintf(line, sizeof(line), "%s", title);
    }

    u8g2_SetFont(&s_u8g2, u8g2_font_6x13_tf);
    draw_scrolling_line(&s_u8g2, 0, 13, line, top_max_w);

    // Line 2: Progress bar
    u8g2_SetFont(&s_u8g2, u8g2_font_5x8_tf);
    draw_progress(&s_u8g2, 30, snap.position_secs, snap.duration_secs);
#else
    // Full 4-line layout for 128x64 displays
    if (snap.radio) {
      // Radio: track title, artist, station name, and LIVE indicator.
      u8g2_SetFont(&s_u8g2, u8g2_font_7x14B_tf);
      draw_scrolling_line(&s_u8g2, 0, 13, snap.title[0] ? snap.title : "---",
                          top_max_w);
      u8g2_SetFont(&s_u8g2, u8g2_font_6x13_tf);
      draw_scrolling_line(&s_u8g2, 1, 28, snap.artist[0] ? snap.artist : "",
                          disp_w);
      draw_scrolling_line(&s_u8g2, 2, 42, snap.album[0] ? snap.album : "",
                          disp_w);

      u8g2_DrawHLine(&s_u8g2, 4, 54, 120);
      u8g2_DrawRBox(&s_u8g2, 48, 48, 32, 13, 2);
      u8g2_SetDrawColor(&s_u8g2, 0);
      u8g2_SetFont(&s_u8g2, u8g2_font_5x8_tf);
      u8g2_DrawStr(&s_u8g2, 52, 57, "LIVE");
      u8g2_SetDrawColor(&s_u8g2, 1);
    } else {
      // AirPlay and other tracks keep the timed progress bar.
      u8g2_SetFont(&s_u8g2, u8g2_font_7x14B_tf);
      draw_scrolling_line(&s_u8g2, 0, 13, snap.title[0] ? snap.title : "---",
                          top_max_w);
      u8g2_SetFont(&s_u8g2, u8g2_font_6x13_tf);
      draw_scrolling_line(&s_u8g2, 1, 28, snap.artist[0] ? snap.artist : "",
                          disp_w);
      draw_scrolling_line(&s_u8g2, 2, 42, snap.album[0] ? snap.album : "",
                          disp_w);
      u8g2_SetFont(&s_u8g2, u8g2_font_5x8_tf);
      draw_progress(&s_u8g2, 62, snap.position_secs, snap.duration_secs);
    }
#endif

    // Paused indicator (top-right)
    if (paused) {
      u8g2_SetFont(&s_u8g2, u8g2_font_5x8_tf);
      const char *paused_str = "||";
      int w = u8g2_GetUTF8Width(&s_u8g2, paused_str);
      u8g2_DrawUTF8(&s_u8g2, disp_w - w, 8, paused_str);
    }
    break;
  }
  }
}

// ============================================================================
// Playback event callback
// ============================================================================

static void on_playback_event(playback_source_t source, playback_event_t event,
                              const playback_event_data_t *data,
                              void *user_data) {
  (void)user_data;

  taskENTER_CRITICAL(&s_display_mux);

  s_display.activity_us = esp_timer_get_time();

  switch (event) {
  case PLAYBACK_EVENT_CONNECTED:
    // The aggregate CONNECTED comes only when a source goes from idle to
    // connected, i.e. a real client, so it is safe to celebrate. Radio shows
    // its own connecting animation instead.
    s_display.connect_anim = (source == PLAYBACK_SOURCE_AIRPLAY);
    s_display.radio = (source == PLAYBACK_SOURCE_RADIO);
    s_display.state = DISPLAY_STATE_CONNECTED;
    memset(s_display.title, 0, sizeof(s_display.title));
    memset(s_display.artist, 0, sizeof(s_display.artist));
    memset(s_display.album, 0, sizeof(s_display.album));
    s_display.duration_secs = 0;
    s_display.position_secs = 0;
    s_display.sync_time_us = 0;
    s_display.dirty = true;
    scroll_reset();
    break;

  case PLAYBACK_EVENT_PLAYING:
    s_display.state = DISPLAY_STATE_PLAYING;
    s_display.sync_time_us = esp_timer_get_time();
    s_display.dirty = true;
    break;

  case PLAYBACK_EVENT_PAUSED:
    // Freeze position at current estimate before pausing
    s_display.position_secs = estimated_position_locked();
    s_display.sync_time_us = 0;
    s_display.state = DISPLAY_STATE_PAUSED;
    s_display.dirty = true;
    break;

  case PLAYBACK_EVENT_DISCONNECTED:
    s_display.radio = false;
    s_display.state = DISPLAY_STATE_STANDBY;
    memset(s_display.title, 0, sizeof(s_display.title));
    memset(s_display.artist, 0, sizeof(s_display.artist));
    memset(s_display.album, 0, sizeof(s_display.album));
    s_display.duration_secs = 0;
    s_display.position_secs = 0;
    s_display.sync_time_us = 0;
    s_display.dirty = true;
    scroll_reset();
    break;

  case PLAYBACK_EVENT_METADATA:
    if (data) {
      // Metadata comes only from the input holding the display, so it says
      // which kind of input that is, even if no connect event announced it.
      if (s_display.radio != (source == PLAYBACK_SOURCE_RADIO)) {
        switch_source_locked(source == PLAYBACK_SOURCE_RADIO);
      }
      // Detect a real track change so we know when position=0 is legitimate
      // (start of a new track) vs. a spurious mid-song reset from AirPlay.
      bool track_changed = data->metadata.title[0] &&
                           strncmp(s_display.title, data->metadata.title,
                                   METADATA_STRING_MAX) != 0;

      // Only overwrite text fields when the event actually carries them;
      // progress-only updates arrive with zeroed strings.
      if (source == PLAYBACK_SOURCE_RADIO) {
        if (data->metadata.title[0]) {
          char combined[METADATA_STRING_MAX];
          snprintf(combined, sizeof(combined), "%s", data->metadata.title);
          char *separator = strchr(combined, '-');
          if (separator) {
            *separator++ = '\0';
            char *artist = combined;
            char *title = separator;
            while (*artist == ' ' || *artist == '\t')
              artist++;
            while (*title == ' ' || *title == '\t')
              title++;
            char *end = artist + strlen(artist);
            while (end > artist && (end[-1] == ' ' || end[-1] == '\t'))
              *--end = '\0';
            end = title + strlen(title);
            while (end > title && (end[-1] == ' ' || end[-1] == '\t'))
              *--end = '\0';
            snprintf(s_display.artist, sizeof(s_display.artist), "%s", artist);
            snprintf(s_display.title, sizeof(s_display.title), "%s", title);
          } else {
            snprintf(s_display.title, sizeof(s_display.title), "%s", combined);
            s_display.artist[0] = '\0';
          }
        }
        if (data->metadata.album[0]) {
          snprintf(s_display.album, sizeof(s_display.album), "%s",
                   data->metadata.album);
        }
      } else {
        if (data->metadata.title[0]) {
          memcpy(s_display.title, data->metadata.title, METADATA_STRING_MAX);
          s_display.title[METADATA_STRING_MAX - 1] = '\0';
        }
        if (data->metadata.artist[0]) {
          memcpy(s_display.artist, data->metadata.artist, METADATA_STRING_MAX);
          s_display.artist[METADATA_STRING_MAX - 1] = '\0';
        }
        if (data->metadata.album[0]) {
          memcpy(s_display.album, data->metadata.album, METADATA_STRING_MAX);
          s_display.album[METADATA_STRING_MAX - 1] = '\0';
        }
      }
      if (data->metadata.duration_secs) {
        s_display.duration_secs = data->metadata.duration_secs;
      }
      // AirPlay occasionally emits position_secs=0 mid-song without a track
      // change, which would reset the progress bar. Only accept 0 on an
      // actual track change; otherwise ignore it and keep the current
      // interpolated position.
      if (data->metadata.position_secs != 0 || track_changed) {
        s_display.position_secs = data->metadata.position_secs;
        s_display.sync_time_us = esp_timer_get_time();
      }
      s_display.dirty = true;
      scroll_restart();
    }
    break;
  }

  taskEXIT_CRITICAL(&s_display_mux);

  display_wake();
}

// ============================================================================
// Screen selection
// ============================================================================

// Highest priority first. pick_screen() returns the first one that applies, so
// a screen that goes away (the volume overlay, say) reveals whichever is
// underneath without anything having to remember it.
typedef enum {
  SCREEN_NONE, // nothing drawn yet
  SCREEN_BOOT,
  SCREEN_HK_CODE,  // a controller is pairing with HomeKit
  SCREEN_CONNECT,  // device-connected animation
  SCREEN_VOLUME,   // AirPlay volume overlay
  SCREEN_SETUP,    // no Wi-Fi credentials stored yet
  SCREEN_NO_WIFI,  // had credentials, link is down
  SCREEN_RADIO,    // radio connecting / buffering
  SCREEN_PLAYBACK, // the existing playback screens
  SCREEN_STANDBY,  // idle for a while
  SCREEN_IDLE,     // up and idle: logo
  SCREEN_OFF,      // panel in power-save
} screen_t;

#define VOLUME_SHOW_US        2000000LL
#define HK_CODE_MAX_US        120000000LL // pairing never reported as ended
#define WIFI_LOST_DEBOUNCE_US 3000000LL
#define WIFI_CONFIG_POLL_US   2000000LL
#define POLL_MS \
  (CONFIG_DISPLAY_UPDATE_MS > 500 ? 500 : CONFIG_DISPLAY_UPDATE_MS)

// What the shared state said when the task last looked.
typedef struct {
  display_snapshot_t play;
  bool dirty;
  bool hk_pairing;
  char hk_code[12];
  bool volume_visible;
  int volume_percent;
  int64_t activity_us;
} view_t;

// Owned by the display task alone.
static struct {
  screen_t screen;
  int frame; // frames drawn since the screen was entered
  int64_t next_us;
  bool boot_active;
  int boot_step;
  bool connect_active;
  int connect_step;
  int64_t wifi_down_since_us;
  bool wifi_configured;
  int64_t wifi_config_checked_us;
  int64_t local_activity_us; // activity the task noticed itself (Wi-Fi)
  bool power_save;
} s_task_state;

static void take_view(view_t *view, int64_t now) {
  snapshot_playback(&view->play);

  taskENTER_CRITICAL(&s_display_mux);
  view->dirty = s_display.dirty;
  s_display.dirty = false;
  if (s_display.connect_anim) {
    s_display.connect_anim = false;
    s_task_state.connect_active = true;
    s_task_state.connect_step = 0;
  }
  if (s_display.hk_pairing && now >= s_display.hk_until_us) {
    s_display.hk_pairing = false;
  }
  view->hk_pairing = s_display.hk_pairing;
  memcpy(view->hk_code, s_display.hk_code, sizeof(view->hk_code));
  view->volume_visible = now < s_display.volume_until_us;
  view->volume_percent = s_display.volume_percent;
  view->activity_us = s_display.activity_us;
  taskEXIT_CRITICAL(&s_display_mux);
}

static void note_activity(int64_t now) {
  s_task_state.local_activity_us = now;
}

// Wi-Fi state, polled: nothing announces it. Returns the screen it demands,
// or SCREEN_NONE when the link is fine.
static screen_t poll_wifi(int64_t now) {
  const bool up =
      !s_status || !s_status->wifi_connected || s_status->wifi_connected();
  if (up) {
    if (s_task_state.wifi_down_since_us != 0) {
      s_task_state.wifi_down_since_us = 0;
      note_activity(now);
    }
    return SCREEN_NONE;
  }

  if (s_task_state.wifi_down_since_us == 0) {
    s_task_state.wifi_down_since_us = now;
    s_task_state.wifi_config_checked_us = 0;
  }
  // Stored credentials sit in NVS, so look rarely.
  if (s_task_state.wifi_config_checked_us == 0 ||
      now - s_task_state.wifi_config_checked_us >= WIFI_CONFIG_POLL_US) {
    s_task_state.wifi_configured =
        !s_status || !s_status->wifi_configured || s_status->wifi_configured();
    s_task_state.wifi_config_checked_us = now;
  }
  if (!s_task_state.wifi_configured) {
    return SCREEN_SETUP; // first-time setup: never the "no internet" screen
  }
  if (now - s_task_state.wifi_down_since_us >= WIFI_LOST_DEBOUNCE_US) {
    return SCREEN_NO_WIFI;
  }
  return SCREEN_NONE; // still connecting; don't flash the dinosaur
}

// True once the sender has said what it is playing. Progress-only updates carry
// no text, so they don't count.
static bool has_track_info(const display_snapshot_t *play) {
  return play->title[0] || play->artist[0] || play->album[0];
}

static screen_t pick_screen(const view_t *view, int64_t now, screen_t wifi,
                            bool radio_loading) {
  if (s_task_state.boot_active) {
    return SCREEN_BOOT;
  }
  if (view->hk_pairing) {
    return SCREEN_HK_CODE;
  }
  if (s_task_state.connect_active) {
    return SCREEN_CONNECT;
  }
  if (view->volume_visible) {
    return SCREEN_VOLUME;
  }
  if (wifi != SCREEN_NONE) {
    return wifi;
  }
  if (radio_loading) {
    return SCREEN_RADIO;
  }

  const int64_t last = view->activity_us > s_task_state.local_activity_us
                           ? view->activity_us
                           : s_task_state.local_activity_us;
  const int64_t idle_us = now - last;
  const int64_t standby_us = (int64_t)CONFIG_DISPLAY_STANDBY_TIMEOUT_MS * 1000;
  const int64_t blank_us = (int64_t)CONFIG_DISPLAY_BLANK_TIMEOUT_MS * 1000;

  // An AirPlay sender that has connected but not yet said what it is playing
  // has nothing for the track screen. Rest on standby (the logo, when the
  // standby animation is disabled) until its title, artist or album arrives.
  // Audio already playing keeps the panel on; with nothing playing it sleeps
  // on the same timing as any other idle panel.
  const bool awaiting_track = !view->play.radio &&
                              view->play.state != DISPLAY_STATE_STANDBY &&
                              !has_track_info(&view->play);
  if (awaiting_track) {
    if (view->play.state != DISPLAY_STATE_PLAYING && blank_us > 0 &&
        idle_us >= standby_us + blank_us) {
      return SCREEN_OFF;
    }
    return standby_us > 0 ? SCREEN_STANDBY : SCREEN_IDLE;
  }

  // Playing, or a source that has just connected, keeps the panel on. A
  // paused session counts as idle, so the panel can still rest.
  const bool busy = view->play.state == DISPLAY_STATE_PLAYING ||
                    view->play.state == DISPLAY_STATE_CONNECTED;
  if (busy) {
    return SCREEN_PLAYBACK;
  }

  if (blank_us > 0 && idle_us >= standby_us + blank_us) {
    return SCREEN_OFF;
  }
  if (standby_us > 0 && idle_us >= standby_us) {
    return SCREEN_STANDBY;
  }
  if (view->play.state == DISPLAY_STATE_PAUSED) {
    return SCREEN_PLAYBACK;
  }
  return SCREEN_IDLE;
}

// ============================================================================
// Display task
// ============================================================================

static void enter_screen(screen_t screen) {
  const screen_t previous = s_task_state.screen;
  s_task_state.screen = screen;
  s_task_state.next_us = 0;
  s_shadow_valid = false; // repaint the whole panel on a change of screen

  // The volume overlay is transparent to animations underneath it, which
  // carry on from the frame they were on.
  if (previous != SCREEN_VOLUME && screen != SCREEN_VOLUME) {
    s_task_state.frame = 0;
  }
  if (screen == SCREEN_NO_WIFI && previous != SCREEN_VOLUME) {
    screen_dino_reset();
  }
  if (screen == SCREEN_PLAYBACK) {
    scroll_restart();
  }

  const bool off = (screen == SCREEN_OFF);
  __atomic_store_n(&s_standby, off || screen == SCREEN_STANDBY,
                   __ATOMIC_RELAXED);
  if (off != s_task_state.power_save) {
    u8g2_SetPowerSave(&s_u8g2, off ? 1 : 0);
    s_task_state.power_save = off;
    s_shadow_valid = false; // RAM may not survive; repaint everything
  }
}

// Draw one frame of the current screen. Sets next_us to when the next frame
// is due, or INT64_MAX when the screen only changes on an event.
static void draw_screen(const view_t *view, int64_t now) {
  int delay_ms = 0;
  s_task_state.next_us = INT64_MAX;

  // Whatever the previous screen left in the buffer must not show through. The
  // screens mostly clear it themselves; doing it here covers every one.
  u8g2_ClearBuffer(&s_u8g2);

  switch (s_task_state.screen) {
  case SCREEN_BOOT:
    if (!screen_boot_step(s_task_state.boot_step++, &delay_ms)) {
      s_task_state.boot_active = false;
      note_activity(now);
      return; // nothing drawn; the loop picks the next screen at once
    }
    s_task_state.next_us = now + (int64_t)delay_ms * 1000;
    break;
  case SCREEN_CONNECT:
    if (!screen_paired_step(s_task_state.connect_step++, &delay_ms)) {
      s_task_state.connect_active = false;
      note_activity(now);
      return;
    }
    s_task_state.next_us = now + (int64_t)delay_ms * 1000;
    break;
  case SCREEN_HK_CODE:
    screen_homekit_code_frame(s_task_state.frame++, view->hk_code);
    s_task_state.next_us = now + SCREEN_FRAME_MS_STANDARD * 1000;
    break;
  case SCREEN_VOLUME:
    screen_volume(view->volume_percent);
    break; // redrawn on a change; pick_screen() drops it after VOLUME_SHOW_US
  case SCREEN_SETUP:
    screen_setup_frame(s_task_state.frame++);
    s_task_state.next_us = now + SCREEN_FRAME_MS_STANDARD * 1000;
    break;
  case SCREEN_NO_WIFI:
    screen_dino_frame(esp_random());
    s_task_state.next_us = now + SCREEN_FRAME_MS_DINO * 1000;
    break;
  case SCREEN_RADIO:
    screen_radio_connecting_frame(s_task_state.frame++);
    s_task_state.next_us = now + SCREEN_FRAME_MS_STANDARD * 1000;
    break;
  case SCREEN_STANDBY:
    screen_standby_frame(s_task_state.frame++);
    s_task_state.next_us = now + SCREEN_FRAME_MS_STANDARD * 1000;
    break;
  case SCREEN_IDLE:
    screen_idle();
    break;
  case SCREEN_PLAYBACK: {
    draw_playback(&view->play);
    // A plain delay would add each render to the frame period, tying the
    // scroll speed to I2C timing rather than to the clock; scroll_tick()
    // steps on elapsed time instead.
    if (s_scroll.active) {
      s_task_state.next_us = now + (int64_t)SCROLL_INTERVAL_MS * 1000;
    } else if (view->play.state == DISPLAY_STATE_PLAYING) {
      s_task_state.next_us = now + 1000000;
    }
    break;
  }
  case SCREEN_OFF:
  case SCREEN_NONE:
    return; // panel is off; nothing to draw
  }

  send_dirty_rows();
}

static void display_task(void *pvParameters) {
  (void)pvParameters;

  s_task_state.boot_active = true;
  s_task_state.wifi_configured = true;

  while (1) {
    const int64_t now = esp_timer_get_time();

    view_t view;
    take_view(&view, now);
    const screen_t wifi = poll_wifi(now);
    const bool radio_loading =
        s_status && s_status->radio_loading && s_status->radio_loading();
    const screen_t screen = pick_screen(&view, now, wifi, radio_loading);

    if (screen != s_task_state.screen) {
      enter_screen(screen);
      view.dirty = true;
    }

    if (view.dirty || now >= s_task_state.next_us) {
      draw_screen(&view, now);
      if (s_task_state.screen == SCREEN_BOOT && !s_task_state.boot_active) {
        continue; // boot just finished
      }
      if (s_task_state.screen == SCREEN_CONNECT &&
          !s_task_state.connect_active) {
        continue;
      }
    }

    // Sleep until the next frame, the end of the volume overlay, or the next
    // status poll, whichever is first; an event wakes the task early.
    int64_t wake_us = now + (int64_t)POLL_MS * 1000;
    if (s_task_state.next_us < wake_us) {
      wake_us = s_task_state.next_us;
    }
    if (s_task_state.screen == SCREEN_VOLUME) {
      taskENTER_CRITICAL(&s_display_mux);
      const int64_t until = s_display.volume_until_us;
      taskEXIT_CRITICAL(&s_display_mux);
      if (until < wake_us) {
        wake_us = until;
      }
    }
    const int64_t wait_us = wake_us - esp_timer_get_time();
    if (wait_us > 0) {
      TickType_t ticks = pdMS_TO_TICKS((wait_us + 999) / 1000);
      if (ticks == 0) {
        ticks = 1;
      }
      ulTaskNotifyTake(pdTRUE, ticks);
    } else {
      taskYIELD(); // already late; let lower-priority tasks run
    }
  }
}

// ============================================================================
// Event entry points
// ============================================================================

void display_set_status_ops(const display_status_ops_t *ops) {
  s_status = ops;
}

void display_notify_volume_db(float volume_db) {
  int percent;
  if (volume_db <= -30.0f) {
    percent = 0; // AirPlay mute, -144 dB included
  } else if (volume_db >= 0.0f) {
    percent = 100;
  } else {
    percent = (int)((volume_db + 30.0f) * 100.0f / 30.0f + 0.5f);
    if (percent < 1) {
      percent = 1; // audible, so never "MUTE"
    }
  }

  taskENTER_CRITICAL(&s_display_mux);
  const bool changed =
      !s_display.volume_seen || percent != s_display.volume_percent;
  s_display.volume_seen = true;
  s_display.volume_percent = percent;
  s_display.volume_db = volume_db;
  // The sender states its volume when a session starts, before the client is
  // "connected". That is a restore, not a change the listener made.
  const bool show = changed && s_display.state != DISPLAY_STATE_STANDBY;
  if (show) {
    const int64_t now = esp_timer_get_time();
    s_display.volume_until_us = now + VOLUME_SHOW_US; // restart the 2 s
    s_display.activity_us = now;
    s_display.dirty = true;
  }
  taskEXIT_CRITICAL(&s_display_mux);

  if (show) {
    display_wake();
  }
}

void display_notify_homekit(display_homekit_event_t event,
                            const char *setup_code) {
  taskENTER_CRITICAL(&s_display_mux);
  const int64_t now = esp_timer_get_time();
  switch (event) {
  case DISPLAY_HOMEKIT_PAIRING_STARTED:
    if (setup_code && setup_code[0]) {
      snprintf(s_display.hk_code, sizeof(s_display.hk_code), "%s", setup_code);
      s_display.hk_pairing = true;
      s_display.hk_until_us = now + HK_CODE_MAX_US;
    }
    break;
  case DISPLAY_HOMEKIT_PAIRING_ENDED:
    s_display.hk_pairing = false;
    break;
  case DISPLAY_HOMEKIT_PAIRED:
    s_display.hk_pairing = false;
    s_display.connect_anim = true;
    break;
  }
  s_display.activity_us = now;
  s_display.dirty = true;
  taskEXIT_CRITICAL(&s_display_mux);

  display_wake();
}

bool display_is_standby(void) {
  return __atomic_load_n(&s_standby, __ATOMIC_RELAXED);
}

// ============================================================================
// Initialization
// ============================================================================

void display_init(void *bus) {
#if defined(CONFIG_DISPLAY_BUS_SPI)
  ESP_LOGI(
      TAG, "Initializing OLED display (SPI: CLK=%d MOSI=%d CS=%d DC=%d RST=%d)",
      CONFIG_DISPLAY_SPI_CLK, CONFIG_DISPLAY_SPI_MOSI, CONFIG_DISPLAY_SPI_CS,
      CONFIG_DISPLAY_SPI_DC, CONFIG_DISPLAY_SPI_RST);

  u8g2_esp32_hal_t hal = U8G2_ESP32_HAL_DEFAULT;
  if (bus == NULL) {
    hal.bus.spi.clk = CONFIG_DISPLAY_SPI_CLK;
    hal.bus.spi.mosi = CONFIG_DISPLAY_SPI_MOSI;
  }
  hal.bus.spi.cs = CONFIG_DISPLAY_SPI_CS;
  hal.dc = CONFIG_DISPLAY_SPI_DC;
  hal.reset = CONFIG_DISPLAY_SPI_RST;
  u8g2_esp32_hal_init(hal);
  if (bus != NULL) {
    u8g2_esp32_hal_set_spi_host((spi_host_device_t)(intptr_t)bus);
  }

  // Setup u8g2 for the selected display driver and height (SPI)
#if defined(CONFIG_DISPLAY_DRIVER_SH1106)
#if defined(CONFIG_DISPLAY_HEIGHT_32)
  u8g2_Setup_sh1106_128x32_visionox_f(&s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb,
                                      u8g2_esp32_gpio_and_delay_cb);
#else
  u8g2_Setup_sh1106_128x64_noname_f(&s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb,
                                    u8g2_esp32_gpio_and_delay_cb);
#endif
#elif defined(CONFIG_DISPLAY_DRIVER_SSD1309)
  u8g2_Setup_ssd1309_128x64_noname0_f(&s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb,
                                      u8g2_esp32_gpio_and_delay_cb);
#elif defined(CONFIG_DISPLAY_DRIVER_SH1107)
  u8g2_Setup_sh1107_seeed_128x128_f(&s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb,
                                    u8g2_esp32_gpio_and_delay_cb);
#else // SSD1306 (default)
#if defined(CONFIG_DISPLAY_HEIGHT_32)
  u8g2_Setup_ssd1306_128x32_univision_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#else
  u8g2_Setup_ssd1306_128x64_vcomh0_f(&s_u8g2, U8G2_R0, u8g2_esp32_spi_byte_cb,
                                     u8g2_esp32_gpio_and_delay_cb);
#endif
#endif

#else // I2C (default)
  ESP_LOGI(TAG, "Initializing OLED display (I2C: SDA=%d SCL=%d addr=0x%02x)",
           CONFIG_DISPLAY_I2C_SDA, CONFIG_DISPLAY_I2C_SCL,
           CONFIG_DISPLAY_I2C_ADDR);

  // Bus must be supplied by the board; display cannot init without one.
  if (bus == NULL) {
    ESP_LOGW(TAG, "No I2C bus supplied — display disabled");
    return;
  }
  i2c_master_bus_handle_t i2c_bus = (i2c_master_bus_handle_t)bus;

  // Probe for the display before attempting init. OLED controllers can take
  // up to 100ms to boot after power-on, so retry a few times with delays.
  bool display_found = false;
  for (int attempt = 0; attempt < 5; attempt++) {
    if (attempt > 0) {
      vTaskDelay(pdMS_TO_TICKS(50));
      i2c_master_bus_reset(i2c_bus);
    }
    if (i2c_master_probe(i2c_bus, CONFIG_DISPLAY_I2C_ADDR, 100) == ESP_OK) {
      display_found = true;
      break;
    }
    ESP_LOGD(TAG, "Display probe attempt %d failed", attempt + 1);
  }

  if (!display_found) {
    ESP_LOGW(
        TAG,
        "No OLED display at I2C addr 0x%02x after retries — display disabled",
        CONFIG_DISPLAY_I2C_ADDR);
    i2c_master_bus_reset(i2c_bus);
    // Scan the bus so the caller can see what is actually present
    ESP_LOGW(TAG, "Scanning I2C bus for devices...");
    bool found_any = false;
    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
      if (i2c_master_probe(i2c_bus, addr, 10) == ESP_OK) {
        ESP_LOGW(TAG, "  found device at 0x%02x", addr);
        found_any = true;
      }
    }
    if (!found_any) {
      ESP_LOGW(TAG, "  no devices found on I2C bus");
    }
    return;
  }

  // Configure the ESP32 HAL for I2C
  u8g2_esp32_hal_t hal = U8G2_ESP32_HAL_DEFAULT;
  u8g2_esp32_hal_init(hal);
  u8g2_esp32_hal_set_i2c_bus(i2c_bus);

  // Setup u8g2 for the selected display driver and height (I2C)
#if defined(CONFIG_DISPLAY_DRIVER_SH1106)
#if defined(CONFIG_DISPLAY_HEIGHT_32)
  u8g2_Setup_sh1106_i2c_128x32_visionox_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#else
  u8g2_Setup_sh1106_i2c_128x64_noname_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#endif
#elif defined(CONFIG_DISPLAY_DRIVER_SSD1309)
  u8g2_Setup_ssd1309_i2c_128x64_noname0_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#elif defined(CONFIG_DISPLAY_DRIVER_SH1107)
  u8g2_Setup_sh1107_i2c_seeed_128x128_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#else // SSD1306 (default)
#if defined(CONFIG_DISPLAY_HEIGHT_32)
  u8g2_Setup_ssd1306_i2c_128x32_univision_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#else
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(
      &s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb, u8g2_esp32_gpio_and_delay_cb);
#endif
#endif

  // Set I2C address (u8x8 expects left-shifted 7-bit address)
  u8x8_SetI2CAddress(&s_u8g2.u8x8, CONFIG_DISPLAY_I2C_ADDR << 1);
#endif // DISPLAY_BUS

  u8g2_InitDisplay(&s_u8g2);
  u8g2_SetPowerSave(&s_u8g2, 0);

#ifdef CONFIG_DISPLAY_FLIP
  u8g2_SetFlipMode(&s_u8g2, 1);
#endif

  u8g2_ClearBuffer(&s_u8g2);
  u8g2_SendBuffer(&s_u8g2);

  gfx_init(&s_u8g2);

  // Initialize state
  s_display.state = DISPLAY_STATE_STANDBY;
  s_display.activity_us = esp_timer_get_time();

  // Register for playback events
  playback_events_register(on_playback_event, NULL);

  // Start the display task, which runs the boot animation first. Left
  // unpinned: SendBuffer blocks eight times a frame, and the audio core wakes
  // every 5.8 ms, so affinity there is costly. The stack stays in internal RAM
  // (xTaskCreate) as the project requires; it is larger than before for the
  // screen renderers.
  xTaskCreate(display_task, "display", 5120, NULL, 3, &s_task);

  ESP_LOGI(TAG, "OLED display initialized");
}
