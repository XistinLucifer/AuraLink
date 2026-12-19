// Host simulation of the display task's screen selection (components/display/
// display.c). The real file is compiled in, with a virtual clock in place of
// FreeRTOS: when the task goes to sleep, time jumps to the next scripted event
// or the end of the sleep, whichever is first. Each change of screen is
// printed as "<milliseconds> <SCREEN>" for tests/display/run.py to check.
#include "../../../components/display/display.c"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---- fakes ---------------------------------------------------------------
static int64_t g_now_us;
static bool g_wifi_up = true, g_wifi_configured = true, g_radio_loading;

int64_t esp_timer_get_time(void) { return g_now_us; }
uint32_t esp_random(void) { return 12345; }
TickType_t xTaskGetTickCount(void) { return 0; }
void vTaskDelay(TickType_t t) { (void)t; }
BaseType_t xTaskCreate(void (*f)(void *), const char *n, uint32_t s, void *a,
                       int p, TaskHandle_t *h) {
  (void)f; (void)n; (void)s; (void)a; (void)p; (void)h;
  return 1;
}
BaseType_t xTaskNotifyGive(TaskHandle_t t) { (void)t; return 1; }
uint32_t u8g2_esp32_i2c_error_count(void) { return 0; }
int playback_events_register(playback_event_callback_t cb, void *u) {
  (void)cb; (void)u; return 0;
}
static playback_source_t g_active = PLAYBACK_SOURCE_NONE;
playback_source_t playback_events_active_source(void) { return g_active; }
void playback_format_time_mmss(uint32_t s, char *o, size_t n) {
  snprintf(o, n, "%u:%02u", s / 60, s % 60);
}

// display_init() is not run here (it needs the bus); these only satisfy the
// linker. main() sets the frame buffer up the way display_init() does.
esp_err_t i2c_master_bus_reset(i2c_master_bus_handle_t b) { (void)b; return 0; }
esp_err_t i2c_master_probe(i2c_master_bus_handle_t b, uint16_t a, int t) { (void)b; (void)a; (void)t; return 0; }
void u8g2_esp32_hal_init(u8g2_esp32_hal_t h) { (void)h; }
void u8g2_esp32_hal_set_i2c_bus(i2c_master_bus_handle_t b) { (void)b; }
uint8_t u8g2_esp32_gpio_and_delay_cb(u8x8_t *u, uint8_t m, uint8_t a, void *p) { (void)u; (void)m; (void)a; (void)p; return 1; }
uint8_t u8g2_esp32_i2c_byte_cb(u8x8_t *u, uint8_t m, uint8_t a, void *p) { (void)u; (void)m; (void)a; (void)p; return 1; }
void u8g2_Setup_ssd1306_i2c_128x64_noname_f(u8g2_t *u, const u8g2_cb_t *r, u8x8_msg_cb b, u8x8_msg_cb g) {
  u8g2_SetupDisplay(u, u8x8_d_ssd1306_128x64_noname, u8x8_cad_ssd13xx_fast_i2c, b, g);
  u8g2_SetupBuffer(u, u8g2_m_16_8_f(&(uint8_t){0}), 8, u8g2_ll_hvline_vertical_top_lsb, r);
}

static bool wifi_up(void) { return g_wifi_up; }
static bool wifi_configured(void) { return g_wifi_configured; }
static bool radio_loading(void) { return g_radio_loading; }
static const display_status_ops_t OPS = {wifi_up, wifi_configured, radio_loading};

// ---- script ---------------------------------------------------------------
typedef struct { int64_t at_ms; void (*act)(void); } step_t;
static const step_t *g_script;
static size_t g_script_len;
static size_t g_next;
static int64_t g_end_ms;
static screen_t g_last = SCREEN_NONE;

static const char *NAMES[] = {"NONE", "BOOT", "HK_CODE", "CONNECT", "VOLUME", "SETUP",
                              "NO_WIFI", "RADIO", "PLAYBACK", "STANDBY", "IDLE", "OFF"};

