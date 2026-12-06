// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "display_screens.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

// Arduino's constants, so the arithmetic below rounds as the sketches did.
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define TWO_PI     6.283185307179586476925286766559
#define HALF_PI    1.5707963267948966192313216916398

#define SCREEN_WIDTH 128

static void print_centered_at(const char *s, int y) {
  gfx_text((SCREEN_WIDTH - (int)strlen(s) * 6) / 2, y, s);
}

// ============================================================================
// Boot animation (boot_animation.ino)
// ============================================================================
// Phase 1: sound ripples pulse out from the centre
// Phase 2: a line expands, the title types in, a progress bar fills
// Phase 3: a quick flash, then hand over to the application

static const char *BOOT_TITLE = "AUDIO HUB";
static const char *BOOT_SUBTITLE = "HI-FI STREAMER";

enum {
  BOOT_RIPPLE_FRAMES = 40,
  BOOT_LINE_FRAMES = 16,     // width 2, 10, ... 122
  BOOT_TITLE_CHARS = 9,      // strlen(BOOT_TITLE)
  BOOT_PROGRESS_FRAMES = 26, // 0, 4, ... 100
};
#define BOOT_FIRST_LINE     BOOT_RIPPLE_FRAMES
#define BOOT_FIRST_TITLE    (BOOT_FIRST_LINE + BOOT_LINE_FRAMES)
#define BOOT_SUBTITLE_STEP  (BOOT_FIRST_TITLE + BOOT_TITLE_CHARS)
#define BOOT_FIRST_PROGRESS (BOOT_SUBTITLE_STEP + 1)
#define BOOT_FLASH_ON       (BOOT_FIRST_PROGRESS + BOOT_PROGRESS_FRAMES)
#define BOOT_FLASH_OFF      (BOOT_FLASH_ON + 1)
#define BOOT_STEP_COUNT     (BOOT_FLASH_OFF + 1)

static void boot_ripples(int f) {
  const int cx = 64, cy = 32;
  gfx_clear();
  for (int k = 0; k < 3; k++) {
    if (f < k * 8) {
      continue; // stagger the rings
    }
    int r = ((f - k * 8) * 3) % 70;
    if (r > 3) {
      gfx_circle(cx, cy, r, GFX_WHITE);
    }
  }
  // Centre dot "beats" with the pulses
  int dot = 3 + ((f / 4) % 2);
  gfx_fill_circle(cx, cy, dot, GFX_WHITE);
}

static void draw_logo_frame(int title_chars, bool show_subtitle, int progress,
                            int line_width) {
  gfx_clear();

  // Centre line
  int x = (SCREEN_WIDTH - line_width) / 2;
  gfx_hline(x, 31, line_width, GFX_WHITE);
  gfx_hline(x, 32, line_width, GFX_WHITE);

  // Title (size 2 = 12px per char, 9 chars = 108px)
  if (title_chars > 0) {
    char buf[16];
    strncpy(buf, BOOT_TITLE, (size_t)title_chars);
    buf[title_chars] = '\0';
    gfx_text_style(2, GFX_WHITE);
    gfx_text(10, 10, buf);
  }

  // Subtitle
  if (show_subtitle) {
    gfx_text_style(1, GFX_WHITE);
    gfx_text((SCREEN_WIDTH - (int)strlen(BOOT_SUBTITLE) * 6) / 2, 38,
             BOOT_SUBTITLE);
  }

  // Progress bar
  if (progress >= 0) {
    gfx_rect(14, 53, 100, 7, GFX_WHITE);
    gfx_fill_rect(16, 55, progress * 96 / 100, 3, GFX_WHITE); // map(0..100)
  }
}

// The sketch inverts the panel for the flash. Inverting the buffer does the
// same to the picture without needing a controller command, which not every
// supported controller shares.
static void invert_buffer(void) {
  u8g2_t *u8g2 = gfx_u8g2();
  uint8_t *buf = u8g2_GetBufferPtr(u8g2);
  const size_t total = (size_t)u8g2_GetBufferTileWidth(u8g2) * 8 *
                       u8g2_GetBufferTileHeight(u8g2);
  for (size_t i = 0; i < total; i++) {
    buf[i] ^= 0xFF;
  }
}

