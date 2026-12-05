# AuraLink — ESP32-S3 AirPlay 2 speaker

AirPlay 2 audio receiver and internet radio player for an ESP32-S3 N16R8
development board, PCM5102 I2S DAC, and 0.96-inch SSD1306 OLED. The OLED shows
the AirPlay track title and artist, or the radio song title with the station
name as a fallback. Firmware is built by GitHub Actions; no local ESP-IDF setup
is needed.
When the AirPlay sender provides cover art, the web UI displays it beside the
now-playing details.

The web UI includes 25 preloaded internet radio stations, plus controls to add,
edit and remove stations.

The receiver firmware is based on the open-source
[rbouteiller/airplay-esp32](https://github.com/rbouteiller/airplay-esp32)
project, pinned from commit
[`35be6fcb58f7224a50b9f8500482fa8a2a989307`](https://github.com/rbouteiller/airplay-esp32/commit/35be6fcb58f7224a50b9f8500482fa8a2a989307).
Its AirPlay 2, audio, display, and networking code is retained under the
upstream GPL-3.0-or-later license and notices.

## Wiring

| ESP32-S3 N16R8 | PCM5102 | OLED (I2C) |
| --- | --- | --- |
| GPIO 8 | SCK / MCLK | |
| GPIO 11 | BCK / BCLK | |
| GPIO 13 | LCK / LRCK | |
| GPIO 12 | DIN | |
| GPIO 1 | | SDA |
| GPIO 2 | | SCL |
| 3.3 V | VCC | VCC |
| GND | GND | GND |

The OLED defaults to SSD1306 at I2C address `0x3C`, with SDA on GPIO 1 and SCL
on GPIO 2. Its I2S and I2C pin
assignments are set in `config/sdkconfig.defaults.esp32s3` and
`config/sdkconfig.defaults.airplay-s3`. Check your board's pin labels before
wiring; do not connect the DAC's analog outputs to the ESP32.

## Build firmware with GitHub Actions

1. Push this repository to GitHub.
2. Open **Actions** and run **Build AuraLink ESP32-S3 firmware** (pushes also
   trigger it automatically).
3. Download the `AuraLink-ESP32S3-N16R8` artifact from the completed workflow.
   `AuraLink-ESP32S3-N16R8-factory.bin` is the merged image for flashing at
   address `0x0`.

The workflow checks out the OLED graphics submodule and builds with ESP-IDF
6.1 for the ESP32-S3 target. The N16 profile uses the 16 MB partition map with a
single app partition; update by flashing a new build over USB. No firmware build is required on the local machine.

## Initial setup

On first boot, connect to the device's setup Wi-Fi network and open
`http://192.168.4.1/`. Enter the 2.4 GHz Wi-Fi credentials and save; the
receiver restarts and appears as an AirPlay 2 speaker on the same network.
The existing web UI layout and visual styling are retained for setup and
device configuration. The overview also shows the live track title and artist.

## License and dependencies

This project follows the upstream
[GPL-3.0-or-later license](LICENSE). See [LICENSE-EXCEPTION](LICENSE-EXCEPTION)
for the additional permission covering Espressif binary components and
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for dependency licenses.
AirPlay is an Apple trademark; this independent project is not affiliated with
or endorsed by Apple.