static void log_screen(void) {
  // What the TFT clock follows: true exactly on standby and panel-off.
  if (s_task_state.screen != SCREEN_NONE &&
      display_is_standby() != (s_task_state.screen == SCREEN_STANDBY ||
                               s_task_state.screen == SCREEN_OFF)) {
    fprintf(stderr, "display_is_standby() wrong on screen %d\n",
            (int)s_task_state.screen);
    exit(3);
  }
  if (s_task_state.screen != g_last) {
    g_last = s_task_state.screen;
    printf("%lld %s%s%s\n", (long long)(g_now_us / 1000), NAMES[g_last],
           g_last == SCREEN_PLAYBACK ? (s_display.radio ? " [radio]" : " [airplay]") : "",
           s_task_state.power_save ? " (panel off)" : "");
  }
}

uint32_t ulTaskNotifyTake(BaseType_t clear, TickType_t ticks) {
  (void)clear;
  log_screen();
  int64_t wake = g_now_us + (int64_t)ticks * 1000;
  if (g_next < g_script_len && g_script[g_next].at_ms * 1000 <= wake) {
    const step_t *st = &g_script[g_next++];
    if (st->at_ms * 1000 > g_now_us) g_now_us = st->at_ms * 1000;
    st->act();
    return 1;
  }
  g_now_us = wake;
  if (g_now_us >= g_end_ms * 1000) { log_screen(); exit(0); }
  return 0;
}
void taskYIELD(void) { g_now_us += 1000; }

// ---- actions ---------------------------------------------------------------
static void ev(playback_source_t src, playback_event_t e) {
  on_playback_event(src, e, NULL, NULL);
}
static void airplay_connect(void) { g_active = PLAYBACK_SOURCE_AIRPLAY; ev(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_CONNECTED); }
static void airplay_play(void) { ev(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_PLAYING); }
static void airplay_pause(void) { ev(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_PAUSED); }
static void airplay_disc(void) { ev(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_DISCONNECTED); }
static void airplay_meta(void) {
  playback_event_data_t d;
  memset(&d, 0, sizeof(d));
  snprintf(d.metadata.title, sizeof(d.metadata.title), "Song");
  snprintf(d.metadata.artist, sizeof(d.metadata.artist), "Artist");
  on_playback_event(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_METADATA, &d, NULL);
}
static void airplay_progress(void) { // position only: no text, not track info
  playback_event_data_t d;
  memset(&d, 0, sizeof(d));
  d.metadata.position_secs = 5;
  d.metadata.duration_secs = 200;
  on_playback_event(PLAYBACK_SOURCE_AIRPLAY, PLAYBACK_EVENT_METADATA, &d, NULL);
}
static void radio_connect(void) { g_radio_loading = true; g_active = PLAYBACK_SOURCE_RADIO; ev(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_CONNECTED); }
static void radio_playing(void) { g_radio_loading = false; ev(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_PLAYING); }
static void radio_stop(void) { g_radio_loading = false; g_active = PLAYBACK_SOURCE_NONE; ev(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_DISCONNECTED); }
static void radio_title(void) {
  playback_event_data_t d;
  memset(&d, 0, sizeof(d));
  snprintf(d.metadata.title, sizeof(d.metadata.title), "Artist - Radio Song");
  on_playback_event(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_METADATA, &d, NULL);
}
// An AirPlay sender connects while the radio plays: the device was already
// connected, so the aggregate reports nothing and the display is not told.
static void airplay_joins_radio(void) { /* AirPlay is CONNECTED; radio still holds the display */ }
// The radio is then stopped: the AirPlay session keeps the device connected,
// so the only aggregate event is PAUSED, and the display passes to AirPlay.
static void radio_stopped_for_airplay(void) {
  g_radio_loading = false;
  g_active = PLAYBACK_SOURCE_AIRPLAY;
  ev(PLAYBACK_SOURCE_RADIO, PLAYBACK_EVENT_PAUSED);
}
static void vol_a(void) { display_notify_volume_db(-15.0f); }
static void vol_b(void) { display_notify_volume_db(-10.0f); }
static void vol_same(void) { display_notify_volume_db(-10.0f); }
static void vol_mute(void) { display_notify_volume_db(-144.0f); }
static void wifi_down(void) { g_wifi_up = false; }
static void wifi_back(void) { g_wifi_up = true; }
static void unconfigured_down(void) { g_wifi_up = false; g_wifi_configured = false; }
static void hk_start(void) { display_notify_homekit(DISPLAY_HOMEKIT_PAIRING_STARTED, "123-45-678"); }
static void hk_abort(void) { display_notify_homekit(DISPLAY_HOMEKIT_PAIRING_ENDED, NULL); }
static void hk_done(void) { display_notify_homekit(DISPLAY_HOMEKIT_PAIRED, NULL); }

