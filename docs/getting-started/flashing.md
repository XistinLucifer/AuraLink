# Flash the firmware

This repository builds one target: an ESP32-S3 N16R8 with a PCM5102A DAC and
SSD1306 OLED.

Run **Build AuraLink ESP32-S3 firmware** from the Actions tab and download the
`AuraLink-ESP32S3-N16R8` artifact. The factory image is flashed at address
`0x0`.

## PlatformIO

```bash
pio run -e esp32s3 -t upload
pio run -e esp32s3 -t uploadfs
```

The second command is required to write the web interface and radio controls to
SPIFFS.

## ESP-IDF

Use the same configuration layers as the GitHub Actions workflow:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
idf.py -p /dev/ttyUSB0 flash
```

Continue to [First boot](first-boot.md) after flashing.