bool screen_boot_step(int step, int *delay_ms) {
  if (step < 0 || step >= BOOT_STEP_COUNT) {
    return false;
  }
  if (step < BOOT_FIRST_LINE) {
    boot_ripples(step);
    *delay_ms = 25;
  } else if (step < BOOT_FIRST_TITLE) {
    // Line expands outward from the centre
    draw_logo_frame(0, false, -1, 2 + 8 * (step - BOOT_FIRST_LINE));
    *delay_ms = 12;
  } else if (step < BOOT_SUBTITLE_STEP) {
    // Title types in letter by letter
    draw_logo_frame(step - BOOT_FIRST_TITLE + 1, false, -1, SCREEN_WIDTH);
    *delay_ms = 70;
  } else if (step == BOOT_SUBTITLE_STEP) {
    draw_logo_frame(BOOT_TITLE_CHARS, true, -1, SCREEN_WIDTH);
    *delay_ms = 200;
  } else if (step < BOOT_FLASH_ON) {
    // Progress bar fills; the sketch holds the full bar for 150 ms more
    const int p = (step - BOOT_FIRST_PROGRESS) * 4;
    draw_logo_frame(BOOT_TITLE_CHARS, true, p, SCREEN_WIDTH);
    *delay_ms = (step == BOOT_FLASH_ON - 1) ? 18 + 150 : 18;
  } else if (step == BOOT_FLASH_ON) {
    draw_logo_frame(BOOT_TITLE_CHARS, true, 100, SCREEN_WIDTH);
    invert_buffer();
    *delay_ms = 90;
  } else {
    draw_logo_frame(BOOT_TITLE_CHARS, true, 100, SCREEN_WIDTH);
    *delay_ms = 150;
  }
  return true;
}

void screen_idle(void) {
  draw_logo_frame(BOOT_TITLE_CHARS, true, -1, SCREEN_WIDTH);
}

// ============================================================================
// Device connected (device_paired_animation.ino)
// ============================================================================
// Phase 1: "PAIRING" with data packets travelling hub -> device
// Phase 2: the link closes from both ends and meets in the middle
// Phase 3: the screen cuts to a single "CONNECTED" message

#define LINK_Y     31 // link is 2px thick (LINK_Y and LINK_Y + 1)
#define LINK_LEFT  32
#define LINK_RIGHT 100

#define PAIR_PACKET_FRAMES  44
#define PAIR_CLOSE_FRAMES   18
#define PAIR_CONNECTED_STEP (PAIR_PACKET_FRAMES + PAIR_CLOSE_FRAMES)
#define PAIR_STEP_COUNT     (PAIR_CONNECTED_STEP + 1)

// Speaker hub on the left, phone on the right
static void draw_devices(void) {
  // Hub
  gfx_round_rect(4, 16, 24, 32, 3, GFX_WHITE);
  gfx_circle(16, 36, 7, GFX_WHITE);
  gfx_fill_circle(16, 36, 2, GFX_WHITE);
  gfx_circle(16, 25, 2, GFX_WHITE);

  // Phone
  gfx_round_rect(104, 16, 20, 32, 3, GFX_WHITE);
  gfx_rect(108, 20, 12, 20, GFX_WHITE);
  gfx_fill_circle(114, 44, 1, GFX_WHITE);
}

//   dot_offset : >= 0 draws travelling packets, -1 hides them
//   line_len   : 0..34, how far the link has closed from each end
static void draw_pair_scene(const char *title, int dot_offset, int line_len) {
  gfx_clear();
  gfx_text_style(1, GFX_WHITE);
  print_centered_at(title, 2);
  draw_devices();

  if (dot_offset >= 0) {
    for (int x = LINK_LEFT + dot_offset; x <= LINK_RIGHT - 4; x += 10) {
      gfx_fill_rect(x, LINK_Y, 3, 2, GFX_WHITE);
    }
  }

  if (line_len > 0) {
    gfx_hline(LINK_LEFT, LINK_Y, line_len, GFX_WHITE);
    gfx_hline(LINK_LEFT, LINK_Y + 1, line_len, GFX_WHITE);
    gfx_hline(LINK_RIGHT - line_len + 1, LINK_Y, line_len, GFX_WHITE);
    gfx_hline(LINK_RIGHT - line_len + 1, LINK_Y + 1, line_len, GFX_WHITE);
  }
}

