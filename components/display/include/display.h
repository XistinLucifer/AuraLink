// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "sdkconfig.h"

#include <stdbool.h>

/**
 * OLED display module. One task owns the panel and decides what it shows from
 * the events below and the playback events from playback_events.h: boot
 * animation, AirPlay volume overlay, Wi-Fi setup / no-Wi-Fi screens, HomeKit
 * setup code, device-connected animation, radio connecting, the existing
 * playback screens, standby and panel-off. See docs/features/oled-display.md
 * for the priority order.
 *
 * Every display_notify_*() function only records the event and wakes the
 * display task. It never touches the panel, never blocks and may be called
 * from any task (not from an ISR).
 *
 * When CONFIG_DISPLAY_ENABLED is not set everything here is an inline no-op
 * and no display code is compiled or linked.
 */

typedef struct {
  bool (*wifi_connected)(void);  // station is associated and has an IP
  bool (*wifi_configured)(void); // credentials are stored (false = first setup)
  bool (*radio_loading)(void);   // radio is connecting or (re)buffering
} display_status_ops_t;

typedef enum {
  DISPLAY_HOMEKIT_PAIRING_STARTED, // a controller began pairing
  DISPLAY_HOMEKIT_PAIRING_ENDED,   // aborted or the pairing window closed
  DISPLAY_HOMEKIT_PAIRED,          // pairing succeeded
} display_homekit_event_t;

#ifdef CONFIG_DISPLAY_ENABLED

/**
 * Register the functions the display polls for state that has no event.
 * Call before display_init(); `ops` must stay valid.
 */
void display_set_status_ops(const display_status_ops_t *ops);

/**
 * Initialize the OLED display, start the boot animation and register for
 * playback events.
 *
 * @param bus  Pre-initialised bus handle to share with the board:
 *             - I2C mode: pass an i2c_master_bus_handle_t
 *             - SPI mode: pass (void*)(intptr_t)spi_host_device_t
 *             Pass NULL to let the display component initialise its own bus
 *             (uses the GPIO pins from Kconfig).
 */
void display_init(void *bus);

/** The AirPlay sender set the session volume. 0 dB = max, <= -30 dB = mute. */
void display_notify_volume_db(float volume_db);

/**
 * HomeKit pairing progress. `setup_code` ("XXX-XX-XXX") is used with
 * PAIRING_STARTED and ignored otherwise.
 */
void display_notify_homekit(display_homekit_event_t event,
                            const char *setup_code);

/**
 * True while the OLED is resting: showing the standby animation, or switched
 * off after it. The TFT puts its clock up at that moment.
 */
bool display_is_standby(void);

#else

static inline void display_set_status_ops(const display_status_ops_t *ops) {
  (void)ops;
}
static inline void display_init(void *bus) {
  (void)bus;
}
static inline void display_notify_volume_db(float volume_db) {
  (void)volume_db;
}
static inline void display_notify_homekit(display_homekit_event_t event,
                                          const char *setup_code) {
  (void)event;
  (void)setup_code;
}
static inline bool display_is_standby(void) {
  return false;
}

#endif
