# AuraLink

AuraLink turns an **ESP32-S3 N16R8** into a network audio receiver with **AirPlay 2**, internet radio, and native **Apple HomeKit** controls. The standard N16R8 hardware profile uses a PCM5102A I²S DAC, an SSD1306 OLED, and an RGB status LED.

The firmware is built with **ESP-IDF 6.1** by GitHub Actions. You can download a ready-to-flash factory image without installing ESP-IDF locally.

## Features

- **AirPlay 2 audio receiver** with ALAC and AAC playback, encrypted sessions, network discovery, and PTP-based audio timing.
- **Internet radio** with configurable stations, HTTPS MP3 streams, and Icecast/Shoutcast stream-title metadata.
- **Native Apple HomeKit integration** over Wi-Fi:
  - Radio playback start/stop and station selection.
  - A Lightbulb accessory for status LED master On/Off and brightness.
  - Station names are synchronized from AuraLink's configured radio list.
- **Web-based setup and management** for Wi-Fi, radio stations, LED brightness, playback status, and live logs.
- **SSD1306 OLED playback display** for track, artist, album, progress, and radio information.
- **RGB status LED** with configurable brightness and status/audio-reactive behavior.
- **Shared audio output** through the PCM5102A I²S DAC.

This repository is dedicated to ESP32-S3 N16R8 firmware. It builds the supported Wi-Fi, AirPlay 2, internet-radio, PCM5102A I²S, SSD1306 OLED, RGB LED, and native HomeKit feature set.

## Hardware

| Component | Standard N16R8 profile |
|---|---|
| MCU | ESP32-S3 N16R8 |
| Flash | 16 MB |
| PSRAM | 8 MB Octal PSRAM |
| Audio DAC | PCM5102A, I²S |
| Display | 0.96-inch SSD1306 OLED, I²C |
| RGB status LED | GPIO 48 |
| Network | Wi-Fi |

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

The OLED's default I²C address is `0x3C`. The standard pin assignments and product profile are defined in `config/sdkconfig.defaults.esp32s3` and `config/sdkconfig.defaults.airplay-s3`.

Check the labels on your particular board before wiring. Do not connect the DAC's analog outputs to the ESP32.

## Plant soil sensor

| Sensor pin | ESP32-S3 |
|---|---|
| VCC | GPIO 5 (powered only while reading; do not use 3.3 V) |
| GND | GND |
| AO / AOUT | GPIO 4 |
| DO | not connected |

In the web UI's **Plant soil** card, set the dry point with the clean, dry probe
in open air, then the wet point with the probe in water up to its line (keep the
electronics dry). Apple Home shows the moisture as a humidity sensor and raises
an occupancy sensor when the plant needs water. Enable that sensor's
notifications in the Home app.

## First boot and Wi-Fi setup