bool screen_paired_step(int step, int *delay_ms) {
  if (step < 0 || step >= PAIR_STEP_COUNT) {
    return false;
  }
  if (step < PAIR_PACKET_FRAMES) {
    // Phase 1: searching / pairing
    draw_pair_scene("PAIRING", (step * 2) % 10, 0);
    *delay_ms = 20;
  } else if (step < PAIR_CONNECTED_STEP) {
    // Phase 2: link closes from both ends; the sketch pauses 100 ms on the
    // closed link before cutting to the message
    const int s = step - PAIR_PACKET_FRAMES;
    draw_pair_scene("PAIRING", -1, s * 2);
    *delay_ms = (s == PAIR_CLOSE_FRAMES - 1) ? 15 + 100 : 15;
  } else {
    // Phase 3: connection established, show only CONNECTED
    gfx_clear();
    gfx_text_style(2, GFX_WHITE); // 12px per char, 9 chars = 108px
    gfx_text((SCREEN_WIDTH - 9 * 12) / 2, 24, "CONNECTED");
    *delay_ms = 2000;
  }
  return true;
}

// ============================================================================
// Dinosaur "no internet" (dino_no_internet.ino)
// ============================================================================
// The dino runs straight into the first cactus, gets stuck in it, and its eye
// turns into a cross. The scene then stays frozen under an inverted
// "ERROR 404" bar and a "NO INTERNET" line.

#define GROUND_Y 58 // ground line
#define DINO_X   10
#define DINO_H   20 // dino is 18 wide x 20 tall
#define SPEED    4  // px per frame for ground + cactus
#define CRASH_X  24 // cactus stops here, overlapping the dino's snout

static struct {
  bool crashed;
  int shake_frames; // short jolt right after impact
  int leg_timer;
  int ground_scroll;
  int cloud_x;
  int cactus_x;
  unsigned long frame_count;
} s_dino;

// Ground bumps (x positions along a 128px loop)
static const int BUMP_X[8] = {5, 22, 41, 60, 77, 95, 110, 125};
static const int BUMP_W[8] = {3, 2, 4, 2, 3, 2, 5, 2};

void screen_dino_reset(void) {
  s_dino.crashed = false;
  s_dino.shake_frames = 0;
  s_dino.leg_timer = 0;
  s_dino.ground_scroll = 0;
  s_dino.cloud_x = 90;
  s_dino.cactus_x = 100; // short run-up (~0.5s); lands exactly on CRASH_X
  s_dino.frame_count = 0;
}

static void dino_draw_header(void) {
  gfx_text_style(1, GFX_WHITE);

  // Inverted "ERROR 404" bar
  gfx_fill_rect(0, 0, SCREEN_WIDTH, 10, GFX_WHITE);
  gfx_text_style(1, GFX_BLACK);
  print_centered_at("ERROR 404", 1);

  // Subtitle
  gfx_text_style(1, GFX_WHITE);
  print_centered_at("NO INTERNET", 13);
}

static void dino_draw_cloud(void) {
  gfx_round_rect(s_dino.cloud_x, 26, 16, 6, 3, GFX_WHITE);
}

static void dino_draw_ground(void) {
  gfx_hline(0, GROUND_Y, SCREEN_WIDTH, GFX_WHITE);
  for (int i = 0; i < 8; i++) {
    int x = ((BUMP_X[i] - s_dino.ground_scroll) % SCREEN_WIDTH + SCREEN_WIDTH) %
            SCREEN_WIDTH;
    gfx_hline(x, GROUND_Y + 3 + (i & 1) * 2, BUMP_W[i], GFX_WHITE);
  }
}

