// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#include "tft_ui.h"

#include "tft_icons.h"

#include <stdio.h>
#include <string.h>

// ---------------------------------------------------------------------------
// Layout (landscape 320 x 240), modelled on the reference card: artwork top
// left, text beside it, a full-width progress bar, times underneath and one
// round button centred at the bottom.
// ---------------------------------------------------------------------------

#define CARD_X 10
#define CARD_Y 8
#define CARD_W 300
#define CARD_H 224
#define CARD_R 18

#define ART_X 26
#define ART_Y 26
#define ART_R 14

#define TEXT_X 140
#define TEXT_W (CARD_X + CARD_W - 16 - TEXT_X)

#define PILL_Y 26
#define PILL_H 20

#define TITLE_BASE 74
#define ARTIST_BASE 96
#define ALBUM_BASE 116

#define BAR_X 26
#define BAR_Y 146
#define BAR_W 268
#define BAR_H 6

#define TIME_BASE 170

#define BTN_CX 160
#define BTN_CY 200
#define BTN_R 22

// Touch target: deliberately larger than the drawn button, resistive panels
// are imprecise and nothing else on screen is touchable.
#define HIT_X0 (BTN_CX - 44)
#define HIT_X1 (BTN_CX + 44)
#define HIT_Y0 (BTN_CY - 32)
#define HIT_Y1 TFT_UI_HEIGHT

#define WHITE 0xffffffu
#define BG_TOP 0x16161au
#define BG_BOTTOM 0x0b0b0du
#define DEFAULT_ACCENT 0x5a6cffu
#define GREEN 0x34c759u
#define AMBER 0xffb340u
#define RED 0xff453au
#define GREY 0x8e8e93u

bool tft_ui_hit_mute(int x, int y) {
  return x >= HIT_X0 && x <= HIT_X1 && y >= HIT_Y0 && y <= HIT_Y1;
}

static void glass_panel(tft_canvas_t *c, int x, int y, int w, int h, int r,
                        uint8_t fill_top, uint8_t fill_bottom,
                        uint8_t rim_top, uint8_t rim_bottom) {
  tft_gfx_fill_rrect(c, x, y, w, h, r, WHITE, fill_top, fill_bottom);
  tft_gfx_stroke_rrect(c, x, y, w, h, r, WHITE, rim_top, rim_bottom);
}

static void soft_shadow(tft_canvas_t *c, int x, int y, int w, int h, int r,
                        int spread, uint8_t alpha) {
  for (int i = spread; i >= 1; i--) {
    tft_gfx_fill_rrect(c, x - i, y - i + 2, w + 2 * i, h + 2 * i, r + i, 0,
                       alpha, alpha);
  }
}

