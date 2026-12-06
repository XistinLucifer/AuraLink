// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The OLED status screens: boot, device connected, no Wi-Fi, HomeKit setup
// code, radio connecting, first-time setup, standby, volume and idle.
//
// Each one is the artwork and animation from the matching preview sketch,
// reduced to functions that draw ONE frame into the u8g2 buffer and say how
// long to show it. Nothing here sleeps, talks to the bus or owns a timer: the
// display task decides when each frame is drawn and sent, so a screen can be
// swapped out between any two frames.
//
// All of it is drawn for the 128x64 panel the sketches were designed on.

#pragma once

#include "display_gfx.h"

#include <stdbool.h>
#include <stdint.h>

// Frame periods the preview sketches used, in milliseconds.
#define SCREEN_FRAME_MS_DINO     28
#define SCREEN_FRAME_MS_STANDARD 40 // setup, standby, radio, HomeKit code

/**
 * Boot animation: ripples, logo and a flash. Frame `step` is drawn into the
 * buffer and *delay_ms is how long to hold it. Returns false, drawing nothing,
 * once `step` is past the last frame.
 */
bool screen_boot_step(int step, int *delay_ms);

/** "PAIRING" link animation ending in "CONNECTED", for a new connection. */
bool screen_paired_step(int step, int *delay_ms);

/** Static logo shown while the device is up and nothing is going on. */
void screen_idle(void);

/** Restart the dinosaur run. Call whenever the screen is entered. */
void screen_dino_reset(void);
/**
 * Advance the dinosaur scene one frame and draw it. `random_value` feeds the
 * cloud that re-enters from the right.
 */
void screen_dino_frame(uint32_t random_value);

/**
 * HomeKit setup-code screen. `code` is the code as the HomeKit server formats
 * it for the serial console ("XXX-XX-XXX"); `frame` counts from 0 when the
 * screen is entered.
 */
void screen_homekit_code_frame(int frame, const char *code);

void screen_radio_connecting_frame(int frame);
void screen_setup_frame(int frame);
void screen_standby_frame(int frame);

/** Volume overlay: 0..100, with 0 shown as MUTE. */
void screen_volume(int percent);
