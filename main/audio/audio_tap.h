// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

/**
 * A copy of the most recent PCM leaving the playback task, for the TFT
 * visualizer. It is taken before channel routing and volume, so it follows
 * the music and not the sender's volume or the local mute.
 *
 * One writer (the playback task) and one reader (the TFT task), no locks. The
 * writer only downmixes into a small ring; all analysis happens in the reader.
 * Compiles to nothing without the TFT.
 */

#include "sdkconfig.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef CONFIG_TFT_DISPLAY_ENABLED

/** Record @p frames of interleaved stereo PCM. Never blocks or allocates. */
void audio_tap_feed(const int16_t *stereo, size_t frames);

/**
 * Copy the latest @p count mono samples (at most 512). Returns false if no
 * audio has been fed recently, so the reader can treat it as silence.
 */
bool audio_tap_latest(int16_t *mono, size_t count);

#else

static inline void audio_tap_feed(const int16_t *stereo, size_t frames) {
  (void)stereo;
  (void)frames;
}

#endif