#define S(...) (const step_t[]){__VA_ARGS__}
#define RUN(arr, end) do { g_script = arr; g_script_len = sizeof(arr) / sizeof(arr[0]); g_end_ms = end; } while (0)

int main(int argc, char **argv) {
  if (argc < 2) return 2;
  const char *sc = argv[1];
  display_set_status_ops(&OPS);
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&s_u8g2, U8G2_R0, u8g2_esp32_i2c_byte_cb,
                                         u8g2_esp32_gpio_and_delay_cb);
  gfx_init(&s_u8g2);

  static const step_t idle_s[] = {{0, hk_abort}}; // keeps the script non-empty
  static const step_t airplay_s[] = {
      {10000, airplay_connect}, {16000, airplay_play}, {17000, airplay_meta},
      {20000, vol_a}, {21000, vol_b}, {22500, vol_same}, {30000, vol_mute},
      {40000, airplay_pause}, {41000, airplay_play}, {400000, airplay_disc}};
  static const step_t wifi_s[] = {{10000, wifi_down}, {20000, wifi_back},
                                  {30000, wifi_down}, {31000, wifi_back}};
  static const step_t setup_s[] = {{10000, unconfigured_down}};
  static const step_t hk_s[] = {{10000, hk_start}, {15000, hk_abort},
                                {20000, hk_start}, {25000, hk_done}};
  static const step_t radio_s[] = {{10000, radio_connect}, {15000, radio_playing},
                                   {60000, radio_stop}};
  static const step_t paused_s[] = {{10000, airplay_connect}, {16000, airplay_play},
                                    {17000, airplay_meta}, {20000, airplay_pause}};
  // Connected, nothing playing: standby, then the panel sleeps; playing and
  // track info arriving later wake it and bring up the track screen.
  static const step_t connected_idle_s[] = {{10000, airplay_connect}, {300000, airplay_play},
                                            {305000, airplay_meta}};
  // Track info arrives well after PLAYING; progress-only updates don't count.
  static const step_t meta_late_s[] = {{10000, airplay_connect}, {16000, airplay_play},
                                       {50000, airplay_progress}, {100000, airplay_meta}};
  // Audio plays but the sender never describes it: standby stays up, never off.
  static const step_t no_meta_s[] = {{10000, airplay_connect}, {16000, airplay_play}};
  // Radio playing with a station title, then AirPlay takes over: the LIVE
  // layout and the station's title must go, standby until the track arrives.
  static const step_t radio_to_airplay_s[] = {
      {10000, radio_connect}, {15000, radio_playing}, {16000, radio_title},
      {30000, airplay_joins_radio}, {32000, radio_stopped_for_airplay},
      {35000, airplay_play}, {36000, airplay_meta}};
  static const step_t wake_s[] = {{300000, hk_start}, {301000, hk_abort}};

  static const step_t *none = NULL; (void)none;
  if (!strcmp(sc, "idle")) { RUN(idle_s, 300000); }
  else if (!strcmp(sc, "airplay")) { RUN(airplay_s, 60000); }
  else if (!strcmp(sc, "playing_long")) { RUN(airplay_s, 390000); }
  else if (!strcmp(sc, "wifi")) { RUN(wifi_s, 40000); }
  else if (!strcmp(sc, "setup")) { RUN(setup_s, 40000); }
  else if (!strcmp(sc, "homekit")) { RUN(hk_s, 40000); }
  else if (!strcmp(sc, "radio")) { RUN(radio_s, 70000); }
  else if (!strcmp(sc, "paused")) { RUN(paused_s, 400000); }
  else if (!strcmp(sc, "wake")) { RUN(wake_s, 320000); }
  else if (!strcmp(sc, "connected_idle")) { RUN(connected_idle_s, 320000); }
  else if (!strcmp(sc, "meta_late")) { RUN(meta_late_s, 150000); }
  else if (!strcmp(sc, "no_meta")) { RUN(no_meta_s, 600000); }
  else if (!strcmp(sc, "radio_to_airplay")) { RUN(radio_to_airplay_s, 60000); }
  else return 2;

  display_task(NULL);
  return 0;
}