// Dino, built from rectangles. (x, y) is the top-left corner.
// When crashed: both legs planted and the eye becomes an X.
static void dino_draw(int x, int y, bool is_crashed, int step) {
  // Head
  gfx_fill_rect(x + 9, y, 9, 7, GFX_WHITE);
  if (is_crashed) {
    // X eye (3x3 cross)
    gfx_pixel(x + 12, y + 1, GFX_BLACK);
    gfx_pixel(x + 14, y + 1, GFX_BLACK);
    gfx_pixel(x + 13, y + 2, GFX_BLACK);
    gfx_pixel(x + 12, y + 3, GFX_BLACK);
    gfx_pixel(x + 14, y + 3, GFX_BLACK);
  } else {
    gfx_fill_rect(x + 13, y + 1, 2, 2, GFX_BLACK); // normal eye
  }
  gfx_hline(x + 14, y + 5, 4, GFX_BLACK); // mouth

  // Body, arm and tail
  gfx_fill_rect(x + 6, y + 6, 10, 9, GFX_WHITE);
  gfx_fill_rect(x + 16, y + 10, 2, 2, GFX_WHITE);
  gfx_fill_rect(x + 2, y + 8, 5, 4, GFX_WHITE);
  gfx_fill_rect(x, y + 6, 3, 3, GFX_WHITE);

  // Legs: alternate while running, both down when crashed
  int left_leg = is_crashed ? 5 : (step == 0 ? 5 : 2);
  int right_leg = is_crashed ? 5 : (step == 0 ? 2 : 5);
  gfx_fill_rect(x + 7, y + 15, 3, left_leg, GFX_WHITE);
  gfx_fill_rect(x + 12, y + 15, 3, right_leg, GFX_WHITE);
}

// Cactus, 7px wide. (x, GROUND_Y - h) is the top-left corner.
static void dino_draw_cactus(int x, int h) {
  int top = GROUND_Y - h;
  gfx_fill_rect(x + 2, top, 3, h, GFX_WHITE); // trunk
  gfx_fill_rect(x, top + 4, 2, 5, GFX_WHITE); // left arm
  gfx_fill_rect(x, top + 8, 3, 2, GFX_WHITE);
  gfx_fill_rect(x + 5, top + 6, 2, 5, GFX_WHITE); // right arm
  gfx_fill_rect(x + 4, top + 10, 3, 2, GFX_WHITE);
}

static void dino_update_scene(uint32_t random_value) {
  s_dino.frame_count++;

  // The cloud keeps drifting even after the crash
  if (s_dino.frame_count % 3 == 0) {
    s_dino.cloud_x--;
  }
  if (s_dino.cloud_x < -16) {
    s_dino.cloud_x = SCREEN_WIDTH + (int)(random_value % 40);
  }

  if (!s_dino.crashed) {
    s_dino.ground_scroll += SPEED;
    s_dino.cactus_x -= SPEED;
    if (s_dino.frame_count % 3 == 0) {
      s_dino.leg_timer ^= 1;
    }

    // Impact: freeze the world and jolt the dino
    if (s_dino.cactus_x <= CRASH_X) {
      s_dino.cactus_x = CRASH_X;
      s_dino.crashed = true;
      s_dino.shake_frames = 8;
    }
  } else if (s_dino.shake_frames > 0) {
    s_dino.shake_frames--;
  }
}

void screen_dino_frame(uint32_t random_value) {
  dino_update_scene(random_value);

  gfx_clear();
  dino_draw_header();
  dino_draw_cloud();
  dino_draw_ground();
  dino_draw_cactus(s_dino.cactus_x, 15);

  int dino_x = DINO_X;
  if (s_dino.crashed && s_dino.shake_frames > 0) {
    dino_x += (s_dino.shake_frames % 2) ? -1 : 1; // quick jolt on impact
  }
  dino_draw(dino_x, GROUND_Y - DINO_H, s_dino.crashed, s_dino.leg_timer);
}

// ============================================================================
// HomeKit setup code (homekit_code_screen.ino)
// ============================================================================
// A small house icon, "SETUP CODE", and the code in large type. The digits
// scramble and lock in one by one (each flashes as it lands), then a light
// segment sweeps under the code while a status dot pulses in the corner. The
// reveal replays every ~14 seconds.

