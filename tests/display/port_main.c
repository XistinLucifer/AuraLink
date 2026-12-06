// Renders the firmware's status screens on the host with the real u8g2 frame
// buffer, writing every frame (1024 bytes each, SSD1306 page order) to a file
// for tests/display/run.py to check.
#include "display_gfx.h"
#include "display_screens.h"
#include "u8g2.h"

#include <stdio.h>
#include <string.h>

static uint8_t byte_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg, void *p) {
  (void)u8x8; (void)msg; (void)arg; (void)p;
  return 1;
}
static uint8_t gpio_cb(u8x8_t *u8x8, uint8_t msg, uint8_t arg, void *p) {
  (void)u8x8; (void)msg; (void)arg; (void)p;
  return 1;
}

static u8g2_t g_u8g2;

// The firmware clears the frame buffer before every frame it draws, so a screen
// must not rely on pixels left by its previous frame. Do the same here.
#define CLEARED(call) (u8g2_ClearBuffer(&g_u8g2), call)
#define screen_boot_step(s, d) CLEARED(screen_boot_step(s, d))
#define screen_paired_step(s, d) CLEARED(screen_paired_step(s, d))
#define screen_idle() CLEARED(screen_idle())
#define screen_dino_frame(r) CLEARED(screen_dino_frame(r))
#define screen_homekit_code_frame(f, c) CLEARED(screen_homekit_code_frame(f, c))
#define screen_radio_connecting_frame(f) CLEARED(screen_radio_connecting_frame(f))
#define screen_setup_frame(f) CLEARED(screen_setup_frame(f))
#define screen_standby_frame(f) CLEARED(screen_standby_frame(f))
#define screen_volume(p) CLEARED(screen_volume(p))
static FILE *g_out;

static void emit(void) {
  fwrite(u8g2_GetBufferPtr(&g_u8g2), 1, 1024, g_out);
}

int main(int argc, char **argv) {
  if (argc < 3) {
    return 2;
  }
  const char *mode = argv[1];
  g_out = fopen(argv[2], "wb");
  if (!g_out) {
    return 2;
  }
  // What u8g2_Setup_ssd1306_i2c_128x64_noname_f() does, without linking the
  // setup code for every other display.
  uint8_t *tile_buf;
  u8g2_SetupDisplay(&g_u8g2, u8x8_d_ssd1306_128x64_noname,
                    u8x8_cad_ssd13xx_fast_i2c, byte_cb, gpio_cb);
  tile_buf = u8g2_m_16_8_f(&(uint8_t){0});
  u8g2_SetupBuffer(&g_u8g2, tile_buf, 8, u8g2_ll_hvline_vertical_top_lsb,
                   U8G2_R0);
  gfx_init(&g_u8g2);

  int delay_ms;
  if (!strcmp(mode, "boot")) {
    for (int s = 0; screen_boot_step(s, &delay_ms); s++) emit();
  } else if (!strcmp(mode, "paired")) {
    for (int s = 0; screen_paired_step(s, &delay_ms); s++) emit();
  } else if (!strcmp(mode, "dino")) {
    screen_dino_reset();
    for (int i = 0; i < 400; i++) { screen_dino_frame(17); emit(); }
  } else if (!strcmp(mode, "hk")) {
    for (int i = 0; i < 800; i++) { screen_homekit_code_frame(i, "123-45-678"); emit(); }
  } else if (!strcmp(mode, "hk2")) {
    for (int i = 0; i < 800; i++) { screen_homekit_code_frame(i, "987-65-432"); emit(); }
  } else if (!strcmp(mode, "radio")) {
    for (int i = 0; i < 400; i++) { screen_radio_connecting_frame(i); emit(); }
  } else if (!strcmp(mode, "setup")) {
    for (int i = 0; i < 400; i++) { screen_setup_frame(i); emit(); }
  } else if (!strcmp(mode, "standby")) {
    for (int i = 0; i < 400; i++) { screen_standby_frame(i); emit(); }
  } else if (!strcmp(mode, "volume")) {
    for (int v = 0; v <= 100; v++) { screen_volume(v); emit(); }
  } else if (!strcmp(mode, "delays")) {
    // Not frames: the hold time of each boot and paired step, one per line.
    for (int s = 0; screen_boot_step(s, &delay_ms); s++) fprintf(g_out, "boot %d %d\n", s, delay_ms);
    for (int s = 0; screen_paired_step(s, &delay_ms); s++) fprintf(g_out, "paired %d %d\n", s, delay_ms);
  } else {
    return 2;
  }
  fclose(g_out);
  return 0;
}