void tft_ui_render_static(tft_canvas_t *c, const tft_ui_state_t *s) {
  const uint32_t accent = s->accent ? s->accent : DEFAULT_ACCENT;

  // Background: near-black with a soft glow of the artwork's colour behind
  // the cover, and a fainter one opposite, which is what reads as "glass"
  // once the translucent card goes over it.
  tft_gfx_vgradient(c, BG_TOP, BG_BOTTOM);
  tft_gfx_glow(c, ART_X + TFT_UI_ART_SIZE / 2, ART_Y + TFT_UI_ART_SIZE / 2,
               230, accent, s->art ? 120 : 70);
  tft_gfx_glow(c, TFT_UI_WIDTH - 30, TFT_UI_HEIGHT - 10, 200, accent,
               s->art ? 50 : 30);

  // The card.
  soft_shadow(c, CARD_X, CARD_Y, CARD_W, CARD_H, CARD_R, 5, 14);
  tft_gfx_fill_rrect(c, CARD_X, CARD_Y, CARD_W, CARD_H, CARD_R, 0x101014u,
                     120, 150); // frost: darken what is behind
  glass_panel(c, CARD_X, CARD_Y, CARD_W, CARD_H, CARD_R, 22, 8, 110, 40);
  // Specular sheen along the top edge.
  tft_gfx_fill_rrect(c, CARD_X + 1, CARD_Y + 1, CARD_W - 2, 40, CARD_R - 1,
                     WHITE, 14, 0);

  // Artwork, or a glass tile with a note on it.
  soft_shadow(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, ART_R, 4, 22);
  if (s->art) {
    tft_gfx_blit565_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE,
                          ART_R, s->art);
    tft_gfx_stroke_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE,
                         ART_R, WHITE, 70, 20);
  } else {
    tft_gfx_fill_rrect(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE,
                       ART_R, accent, 70, 30);
    glass_panel(c, ART_X, ART_Y, TFT_UI_ART_SIZE, TFT_UI_ART_SIZE, ART_R, 26,
                10, 120, 40);
    tft_gfx_mask(c, ART_X + (TFT_UI_ART_SIZE - tft_icon_note.w) / 2,
                 ART_Y + (TFT_UI_ART_SIZE - tft_icon_note.h) / 2,
                 &tft_icon_note, WHITE, 170);
  }

  // Text. Every line is optional; an absent line leaves a gap rather than
  // moving the others, so the card does not jump around as metadata arrives.
  if (s->source == TFT_UI_SOURCE_NONE) {
    const char *name = s->device_name[0] ? s->device_name : "AuraLink";
    tft_gfx_text(c, &tft_font_title, TEXT_X, TITLE_BASE, name, WHITE, 240,
                 TEXT_W);
    tft_gfx_text(c, &tft_font_body, TEXT_X, ARTIST_BASE, "Ready for AirPlay",
                 WHITE, 190, TEXT_W);
    tft_gfx_text(c, &tft_font_small, TEXT_X, ALBUM_BASE,
                 "Play from iPhone or Mac", WHITE, 130, TEXT_W);
    return;
  }

  const char *title = s->title;
  if (title[0] == '\0') {
    title = s->source == TFT_UI_SOURCE_RADIO ? "Internet Radio" : "Not Playing";
  }

  // A title too wide for one line wraps once at a word boundary (the second
  // line ellipsised), and the artist and album lines move down to make room.
  char first[TFT_UI_TEXT_MAX];
  const char *rest = NULL;
  if (tft_gfx_text_width(&tft_font_title, title) > TEXT_W) {
    size_t len = 0;
    while (len < sizeof(first) - 1 && title[len] != '\0') {
      len++;
    }
    size_t best = 0;
    for (size_t i = 1; i <= len; i++) {
      if (i < len && title[i] != ' ') {
        continue;
      }
      memcpy(first, title, i);
      first[i] = '\0';
      if (tft_gfx_text_width(&tft_font_title, first) > TEXT_W) {
        break;
      }
      best = i;
    }
    if (best > 0 && best < len) {
      memcpy(first, title, best);
      first[best] = '\0';
      rest = title + best;
      while (*rest == ' ') {
        rest++;
      }
    }
  }

  if (rest && *rest) {
    tft_gfx_text(c, &tft_font_title, TEXT_X, TITLE_BASE - 8, first, WHITE, 245,
                 TEXT_W);
    tft_gfx_text(c, &tft_font_title, TEXT_X, TITLE_BASE + 13, rest, WHITE, 245,
                 TEXT_W);
    tft_gfx_text(c, &tft_font_body, TEXT_X, ARTIST_BASE + 10, s->artist, WHITE,
                 200, TEXT_W);
    tft_gfx_text(c, &tft_font_small, TEXT_X, ALBUM_BASE + 7, s->album, WHITE,
                 140, TEXT_W);
  } else {
    tft_gfx_text(c, &tft_font_title, TEXT_X, TITLE_BASE, title, WHITE, 245,
                 TEXT_W);
    tft_gfx_text(c, &tft_font_body, TEXT_X, ARTIST_BASE, s->artist, WHITE, 200,
                 TEXT_W);
    tft_gfx_text(c, &tft_font_small, TEXT_X, ALBUM_BASE, s->album, WHITE, 140,
                 TEXT_W);
  }
}

static void draw_pill(tft_canvas_t *c, const tft_ui_state_t *s) {
  const char *src;
  switch (s->source) {
  case TFT_UI_SOURCE_AIRPLAY:
    src = "AirPlay";
    break;
  case TFT_UI_SOURCE_RADIO:
    src = "Radio";
    break;
  case TFT_UI_SOURCE_OTHER:
    src = "Playing";
    break;
  default:
    src = "AirPlay";
    break;
  }

  const char *state;
  uint32_t dot;
  if (s->muted) {
    state = "Muted";
    dot = RED;
  } else {
    switch (s->play) {
    case TFT_UI_PLAYING:
      state = "Playing";
      dot = GREEN;
      break;
    case TFT_UI_PAUSED:
      state = "Paused";
      dot = AMBER;
      break;
    case TFT_UI_CONNECTED:
      state = "Connected";
      dot = GREEN;
      break;
    default:
      state = "Ready";
      dot = GREY;
      break;
    }
  }

  char label[40];
  snprintf(label, sizeof(label), "%s \xc2\xb7 %s", src, state);
  const int text_w = tft_gfx_text_width(&tft_font_small, label);
  const int w = 10 + 6 + 6 + text_w + 10;
  glass_panel(c, TEXT_X, PILL_Y, w, PILL_H, PILL_H / 2, 26, 14, 90, 35);
  tft_gfx_fill_rrect(c, TEXT_X + 10, PILL_Y + 7, 6, 6, 3, dot, 255, 255);
  tft_gfx_text(c, &tft_font_small, TEXT_X + 22, PILL_Y + 14, label, WHITE,
               215, 0);
}

