# Native Apple HomeKit integration

## Target

- Board: ESP32-S3 N16R8 (16 MB flash, 8 MB PSRAM)
- Framework: ESP-IDF 6.1 or newer, as required by the AuraLink root CMake configuration
- Transport: HomeKit Accessory Protocol over the existing Wi-Fi network
- Scope:
  - Radio playback start/stop
  - Dynamic internet-radio station selection
  - Playback volume
  - Status LED brightness
- Explicitly out of scope: a HomeKit LED on/off characteristic. AuraLink's existing status LED state machine remains authoritative.

## Repository integration points

The firmware already exposes the controls needed by a HomeKit adapter:

- `radio_station_count()`, `radio_get_station()`, `radio_play()`, `radio_stop()`, `radio_is_active()`, and `radio_current_station()` in `main/radio.h`
- `playback_control_set_volume_percent()`, `playback_control_get_volume_percent()`, and `playback_control_get_level_percent()` in `main/playback_control.h`
- `led_set_brightness()` and `led_get_brightness()` in `main/led.h`

The existing `main/hap/` code is used by AuraLink's AirPlay implementation. It must not be treated as a HomeKit accessory server or silently repurposed. Native HomeKit should live in a separate `main/homekit/` component/module.

## Service model

### Radio

Prototype a Television accessory with TelevisionSpeaker and InputSource services. Populate InputSource instances from the configured radio station list. Map the active/input characteristics to `radio_play(index)` and `radio_stop()`; map volume to the playback output volume API.

The exact Apple Home presentation of the Television input selector and playback controls must be validated on physical iOS devices. HAP service validity alone does not guarantee the desired Home app controls are exposed in the UI.

### Status LED

Expose a Lightbulb service with Brightness only. Do not add or emulate an On characteristic. Keep the existing LED status mode and error indication behavior in control of the LED.

Map HomeKit brightness 0..100 to AuraLink brightness 0..255. Confirm that the board's configured LED brightness represents the intended status LED before wiring this characteristic.

## Architecture

Keep HAP callbacks thin. They should validate characteristic values and enqueue work to a dedicated HomeKit control task. That task calls the existing radio, playback, and LED APIs. Firmware-originated state changes should update the HomeKit characteristic values and notify subscribed controllers without creating callback loops.

HomeKit startup must be independent of AirPlay startup. It should start after Wi-Fi has acquired an IP address, survive AirPlay service start/stop, and advertise its own `_hap._tcp` mDNS service. Pairing state must be persisted separately from the existing AirPlay HAP state.

## Dependency compatibility gate

Do not add a HomeKit dependency to `main/idf_component.yml` until it is demonstrated to build with AuraLink's required ESP-IDF version.

The upstream Espressif `esp-homekit-sdk` documents ESP32-S3 support but its current README instructs users to use the ESP-IDF `release/v5.x` branch. Its support for the project's ESP-IDF 6.1 baseline therefore needs a real build/porting check before adoption.

The alternative `achimpieters/esp32-homekit` Component Registry manifest advertises ESP-IDF 5.x/6.x in its description, but version 3.0.1 declares the constraint `idf: >=5.0,<6.0`. That manifest is incompatible with AuraLink's CMake minimum of ESP-IDF 6.1.

The first implementation task is therefore a compatibility spike:
1. Pin and inspect an upstream HomeKit implementation and its transitive dependencies.
2. Build a minimal ESP32-S3 Lightbulb/characteristic accessory against the exact ESP-IDF 6.1.x toolchain used by AuraLink.
3. Verify that the dependency does not conflict with AuraLink's existing mDNS, cJSON, libsodium, wolfSSL/mbedTLS, or component versions.
4. Measure internal DRAM and PSRAM use with AuraLink's AirPlay/audio services enabled.
5. Pair with Apple Home and verify stable pairing across reboot.

If no upstream option passes, maintain a small AuraLink-specific compatibility fork/port rather than weakening AuraLink's ESP-IDF minimum or adding an unbuildable dependency.

## Planned source layout after the compatibility gate

- `main/homekit/homekit_server.c`: server lifecycle, pairing, accessory identity
- `main/homekit/homekit_radio.c`: Television, TelevisionSpeaker, InputSource and volume mapping
- `main/homekit/homekit_led.c`: brightness-only Lightbulb service
- `main/homekit/homekit_state.c`: state synchronization and notifications
- `main/homekit/homekit.h`: public initialization interface

Register the sources and selected dependency in `main/CMakeLists.txt` and `main/idf_component.yml` only after the compatibility spike passes.

## Acceptance criteria

- ESP32-S3 N16R8 builds with the repository's supported ESP-IDF 6.1+ version.
- AuraLink pairs with Apple Home over the local network and pairing survives reboot.
- Radio station list reflects AuraLink's configured stations.
- Selecting a station starts it; turning playback inactive stops it.
- HomeKit volume controls the same output level as the existing firmware controls.
- HomeKit LED brightness controls brightness without adding an LED on/off switch or overriding status/error patterns.
- Changes made through AuraLink's web UI, physical controls, or playback state are reflected in HomeKit.
- HomeKit and AirPlay operate concurrently without sharing pairing state or colliding on mDNS service identity.
- Memory headroom is measured on the ESP32-S3 N16R8 with the normal AuraLink feature set.