#define HK_LOOP_FRAMES 360 // reveal replays every 360 frames (~14 s)
#define HK_FIRST_LOCK  12  // frame when the first digit locks
#define HK_LOCK_STEP   5   // frames between digit locks
#define HK_CODE_MAX    10  // "XXX-XX-XXX" fills 120 of the 128 pixels

// Simple house outline, about 15x11 px
static void draw_house_icon(int x, int y) {
  gfx_line(x, y + 6, x + 7, y, GFX_WHITE);      // roof left
  gfx_line(x + 7, y, x + 14, y + 6, GFX_WHITE); // roof right
  gfx_vline(x + 2, y + 6, 5, GFX_WHITE);        // left wall
  gfx_vline(x + 12, y + 6, 5, GFX_WHITE);       // right wall
  gfx_hline(x + 2, y + 10, 11, GFX_WHITE);      // floor
  gfx_rect(x + 6, y + 7, 3, 4, GFX_WHITE);      // door
}

// Pulsing status dot with an expanding ring, top-right
static void draw_status_dot(float t) {
  const int dx = 119, dy = 7;
  float pulse = (sinf(t * 3.0) + 1.0) / 2.0;
  gfx_fill_circle(dx, dy, 2 + (int)roundf(pulse), GFX_WHITE);

  float ring = fmodf(t * 0.8, 1.0);
  if (ring < 0.8) {
    gfx_circle(dx, dy, 4 + (int)(ring * 6), GFX_WHITE);
  }
}

// The code: digits scramble, then lock left to right with a quick flash
static void draw_code(int f, const char *code) {
  int len = (int)strlen(code);
  if (len > HK_CODE_MAX) {
    len = HK_CODE_MAX;
  }
  int start_x = (SCREEN_WIDTH - len * 12) / 2;
  const int code_y = 27;

  int digit_index = 0;

  for (int i = 0; i < len; i++) {
    char c = code[i];
    int x = start_x + i * 12;
    char one[2] = {c, '\0'};

    gfx_text_style(2, GFX_WHITE);
    if (c < '0' || c > '9') { // hyphens are always shown
      gfx_text(x, code_y, one);
      continue;
    }

    int lock_frame = HK_FIRST_LOCK + digit_index * HK_LOCK_STEP;
    digit_index++;

    if (f < lock_frame) {
      // Still scrambling
      int h = f / 2;
      one[0] = (char)('0' + ((h * 37 + i * 19 + (h * h) % 7) % 10));
      gfx_text(x, code_y, one);
    } else if (f < lock_frame + 3) {
      // Just locked: flash inverted
      gfx_fill_rect(x - 1, code_y - 1, 12, 17, GFX_WHITE);
      gfx_text_style(2, GFX_BLACK);
      gfx_text(x, code_y, one);
    } else {
      gfx_text(x, code_y, one);
    }
  }
}

// Dotted baseline with a bright segment sweeping across it
static void draw_sweep(int frame) {
  const int y = 48, x0 = 4, x1 = 124, seg_len = 20;

  for (int x = x0; x <= x1; x += 2) {
    gfx_pixel(x, y, GFX_WHITE);
  }

  int start = x0 + (frame * 3) % ((x1 - x0) + seg_len) - seg_len;
  int a = start > x0 ? start : x0;
  int b = (start + seg_len) < x1 ? (start + seg_len) : x1;
  if (b > a) {
    gfx_hline(a, y, b - a, GFX_WHITE);
    gfx_hline(a, y + 1, b - a, GFX_WHITE);
  }
}

void screen_homekit_code_frame(int frame, const char *code) {
  gfx_clear();
  float t = frame * 0.04;         // seconds
  int f = frame % HK_LOOP_FRAMES; // position inside the replay loop

  // Header
  draw_house_icon(2, 2);
  gfx_text_style(1, GFX_WHITE);
  gfx_text(20, 5, "HOMEKIT");
  draw_status_dot(t);

  // Label and code
  gfx_text_style(1, GFX_WHITE);
  print_centered_at("SETUP CODE", 16);
  draw_code(f, code);

  draw_sweep(frame);

  // Footer
  gfx_text_style(1, GFX_WHITE);
  print_centered_at("ENTER IN HOME APP", 55);
}

