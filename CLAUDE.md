# CLAUDE.md

Guidance for Claude Code when working in this repository.

## Project scope

AuraLink is firmware for one hardware target: **ESP32-S3 N16R8** (16 MB flash, 8 MB octal PSRAM), with:

- PCM5102A-compatible PCM51xx I²S DAC
- SSD1306 OLED driven by u8g2
- RGB status LED
- Wi-Fi with first-boot captive-portal setup
- AirPlay 2 audio playback
- HTTPS MP3 internet radio
- Native Apple HomeKit controls for radio playback/station selection and LED power/brightness
- Soil moisture sensor for a plant, shown in HomeKit and the web UI

This is not a general multi-board firmware. Do not reintroduce support for removed boards, DACs, displays, transports, or optional audio backends without an explicit project requirement.

There is no OTA update path. Firmware is built with ESP-IDF and flashed over USB.

## Hardware profile

The active board profile and 16 MB partition table are under `components/boards/`; build defaults are in `config/sdkconfig.defaults*`.

Current wiring:

| Function | ESP32-S3 GPIO |
|---|---:|
| PCM5102A SCK/MCLK pad | Tied to GND on DAC module; do not connect to ESP32 |
| PCM5102A BCK | 11 |
| PCM5102A LCK | 13 |
| PCM5102A DIN | 12 |
| SSD1306 SDA | 1 |
| SSD1306 SCL | 2 |
| RGB status LED | 48 |
| Soil moisture sensor AO | 4 |
| Soil moisture sensor VCC (powered only while reading) | 5 |

The SSD1306 normally uses I²C address `0x3C`.

**DAC clock wiring:** The PCM5102A module's SCK / MCLK pad is shorted to GND by default. Keep it grounded and do not wire it to ESP32 GPIO 8 (or any driven GPIO). The firmware's `CONFIG_I2S_SCK_IO=8` setting may generate an unused MCLK output on GPIO 8; it is not connected to the DAC. The DAC operates using BCK as its clock reference. Do not change the physical wiring to match the optional MCLK output.

PSRAM is required. The AirPlay receive/decode pipeline uses external RAM for its buffering and working memory. Keep task stacks in internal RAM; follow the allocation conventions in `main/spiram_task.h`.

## Build, flash, and monitor

Use ESP-IDF 6.1 or newer. Initialize the ESP-IDF environment, then:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
idf.py -p /dev/ttyUSB0 flash
idf.py -p /dev/ttyUSB0 monitor
```

Replace the serial port with the device shown by the host OS. The repository's GitHub Actions workflow in `.github/workflows/` is the reference CI build.

The web UI is staged from `data/` and packaged into the SPIFFS `storage` partition during the CMake build. If changing web assets or SPIFFS staging, inspect `scripts/gen_spiffs_image.py` and the root `CMakeLists.txt`.

## Repository map

- `main/main.c`: application startup and subsystem orchestration
- `main/audio/`: AirPlay audio receive, decode, timeline, scheduling, resampling, and I²S output
- `main/rtsp/`: AirPlay RTSP protocol and session handling
- `main/hap/`: AirPlay/HomeKit-related protocol primitives used by the firmware
- `main/homekit/`: native HomeKit accessory and service implementation
- `main/network/`: Wi-Fi, captive portal DNS, mDNS, clocks, web server, and logging
- `main/radio.c`: internet radio and station handling
- `main/playback_control.c`, `main/playback_events.c`: source-aware playback coordination and state
- `main/settings.c`: persistent device and network settings
- `main/led.c`: RGB status LED
- `components/dac_pcm51xx/`: PCM51xx DAC driver
- `components/display/`: SSD1306 display integration
- `components/boards/`: ESP32-S3 board support and partition table
- `components/u8g2`: pinned u8g2 submodule
- `components/u8g2-hal-esp-idf/`: ESP-IDF u8g2 hardware adapter
- `third_party/esp-homekit-sdk`: pinned Espressif HomeKit SDK submodule
- `data/`: embedded web interface
- `config/`: ESP-IDF sdkconfig defaults
- `docs/`: MkDocs documentation site

Clone with submodules:

```bash
git clone --recurse-submodules <repository-url>
```

If a checkout already exists, initialize them with `git submodule update --init --recursive`.

## Product behavior and invariants

- **AirPlay volume:** preserve the per-session AirPlay volume path, including RTSP `SET_PARAMETER`, `airplay_set_volume(db)`, and DACP-related state/notifications. Do not remove or bypass sender-controlled AirPlay volume.
- **Internet radio volume:** radio output is fixed at unity gain (0 dB). Do not add a user-adjustable local audio-volume setting or persist a global local-volume value.
- **HomeKit:** expose the radio controls and the LED On/brightness controls. Do not add a TelevisionSpeaker service or HomeKit speaker volume/mute controls.
- **LED brightness is not audio volume.** Keep its HomeKit and web controls independent.
- **Audio routing:** keep source-specific playback state and transitions intact. Radio playback must not inherit a previous AirPlay session's gain.
- **Hardware scope:** the supported output is the PCM51xx I²S DAC. Do not restore Bluetooth, USB audio, Ethernet, S/PDIF, software EQ, alternate DACs, or TFT/LVGL support as incidental cleanup.

## Development conventions

- Follow the existing C style and `.clang-format`.
- Keep component dependencies declared in the relevant `idf_component.yml` manifests. Do not hand-add registry packages to `dependencies.lock`; regenerate the lock with ESP-IDF Component Manager after manifest changes.
- Keep the root CMake component registration and Kconfig defaults aligned with the single ESP32-S3 profile.
- Preserve licensing and attribution files when removing or replacing third-party code.
- Update relevant documentation when changing user-visible behavior, hardware assumptions, setup, or build steps.
- Avoid unrelated refactors in protocol, timing, buffering, or audio scheduling code.

## Validation

For firmware or build-system changes:

1. Build the ESP32-S3 target using the command above.
2. Run the host-side tests used by the CI workflow when touching protocol, playback, or state logic.
3. Check the GitHub Actions run for the pushed commit.
4. For hardware-facing changes, verify on the N16R8 device: AirPlay playback and sender volume, radio playback at fixed 0 dB, HomeKit radio controls, HomeKit LED power/brightness, OLED output, and Wi-Fi setup/reconnect.

Do not claim hardware validation from a successful compile alone.