static void draw_progress(tft_canvas_t *c, const tft_ui_state_t *s) {
  tft_gfx_fill_rrect(c, BAR_X, BAR_Y, BAR_W, BAR_H, BAR_H / 2, WHITE, 40, 40);

  char left[12] = "", right[12] = "";
  if (s->duration_secs > 0) {
    uint32_t pos = s->position_secs;
    if (pos > s->duration_secs) {
      pos = s->duration_secs;
    }
    // Sub-pixel fill: draw the full pixels, then the partial one faintly.
    const uint32_t fill_x256 =
        (uint32_t)((uint64_t)pos * BAR_W * 256 / s->duration_secs);
    const int fill = (int)(fill_x256 >> 8);
    if (fill > 0) {
      tft_gfx_fill_rrect(c, BAR_X, BAR_Y, fill < BAR_H ? BAR_H : fill, BAR_H,
                         BAR_H / 2, WHITE, 235, 235);
    }
    snprintf(left, sizeof(left), "%u:%02u", (unsigned)(pos / 60),
             (unsigned)(pos % 60));
    snprintf(right, sizeof(right), "%u:%02u",
             (unsigned)(s->duration_secs / 60),
             (unsigned)(s->duration_secs % 60));
  } else if (s->source == TFT_UI_SOURCE_RADIO) {
    snprintf(right, sizeof(right), "LIVE");
  } else {
    snprintf(left, sizeof(left), "--:--");
    snprintf(right, sizeof(right), "--:--");
  }

  tft_gfx_text(c, &tft_font_small, BAR_X, TIME_BASE, left, WHITE, 160, 0);
  const int rw = tft_gfx_text_width(&tft_font_small, right);
  tft_gfx_text(c, &tft_font_small, BAR_X + BAR_W - rw, TIME_BASE, right, WHITE,
               160, 0);
}

static void draw_mute_button(tft_canvas_t *c, const tft_ui_state_t *s) {
  const int x = BTN_CX - BTN_R, y = BTN_CY - BTN_R, d = 2 * BTN_R;
  const uint8_t dim = s->mute_available ? 255 : 110;

  soft_shadow(c, x, y, d, d, BTN_R, 4, s->mute_available ? 26 : 12);
  if (s->muted) {
    // Unmistakably on: a red-tinted glass lens and a crossed-out speaker.
    tft_gfx_fill_rrect(c, x, y, d, d, BTN_R, RED, 120, 80);
    glass_panel(c, x, y, d, d, BTN_R, 40, 8, 200, 90);
    const tft_mask_t *icon = &tft_icon_speaker_muted;
    tft_gfx_mask(c, BTN_CX - icon->w / 2, BTN_CY - icon->h / 2, icon, WHITE,
                 255);
  } else {
    tft_gfx_fill_rrect(c, x, y, d, d, BTN_R, 0x2a2a30u, dim / 2, dim / 2);
    glass_panel(c, x, y, d, d, BTN_R, (uint8_t)(46 * dim / 255),
                (uint8_t)(10 * dim / 255), (uint8_t)(170 * dim / 255),
                (uint8_t)(60 * dim / 255));
    const tft_mask_t *icon = &tft_icon_speaker;
    tft_gfx_mask(c, BTN_CX - icon->w / 2 - 1, BTN_CY - icon->h / 2, icon,
                 WHITE, (uint8_t)(235 * dim / 255));
  }
}

void tft_ui_render_dynamic(tft_canvas_t *c, const tft_ui_state_t *s) {
  draw_pill(c, s);
  if (s->source != TFT_UI_SOURCE_NONE) {
    draw_progress(c, s);
  }
  draw_mute_button(c, s);
}