// ============================================================================
// Radio connecting (radio_connecting.ino)
// ============================================================================
// A radio telescope sits in the bottom-left corner and fires radio waves up
// toward the top-right of the screen. "RADIO" badge top-left, "CONNECTING"
// bottom-right.

// Dish geometry (angles in degrees: 0 = right, 90 = up)
static const float THETA = 30.0;      // direction the dish points
static const float DIR_X = 0.8660254; // cos(30 deg)
static const float DIR_Y = -0.5;      // -sin(30 deg), screen y grows downward
static const float V_X = 20.0;        // dish vertex (back of the bowl)
static const float V_Y = 46.0;
static const float DISH_R = 11.0; // bowl radius
static const float FEED_D = 9.5;  // feed horn distance from vertex

// Beam
static const int WAVE_SPACING = 16; // px between wave fronts
static const int WAVE_MAX_R = 112;  // wave travels this far before looping
static const int WAVE_SPEED = 3;    // px per frame
static const int BEAM_HALF = 22;    // half-angle of the beam in degrees

// Arc around (cx, cy). Angles in degrees: 0 = right, 90 = up, 180 = left.
static void draw_arc(float cx, float cy, float r, int a0, int a1,
                     int step_deg) {
  int px = 0, py = 0;
  bool first = true;
  for (int a = a0; a <= a1; a += step_deg) {
    float rad = a * DEG_TO_RAD;
    int x = (int)roundf(cx + r * cosf(rad));
    int y = (int)roundf(cy - r * sinf(rad));
    if (!first) {
      gfx_line(px, py, x, y, GFX_WHITE);
    }
    px = x;
    py = y;
    first = false;
  }
}

static void draw_badge(void) {
  gfx_fill_rect(0, 0, 36, 12, GFX_WHITE);
  gfx_text_style(1, GFX_BLACK);
  gfx_text(3, 2, "RADIO");
}

static void draw_telescope(void) {
  // Bowl: arc of a circle centred ahead of the dish, opening toward THETA
  float fx = V_X + DISH_R * DIR_X;
  float fy = V_Y + DISH_R * DIR_Y;
  int a_mid = (int)THETA + 180;
  int a0 = a_mid - 55;
  int a1 = a_mid + 55;
  draw_arc(fx, fy, DISH_R, a0, a1, 4);
  draw_arc(fx, fy, DISH_R - 1, a0, a1, 4); // thicker bowl

  // Rim end points
  int r0x = (int)roundf(fx + DISH_R * cosf(a0 * DEG_TO_RAD));
  int r0y = (int)roundf(fy - DISH_R * sinf(a0 * DEG_TO_RAD));
  int r1x = (int)roundf(fx + DISH_R * cosf(a1 * DEG_TO_RAD));
  int r1y = (int)roundf(fy - DISH_R * sinf(a1 * DEG_TO_RAD));

  // Feed horn on struts
  int hx = (int)roundf(V_X + FEED_D * DIR_X);
  int hy = (int)roundf(V_Y + FEED_D * DIR_Y);
  gfx_line(r0x, r0y, hx, hy, GFX_WHITE);
  gfx_line(r1x, r1y, hx, hy, GFX_WHITE);
  gfx_fill_circle(hx, hy, 1, GFX_WHITE);

  // Pivot, mast and tripod base
  int vx = (int)V_X, vy = (int)V_Y;
  gfx_fill_circle(vx, vy, 2, GFX_WHITE);
  gfx_line(vx, vy, vx, 61, GFX_WHITE);
  gfx_line(vx, 53, vx - 7, 61, GFX_WHITE);
  gfx_line(vx, 53, vx + 7, 61, GFX_WHITE);
}

