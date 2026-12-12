// SPDX-FileCopyrightText: 2026 AuraLink contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Always-built placeholder so the component is a real (non-INTERFACE) library
// even with CONFIG_TFT_DISPLAY_ENABLED off; the TFT sources are added in
// CMakeLists.txt only when it is on.
typedef int tft_display_stub_t;
