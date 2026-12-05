# ESP32-S3 N16R8 + PCM5102A

This is the sole board target in this repository: an ESP32-S3 module with 16 MB
flash and 8 MB PSRAM (N16R8), an external PCM5102A I2S DAC, and a 0.96-inch
SSD1306 OLED.

## Wiring

| Function | ESP32-S3 GPIO | Connect to |
| --- | ---: | --- |
| I2S master clock | 8 | PCM5102A SCK |
| I2S bit clock | 11 | PCM5102A BCK |
| I2S word select | 13 | PCM5102A LCK |
| I2S data out | 12 | PCM5102A DIN |
| OLED I2C SDA | 1 | SSD1306 SDA |
| OLED I2C SCL | 2 | SSD1306 SCL |
| Power | 5 V | PCM5102A VIN |
| Ground | GND | PCM5102A GND and OLED GND |

The OLED defaults to SSD1306 at I2C address `0x3C`. The PCM5102A generates its
own master clock, so its SCK connection is optional for that DAC. Check your
board's pin labels before wiring.

!!! warning "Bridge VIN/VOUT"

    Some ESP32-S3 boards ship with the VIN/VOUT solder pads open. Bridge them
    if needed so the DAC receives 5 V.

## Firmware

The GitHub Actions workflow builds the ESP32-S3 N16R8 image. Run **Build
AuraLink ESP32-S3 firmware** from the repository's Actions tab, or push a
change to trigger it. Download the `AuraLink-ESP32S3-N16R8` artifact; the
factory image is flashed at address `0x0`.

The default PlatformIO environment is also `esp32s3`:

```bash
pio run -e esp32s3 -t upload
pio run -e esp32s3 -t uploadfs
```

`uploadfs` writes the web UI and radio station controls to SPIFFS.

For ESP-IDF, use the same layered defaults as CI:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
idf.py -p /dev/ttyUSB0 flash
```

The N16 profile uses the 16 MB partition map with a single app partition. See the
[flashing guide](../getting-started/flashing.md) for initial setup.
