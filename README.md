# AuraLink: ESP32-S3 AirPlay 2 Speaker

AuraLink turns an **ESP32-S3 N16R8**, a **PCM5102A I²S DAC**, an **SSD1306 OLED**, and an RGB status LED into a compact AirPlay 2 speaker with built-in internet radio.

The firmware is focused on one hardware target and is built by GitHub Actions. No local ESP-IDF installation is required.

## Features

- **AirPlay 2 audio receiver** with ALAC and AAC playback, encrypted sessions, and network discovery.
- **Internet radio** with preloaded stations, HTTPS MP3 streams, station management, and Icecast/Shoutcast now-playing metadata.
- **Shared audio output and volume control** through the PCM5102A I²S DAC.
- **SSD1306 OLED playback display** for track title, artist, album, progress, and internet-radio station/track information.
- **RGB status LED** with status indication, configurable brightness, and supported audio-reactive behavior.
- **Wi-Fi setup and configuration** through the built-in web interface.
- **Web-based device management**, including volume, radio stations, LED brightness, playback status, and live logs.
- **PTP-based AirPlay timing** for synchronized playback.

The N16R8 build is intentionally streamlined. It does not include physical playback buttons or a rotary encoder, Sendspin, USB Audio Class playback, Bluetooth Classic A2DP, W5500 Ethernet, optional amplifier DSP integrations, software EQ, S/PDIF output, or optional TFT/LVGL display support.

AirPlay 2 play/pause and track-skip commands are not exposed as local device controls. AirPlay 2 audio reception and playback remain supported.

## Hardware

| Component | Target hardware |
|---|---|
| MCU | ESP32-S3 N16R8 |
| Flash | 16 MB |
| PSRAM | 8 MB Octal PSRAM |
| Audio DAC | PCM5102A, I²S |
| Display | 0.96-inch SSD1306 OLED, I²C |
| Status LED | RGB LED, GPIO 48 in the standard profile |
| Network | 2.4 GHz Wi-Fi |

### Wiring

| ESP32-S3 N16R8 | PCM5102A | SSD1306 OLED |
|---|---|---|
| GPIO 8 | SCK / MCLK | |
| GPIO 11 | BCK / BCLK | |
| GPIO 13 | LCK / LRCK | |
| GPIO 12 | DIN | |
| GPIO 1 | | SDA |
| GPIO 2 | | SCL |
| 3.3 V | VCC | VCC |
| GND | GND | GND |

The OLED defaults to I²C address `0x3C`. The standard profile's I²S and I²C assignments are defined in `config/sdkconfig.defaults.esp32s3` and `config/sdkconfig.defaults.airplay-s3`.

Check the labels on your specific board before wiring. Do not connect the DAC's analog outputs to the ESP32.

## First boot

1. Power the ESP32-S3 N16R8.
2. On first boot, connect to the device's **AuraLink Setup** Wi-Fi network.
3. Open `http://192.168.4.1/` in a browser.
4. Enter your 2.4 GHz Wi-Fi credentials and save them.
5. The device restarts and appears as an AirPlay 2 speaker on the configured network.

The web interface also provides internet-radio station selection and management, audio volume, LED brightness, device status, and live logs.

## Build firmware with GitHub Actions

1. Push the repository to GitHub.
2. Open **Actions** and run **Build AuraLink ESP32-S3 firmware**. Pushes to the repository also trigger the workflow.
3. Download the `AuraLink-ESP32S3-N16R8` artifact from the completed workflow.
4. Flash `AuraLink-ESP32S3-N16R8-factory.bin` at address `0x0` using the ESP32 flashing procedure.

The workflow builds with **ESP-IDF 6.1** for the ESP32-S3 target, creates the merged factory image, and uploads it as an artifact. Firmware flashing is manual; the workflow does not flash the board.

The N16 profile uses a 16 MB partition map with a single application partition. Preserve the existing flash, Octal PSRAM, and partition configuration when changing the firmware.

## Audio behavior

AirPlay and internet radio share the normal audio output, volume, and DAC path. When AirPlay takes over, internet-radio playback is stopped according to the existing playback-priority behavior; the radio stream does not automatically resume when AirPlay ends.

Radio stations are managed through the web interface. Station entries are persisted in NVS. HTTPS MP3 streams are decoded and buffered using PSRAM, and stream-title metadata is displayed when the station provides it.

## Project scope

AuraLink is maintained for the ESP32-S3 N16R8 with the PCM5102A DAC and SSD1306 OLED. Optional hardware backends and experimental features are intentionally excluded from this streamlined firmware target.

The upstream receiver implementation is based on [rbouteiller/airplay-esp32](https://github.com/rbouteiller/airplay-esp32), pinned from commit [`35be6fcb58f7224a50b9f8500482fa8a2a989307`](https://github.com/rbouteiller/airplay-esp32/commit/35be6fcb58f7224a50b9f8500482fa8a2a989307). Its AirPlay 2, audio, display, and networking code is retained under the upstream GPL-3.0-or-later license and notices.

## License and acknowledgements

This project follows the upstream [GPL-3.0-or-later license](LICENSE). See [LICENSE-EXCEPTION](LICENSE-EXCEPTION) for the additional permission covering Espressif binary components and [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for dependency licenses.

AirPlay is an Apple trademark. AuraLink is an independent project and is not affiliated with or endorsed by Apple Inc.
