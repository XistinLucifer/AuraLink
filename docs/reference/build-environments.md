# Build environment

This repository supports one target: an ESP32-S3 N16R8 with a PCM5102A I²S DAC
and SSD1306 OLED.

| Environment | Chip | Flash | Configuration |
| --- | --- | ---: | --- |
| `esp32s3` | ESP32-S3 | 16 MB | AirPlay 2, internet radio, I²S DAC, OLED and HomeKit |

GitHub Actions builds the firmware with ESP-IDF 6.1 and runs the HomeKit host
tests before compiling the N16R8 image.

## ESP-IDF

Clone the repository with submodules:

```bash
git clone --recurse-submodules https://github.com/XistinLucifer/AuraLink.git
cd AuraLink
```

Build the N16R8 profile:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
```

The generated `sdkconfig` is a local build artifact. Delete it after changing
the defaults so ESP-IDF regenerates it from the current configuration layers.

## Firmware image

GitHub Actions also creates a merged factory image. Download the
`AuraLink-ESP32S3-N16R8` artifact from the latest successful build and flash
`AuraLink-ESP32S3-N16R8-factory.bin` at address `0x0`.