1. Power on the ESP32-S3.
2. If Wi-Fi has not been configured, connect to the device's **AuraLink Setup** Wi-Fi network.
3. Open [http://192.168.4.1/](http://192.168.4.1/) in a browser.
4. Enter your Wi-Fi credentials and save.
5. The device restarts and joins your Wi-Fi network.

Use a 2.4 GHz Wi-Fi network for the standard N16R8 profile. Once connected, the web interface is available at the device's network address.

## Apple HomeKit

HomeKit runs natively on the ESP32-S3 using the HomeKit Accessory Protocol over the local Wi-Fi network. It is independent of AuraLink's AirPlay receiver and uses separate pairing storage.

### Pair AuraLink with Apple Home

1. Make sure AuraLink and your iPhone or iPad are connected to the same local network.
2. Open the serial console while AuraLink boots for the first time.
3. Find the line labelled **HomeKit setup code** in the serial output.
4. In the Apple Home app, choose **Add Accessory** and enter that setup code.
5. Complete pairing in the Home app.

The setup code and setup identifier are generated per device and stored in non-volatile storage. The setup code is printed to the serial console when the accessory has no paired controllers. It is not displayed in the web log viewer.

### Controls in Apple Home

**Radio**

- AuraLink appears as a Television accessory.
- The available radio stations are exposed as selectable inputs.
- Selecting a station starts that station; the playback control can stop or toggle radio playback.
- The HomeKit station list follows the stations configured in AuraLink, up to 32 entries.

**Status LED**

- AuraLink also exposes a Lightbulb accessory named **Status LED**.
- The **On** switch enables or disables all status, error, and RGB LED outputs together.
- The **Brightness** slider adjusts LED brightness.

The HomeKit radio accessory intentionally does **not** expose a TelevisionSpeaker service, volume slider, or mute control. Audio volume is controlled by the active AirPlay sender on iPhone, iPad, or Mac.

Internet radio always uses a fixed **0 dB** output level. This is not a HomeKit volume control.

## Web interface

Open AuraLink's IP address in a browser after it joins your Wi-Fi network. The web interface provides device configuration and status, including:

- Wi-Fi setup and connection information.
- Internet-radio station configuration and playback.
- LED brightness.
- Playback status and live logs.

Radio station entries are stored in NVS. When the station list changes, HomeKit refreshes its available inputs.

## Build firmware

### Download a prebuilt firmware image

1. Open the repository's [Actions](https://github.com/XistinLucifer/AuraLink/actions) page.
2. Open the latest successful **Build AuraLink ESP32-S3 firmware** run.
3. Download the **AuraLink-ESP32S3-N16R8** artifact.
4. Extract the archive and flash `AuraLink-ESP32S3-N16R8-factory.bin` to the ESP32-S3 at address `0x0`.

The factory image is a merged image containing the application and the required flash data. Flashing is a separate step; GitHub Actions does not program your physical board.

### Build locally

Requirements:

- ESP-IDF **v6.1 or newer**.
- ESP32-S3 toolchain and Python environment installed by ESP-IDF.
- Git, with submodules initialized.

Clone the repository and its submodules:

```bash
git clone --recurse-submodules https://github.com/XistinLucifer/AuraLink.git
cd AuraLink
```

Build the standard N16R8 profile:

```bash
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
```

To create a merged factory image after the build:

```bash
cd build
esptool.py --chip esp32s3 merge_bin --format raw -o AuraLink-ESP32S3-N16R8-factory.bin $(cat flash_args)
```

The GitHub Actions workflow runs the HomeKit host tests before building the firmware with ESP-IDF v6.1. It also uploads the generated factory image, `sdkconfig`, partition table, and dependency lockfile as workflow artifacts.

## Audio behavior

AirPlay and internet radio share the device's audio output path. When AirPlay takes over, active internet-radio playback is stopped. The radio does not automatically resume when the AirPlay session ends.

Internet radio plays at a fixed 0 dB output level. AirPlay volume is session-specific: iPhone, iPad, and Mac volume controls are honored through the AirPlay 2 RTSP volume path and are not saved as a device-wide setting. HomeKit does not provide a volume or mute slider.

## Project structure and dependencies

- `main/`: application, AirPlay receiver, radio, playback control, web server, LEDs, and HomeKit integration.
- `main/homekit/`: native HomeKit accessory server and state synchronization.
- `config/`: ESP-IDF defaults and board/product profiles.
- `components/`: board support, DAC, display, and shared components.
- `data/`: web interface assets.
- `tests/homekit/`: host-side HomeKit tests.

The native HomeKit implementation uses the Espressif [esp-homekit-sdk](https://github.com/espressif/esp-homekit-sdk) as a submodule. Its pairing data is kept separate from the AirPlay HAP implementation under `main/hap/`.

The upstream AirPlay receiver implementation is based on [rbouteiller/airplay-esp32](https://github.com/rbouteiller/airplay-esp32), pinned from commit [`35be6fcb58f7224a50b9f8500482fa8a2a989307`](https://github.com/rbouteiller/airplay-esp32/commit/35be6fcb58f7224a50b9f8500482fa8a2a989307). See [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for third-party components and their licenses.

## License and acknowledgements

This project is licensed under [GPL-3.0-or-later](LICENSE), with the additional permission described in [LICENSE-EXCEPTION](LICENSE-EXCEPTION).

AirPlay, Apple, and HomeKit are trademarks of Apple Inc. AuraLink is an independent project and is not affiliated with, endorsed by, or sponsored by Apple Inc.
