// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * Connect the HomeKit component to the radio, volume and LED APIs and start
 * it. Does nothing when CONFIG_AURALINK_HOMEKIT is off.
 */
void homekit_glue_start(void);
