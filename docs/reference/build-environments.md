# Build environment

This repository supports one target: an ESP32-S3 N16R8 with an external
PCM5102A DAC and SSD1306 OLED.

| Environment | Chip | Flash | Configuration |
| --- | --- | ---: | --- |
| `esp32s3` | ESP32-S3 | 16 MB | Default target; I2S DAC, OLED, AirPlay 2 and Internet Radio |

The GitHub Actions workflow builds this target with ESP-IDF 6.1. The default
PlatformIO environment uses the same board defaults:

```bash
pio run -e esp32s3 -t build
pio run -e esp32s3 -t upload
pio run -e esp32s3 -t uploadfs
```

`uploadfs` writes the web interface to SPIFFS.

## ESP-IDF

The board configuration is layered after the common defaults, followed by
`config/sdkconfig.defaults.airplay-s3` for the N16R8 partition map and OLED:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
```

The generated `sdkconfig` is a local build artifact. Delete it after changing
defaults so ESP-IDF regenerates it from the current layers.

## Optional ESP32-S3 overlays

The repository retains optional output and audio-processing configurations:

| Defaults file | Purpose |
| --- | --- |
| `config/sdkconfig.defaults.software-eq` | Enable software parametric EQ |
| `config/sdkconfig.defaults.spdif` | Select the S/PDIF output backend |
| `config/sdkconfig.defaults.usb` | Send audio to a USB host |
| `config/sdkconfig.defaults.uac` | Enable USB Audio Class speaker mode |

Append an overlay after the common, ESP32-S3 and `airplay-s3` defaults to enable
it. USB speaker mode requires a USB OTG connection on the board. Bluetooth
Classic is not available on the ESP32-S3 target.