// Wave fronts leave the feed horn and expand toward the top-right
static void draw_waves(int frame) {
  float hx = V_X + FEED_D * DIR_X;
  float hy = V_Y + FEED_D * DIR_Y;
  int count = WAVE_MAX_R / WAVE_SPACING;
  for (int k = 0; k < count; k++) {
    int r = (frame * WAVE_SPEED + k * WAVE_SPACING) % WAVE_MAX_R;
    if (r < 6) {
      continue;
    }
    draw_arc(hx, hy, (float)r, (int)THETA - BEAM_HALF, (int)THETA + BEAM_HALF,
             4);
  }
}

void screen_radio_connecting_frame(int frame) {
  gfx_clear();
  draw_waves(frame);
  draw_telescope();
  draw_badge();

  // Ground line
  gfx_hline(0, 61, SCREEN_WIDTH, GFX_WHITE);

  // Status text, bottom-right
  gfx_text_style(1, GFX_WHITE);
  gfx_text(SCREEN_WIDTH - 60 - 2, 51, "CONNECTING");
}

// ============================================================================
// Setup (setup_screen.ino)
// ============================================================================
// A gear turns slowly counter-clockwise in the centre while a comet of dots
// chases clockwise around it. "S E T U P" sits quietly at the bottom.

#define SETUP_CX 64
#define SETUP_CY 27

// Gear
#define GEAR_TEETH 8
static const float BODY_R = 8.0; // root of the teeth
static const float TIP_R = 12.0; // tip of the teeth
#define GEAR_HOLE_R 4
static const float GEAR_SPEED = 0.9; // radians per second

// Chase ring
#define RING_DOTS 16
#define RING_R    22

// One tooth: a trapezoid built from two triangles
static void draw_tooth(float angle) {
  float base_half = 0.30; // radians, width at the root
  float tip_half = 0.16;  // radians, width at the tip

  int b1x = SETUP_CX + (int)roundf(BODY_R * cosf(angle - base_half));
  int b1y = SETUP_CY + (int)roundf(BODY_R * sinf(angle - base_half));
  int b2x = SETUP_CX + (int)roundf(BODY_R * cosf(angle + base_half));
  int b2y = SETUP_CY + (int)roundf(BODY_R * sinf(angle + base_half));
  int t1x = SETUP_CX + (int)roundf(TIP_R * cosf(angle - tip_half));
  int t1y = SETUP_CY + (int)roundf(TIP_R * sinf(angle - tip_half));
  int t2x = SETUP_CX + (int)roundf(TIP_R * cosf(angle + tip_half));
  int t2y = SETUP_CY + (int)roundf(TIP_R * sinf(angle + tip_half));

  gfx_fill_triangle(b1x, b1y, b2x, b2y, t2x, t2y, GFX_WHITE);
  gfx_fill_triangle(b1x, b1y, t2x, t2y, t1x, t1y, GFX_WHITE);
}

static void draw_gear(float rotation) {
  gfx_fill_circle(SETUP_CX, SETUP_CY, (int)BODY_R + 1, GFX_WHITE);
  for (int i = 0; i < GEAR_TEETH; i++) {
    draw_tooth(rotation + i * TWO_PI / GEAR_TEETH);
  }
  gfx_fill_circle(SETUP_CX, SETUP_CY, GEAR_HOLE_R, GFX_BLACK); // centre hole
}

// A comet of dots circling the gear: bright head, shrinking tail
static void draw_chase_ring(int frame) {
  int head = (frame / 2) % RING_DOTS;
  for (int i = 0; i < RING_DOTS; i++) {
    float a = -HALF_PI + i * TWO_PI / RING_DOTS;
    int x = SETUP_CX + (int)roundf(RING_R * cosf(a));
    int y = SETUP_CY + (int)roundf(RING_R * sinf(a));
    int d = (head - i + RING_DOTS) % RING_DOTS; // distance behind the head

    if (d == 0) {
      gfx_fill_circle(x, y, 2, GFX_WHITE);
    } else if (d <= 2) {
      gfx_fill_circle(x, y, 1, GFX_WHITE);
    } else if (d <= 5) {
      gfx_pixel(x, y, GFX_WHITE);
    }
  }
}

void screen_setup_frame(int frame) {
  gfx_clear();
  float t = frame * 0.04; // seconds

  draw_gear(-t * GEAR_SPEED);
  draw_chase_ring(frame);

  gfx_text_style(1, GFX_WHITE);
  gfx_text((SCREEN_WIDTH - 9 * 6) / 2, 56, "S E T U P");
}

