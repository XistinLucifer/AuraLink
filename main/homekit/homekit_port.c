// SPDX-FileCopyrightText: 2026 airplay-esp32 contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// Adaptations of esp-homekit-sdk, applied with the linker's --wrap so that the
// pinned SDK stays unmodified.

#include "esp_heap_caps.h"
#include "mdns.h"

#include <stddef.h>

int __wrap_hap_mdns_init(void);
int __wrap_hap_mdns_deinit(void);
void *__wrap_hap_platform_memory_malloc(size_t size);
void *__wrap_hap_platform_memory_calloc(size_t count, size_t size);

// The SDK renames the host to "MyHost", which would take AirPlay's and the web
// UI's name away. homekit_start() has already set up mDNS and the hostname.
int __wrap_hap_mdns_init(void) {
  return mdns_init() == ESP_OK ? 0 : -1;
}

// The responder is shared: never free it on HomeKit's behalf.
int __wrap_hap_mdns_deinit(void) {
  return 0;
}

// The accessory database is many small objects, which would otherwise all land
// in internal RAM (CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL).
void *__wrap_hap_platform_memory_malloc(size_t size) {
  return heap_caps_malloc_prefer(size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT,
                                 MALLOC_CAP_DEFAULT);
}

void *__wrap_hap_platform_memory_calloc(size_t count, size_t size) {
  return heap_caps_calloc_prefer(
      count, size, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT, MALLOC_CAP_DEFAULT);
}