// ============================================================================
// Standby (standby_screen.ino)
// ============================================================================
// Minimal and calm: a breathing core, a dotted ripple that thins out as it
// expands (a 1-bit "fade"), and a small dot orbiting with a tail. Spaced-out
// "S T A N D B Y" sits quietly at the bottom.

#define STANDBY_CX 64
#define STANDBY_CY 27
static const float BREATH_SPEED = 1.6; // radians per second (~3.9 s per breath)
#define ORBIT_R 16

// Ring made of dots; fewer dots = looks fainter
static void draw_dotted_ring(int r, int count, float phase) {
  for (int k = 0; k < count; k++) {
    float a = phase + k * TWO_PI / count;
    int x = STANDBY_CX + (int)roundf(r * cosf(a));
    int y = STANDBY_CY + (int)roundf(r * sinf(a));
    gfx_pixel(x, y, GFX_WHITE);
  }
}

void screen_standby_frame(int frame) {
  gfx_clear();
  float t = frame * 0.04;                                 // seconds
  float cycle = fmodf(t * BREATH_SPEED, TWO_PI) / TWO_PI; // 0..1 per breath
  float breath =
      (sinf(t * BREATH_SPEED + HALF_PI) + 1.0) / 2.0; // 1 at start, 0 mid

  // Breathing core
  int core = 3 + (int)roundf(breath * 3); // 3..6 px
  gfx_fill_circle(STANDBY_CX, STANDBY_CY, core, GFX_WHITE);

  // Ripple leaves the core on each exhale, thinning out as it grows
  if (cycle < 0.95) {
    int rr = 7 + (int)(cycle * 17);   // 7..24 px
    int cnt = 28 - (int)(cycle * 24); // 28 dots -> 4 dots
    draw_dotted_ring(rr, cnt, t * 0.5);
  }

  // Orbiting dot with a fading tail
  float ang = t * 1.8;
  for (int i = 1; i <= 10; i++) {
    if (i <= 4 || (i % 2 == 0)) {
      float a = ang - i * 0.14;
      gfx_pixel(STANDBY_CX + (int)roundf(ORBIT_R * cosf(a)),
                STANDBY_CY + (int)roundf(ORBIT_R * sinf(a)), GFX_WHITE);
    }
  }
  gfx_fill_circle(STANDBY_CX + (int)roundf(ORBIT_R * cosf(ang)),
                  STANDBY_CY + (int)roundf(ORBIT_R * sinf(ang)), 2, GFX_WHITE);

  // Label
  gfx_text_style(1, GFX_WHITE);
  gfx_text((SCREEN_WIDTH - 13 * 6) / 2, 56, "S T A N D B Y");
}

// ============================================================================
// Volume (volume_animation.ino)
// ============================================================================

void screen_volume(int percent) {
  if (percent < 0) {
    percent = 0;
  } else if (percent > 100) {
    percent = 100;
  }

  gfx_clear();

  // 1. Header
  gfx_text_style(1, GFX_WHITE);
  gfx_text(46, 6, "VOLUME");

  // 2. Large centred percentage / MUTE
  char vol_text[8];
  if (percent == 0) {
    snprintf(vol_text, sizeof(vol_text), "MUTE");
  } else {
    snprintf(vol_text, sizeof(vol_text), "%d%%", percent);
  }
  gfx_text_style(2, GFX_WHITE);
  gfx_text((SCREEN_WIDTH - gfx_text_width(vol_text, 2)) / 2, 24, vol_text);

  // 3. Framed progress bar
  const int bar_x = 12, bar_y = 46, bar_w = 104, bar_h = 10;
  gfx_rect(bar_x, bar_y, bar_w, bar_h, GFX_WHITE);
  int fill_w = percent * (bar_w - 4) / 100; // map(0..100 -> 0..bar_w - 4)
  if (fill_w > 0) {
    gfx_fill_rect(bar_x + 2, bar_y + 2, fill_w, bar_h - 4, GFX_WHITE);
  }
}
