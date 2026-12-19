# AuraLink

**AuraLink turns an ESP32-S3 into a compact network audio receiver, bringing AirPlay, internet radio, and Apple Home control to a DIY speaker.**

Built for the **ESP32-S3 N16R8** (16 MB flash, 8 MB PSRAM), AuraLink combines wireless audio playback, a browser-based control panel, an OLED status display, an optional touchscreen Now Playing display, plant-soil monitoring, and native HomeKit accessories in one self-hosted firmware project.

## Features

### Wireless audio

- **AirPlay 2 receiver** for iPhone, iPad, and Mac, with AAC and ALAC audio paths.
- Encrypted session handling, network discovery, and PTP-based audio timing.
- Optional **classic AirPlay 1 / RAOP mode** for compatible senders. This is a stored setting that takes effect after a restart, not a simultaneous second receiver.
- Track title, artist, album, playback state, and progress metadata.
- Album artwork reception for the standard N16R8 profile, displayed in the web interface (and on the TFT) when the sender provides a supported image.

### Internet radio

- Play HTTPS MP3 internet-radio streams.
- Add, edit, remove, and select stations from the web interface.
- Read Icecast/Shoutcast stream-title metadata and show current programme information.
- Save station configuration in non-volatile storage so it survives restarts.
- Buffer streams in PSRAM and recover from interrupted connections.

AirPlay takes priority over internet radio. Starting an AirPlay session stops radio playback; radio does not automatically resume afterwards.

### Apple Home

AuraLink runs a native HomeKit accessory server alongside its AirPlay services.

- Select configured internet-radio stations and control radio playback from Apple Home.
- Control the status LED through the **Status LED** Lightbulb accessory, including master On/Off and brightness.
- Pair over the local Wi-Fi network. Pairing data is stored independently of AirPlay pairing.

The HomeKit radio accessory does not expose a volume or mute control. AirPlay volume is controlled by the sending iPhone, iPad, or Mac. Internet radio uses a fixed output level.

### Web control panel

Open the device's IP address in a browser to manage and monitor AuraLink:

- Configure Wi-Fi and the device name.
- Manage internet-radio stations and playback.
- View now-playing information, playback status, and album artwork.
- Check the plant-soil reading, trigger a reading, and calibrate the dry and wet points and the low-moisture alert level.
- Adjust LED brightness and available device settings.
- See device overview, live heap statistics, and live console logs.
- Restart the device.

### Displays and status lighting

- 128×64 SSD1306 OLED status display on the standard N16R8 profile, driven by device state: a boot animation, a first-time Wi-Fi setup screen, a no-Wi-Fi screen, the HomeKit setup code while a controller is pairing, a "connected" animation, an AirPlay volume overlay, a radio connecting animation, playback screens with track details and progress, and a standby/idle logo that powers the panel down after a while. After an AirPlay sender connects, the OLED rests on the standby animation and switches to the track screen when the title, artist or album arrives; a sender that stays connected with nothing playing lets the panel turn off on the usual standby and panel-off delays.
- 2.8-inch **touchscreen TFT** showing the album cover, a music visualizer, the plant's soil moisture and a single local **mute** button. It is independent of the OLED. See [TFT display](#tft-display-28-inch-ili9341-touch).
- RGB status LED with brightness control and playback/status indication.

### Optional plant-soil monitoring

The firmware includes a soil-moisture sensor feature for a houseplant. The probe starts with a built-in calibration (dry 4095, wet 600 ADC counts), so a freshly flashed device reports moisture straight away; calibrating the dry and wet points in the web interface replaces it with your own readings, which are kept in flash. AuraLink reports moisture percentage and a configurable low-moisture alert, and exposes them to Apple Home as a **Humidity Sensor** ("Soil Moisture") and an **Occupancy Sensor** ("Plant Needs Water") that triggers when the plant needs water.

The feature is **enabled in the standard N16R8 build** (`CONFIG_SOIL_SENSOR`, on by default) and expects a sensor on the configured ADC and power GPIOs (see the wiring below). Without a sensor connected the rest of the firmware is unaffected; set `CONFIG_SOIL_SENSOR=n` to build without it.

## Hardware

The repository's standard firmware target is:

| Component | Standard configuration |
|---|---|
| MCU | ESP32-S3 N16R8 |
| Flash | 16 MB |
| PSRAM | 8 MB Octal |
| Audio DAC | PCM5102A over I²S |
| Display | 0.96-inch SSD1306 OLED, 128×64, I²C |
| RGB status LED | GPIO 48 |
| Network | 2.4 GHz Wi-Fi |

### Wiring

| ESP32-S3 GPIO | PCM5102A | SSD1306 OLED |
|---|---|---|
| Not connected | SCK / MCLK (tied to GND on the DAC module by default) | |
| GPIO 11 | BCK / BCLK | |
| GPIO 13 | LCK / LRCK | |
| GPIO 12 | DIN | |
| GPIO 1 | | SDA |
| GPIO 2 | | SCL |
| 3.3 V | | VCC |
| GND | GND | GND |

The OLED's default I²C address is `0x3C`. **The PCM5102A module's SCK / MCLK pad is shorted to GND by default. Leave this pad connected to GND and do not connect it to ESP32 GPIO 8 or any other driven GPIO.** AuraLink's firmware may generate an optional I²S master-clock signal on GPIO 8, but that signal is not connected to the DAC. The DAC uses BCK as its clock reference. Check the labels and power requirements of your specific board and DAC before wiring. Do not connect the DAC's analog outputs to the ESP32.

### TFT display (2.8-inch ILI9341, touch)

A 240×320 SPI TFT sits beside the OLED, which is unchanged and still shows the track text and times. In landscape, on a light ivory background:

- **NOW PLAYING** and the album cover on the left.
- A circular **visualizer** on the right. The outer ring and centre dot follow a frequency analysis of the audio actually being played (AirPlay or radio). It keeps moving while muted, because the music is still streaming.
- Under a divider, the **snake plant**: its status (**Good**, **Low** within 10 points above the watering level, or **Needs Water**), the calibrated soil moisture percentage and a bar. It shows **Sensor Offline** if a calibrated probe gives no plausible reading and **Not Available** if the calibration is unusable (see [Plant soil moisture](#plant-soil-moisture)). The reading refreshes at the sensor's interval (10 minutes by default).

The touchscreen has exactly one control, a **local mute** button above the visualizer. It silences AuraLink's own output only; nothing is sent to the iPhone or Mac, and sender volume is untouched. Artwork must be baseline JPEG (what Apple Music and Podcasts send); PNG or progressive covers, and internet radio, show a placeholder.

**Flip clock.** At the moment the OLED starts its standby animation (2 minutes with nothing happening by default), the TFT changes to a flip clock with the date. The TFT stays on: it keeps showing the clock after the OLED panel powers off, and while radio plays or other things wake the OLED. It returns to the screen above only when AirPlay is heard again (music you muted on the TFT counts, so the mute button stays reachable). Because it follows the OLED, the clock does not appear while the OLED never rests, such as with Wi-Fi down.

The time comes from `pool.ntp.org`, so the cards show dashes until the first sync. It is 12-hour at UTC+6 by default; change `CONFIG_TFT_CLOCK_UTC_OFFSET_MINUTES` and `CONFIG_TFT_CLOCK_24_HOUR` under *TFT Display* (daylight saving is not applied).

All pins below are Kconfig options under *TFT Display*.

The table follows the physical order of the module's 14-pin header, first pin at the top when the header is on the left and the board is viewed from the back, so it can be used on a breadboard where the labels are hidden:

| # | Module pin | ESP32-S3 GPIO | Notes |
|---|---|---|---|
| 1 | T_IRQ | GPIO 47 | Pen interrupt, low while touched |
| 2 | T_DO | GPIO 16 | Touch data out (the only MISO line used) |
| 3 | T_DIN | GPIO 18 | Same wire as SDI (MOSI) |
| 4 | T_CS | GPIO 21 | Touch chip select |
| 5 | T_CLK | GPIO 17 | Same wire as SCK |
| 6 | SDO (MISO) | not connected | The display is write-only here |
| 7 | LED (backlight) | GPIO 6 | Driven high after the first frame. If the screen stays black, wire LED to 3.3 V and set `TFT_BL_GPIO` to `-1` |
| 8 | SCK | GPIO 17 | Same wire as T_CLK |
| 9 | SDI (MOSI) | GPIO 18 | Same wire as T_DIN |
| 10 | DC | GPIO 9 | |
| 11 | RESET | GPIO 15 | |
| 12 | CS | GPIO 10 | Display chip select |
| 13 | GND | GND | |
| 14 | VCC | 3.3 V | Not 5 V |

Pins 5 and 8 share one wire (GPIO 17), as do pins 3 and 9 (GPIO 18): put each pair on one breadboard row and run a single jumper to the ESP32.

The module's SD-card slot is not used. The touch controller is an XPT2046 (ADS7843, TSC2046 and HR2046 use the same commands); check the chip marking on yours. If no controller answers, taps are ignored and the display still works. Every tap logs its raw coordinates on the serial console; if the button does not respond where it is drawn, adjust `TFT_TOUCH_SWAP_XY`, `TFT_TOUCH_INVERT_X/Y` and `TFT_TOUCH_RAW_*`. If red and blue are swapped, toggle `TFT_COLOR_ORDER_BGR`.

### Optional soil sensor wiring

The soil-sensor implementation uses configurable GPIO assignments. In the documented N16R8 setup:

| Sensor pin | ESP32-S3 |
|---|---|
| VCC / sensor power | GPIO 5 (switched during readings) |
| GND | GND |
| AO / AOUT | GPIO 4 |
| DO | Not connected |

Do not power the sensor from the ESP32's 3.3 V pin when using this switched-power arrangement. Keep the sensor electronics dry.

## First boot

1. Flash the AuraLink factory image to the ESP32-S3.
2. Power on the board.
3. If Wi-Fi has not been configured, connect your phone or computer to **AuraLink Setup**.
4. Open [http://192.168.4.1/](http://192.168.4.1/) in a browser.
5. Select your home 2.4 GHz Wi-Fi network, enter its password, and save.
6. AuraLink restarts and joins your network. Open its assigned IP address to access the web control panel.
7. Select **AuraLink** from the AirPlay output picker on your Apple device.

Configuration is stored in NVS and persists across restarts.

## Pair with Apple Home

1. Connect AuraLink and your iPhone or iPad to the same local network.
2. Open the serial console during first-time HomeKit pairing, or watch the OLED for the pairing code when the accessory enters pairing mode.
3. In the Apple Home app, choose **Add Accessory**.
4. Enter the HomeKit setup code shown by AuraLink and finish pairing.

The setup code is generated per device and shown during first-time pairing when the accessory has no paired controllers.

## Build and flash

### Download a prebuilt firmware image

GitHub Actions builds the standard ESP32-S3 N16R8 firmware.

1. Open the repository's [Actions](https://github.com/XistinLucifer/AuraLink/actions) page.
2. Open the latest successful **Build AuraLink ESP32-S3 firmware** run.
3. Download the **AuraLink-ESP32S3-N16R8** artifact.
4. Extract the archive and flash `AuraLink-ESP32S3-N16R8-factory.bin` at address `0x0`.

The factory image is a merged image containing the application and required flash data. GitHub Actions builds the image; it does not program your physical board.

### Build locally with ESP-IDF

Requirements:

- ESP-IDF **v6.1**.
- ESP32-S3 toolchain and the Python environment installed by ESP-IDF.
- Git with submodule support.

Clone the repository and its submodules:

```bash
git clone --recurse-submodules https://github.com/XistinLucifer/AuraLink.git
cd AuraLink
```

Build the standard N16R8 profile:

```bash
idf.py set-target esp32s3
idf.py -DSDKCONFIG_DEFAULTS="config/sdkconfig.defaults;config/sdkconfig.defaults.esp32s3;config/sdkconfig.defaults.airplay-s3" build
```

Create a merged factory image:

```bash
cd build
esptool.py --chip esp32s3 merge_bin --format raw -o AuraLink-ESP32S3-N16R8-factory.bin $(cat flash_args)
```

To flash directly over USB, connect the board and run:

```bash
idf.py -p /dev/ttyUSB0 flash
```

Replace `/dev/ttyUSB0` with your system's serial port. For the merged factory image, use your preferred ESP32 flashing tool and write it at address `0x0`.

## Continuous integration and tests

The GitHub Actions workflow runs on pushes and can also be started manually. It checks out the repository and submodules, runs the HomeKit, OLED-display, soil-sensor and TFT-renderer host tests, builds the ESP32-S3 firmware with ESP-IDF 6.1, and uploads the factory image and build configuration artifacts.

## Project layout

```text
AuraLink/
├── main/
│   ├── audio/          # AirPlay audio reception, decoding, buffering and timing
│   ├── homekit/        # Native HomeKit accessories and state synchronization
│   ├── hap/            # AirPlay HAP pairing and cryptography
│   ├── network/        # Wi-Fi, mDNS, PTP, NTP, DNS and web server
│   ├── rtsp/           # AirPlay RTSP server and session handling
│   ├── radio.c         # Internet-radio station and stream handling
│   ├── soil.c          # Soil-moisture monitoring
│   ├── led.c           # Status LED control
│   └── main.c          # Startup and audio-source coordination
├── components/
│   ├── boards/         # ESP32-S3 board profile and partition table
│   ├── dac_pcm51xx/    # PCM5102A-compatible DAC driver
│   ├── display/        # SSD1306 OLED screens and renderer
│   └── tft_display/    # ILI9341 + XPT2046 touch TFT
├── config/             # ESP-IDF defaults and N16R8 product profile
├── data/               # Web control-panel assets
├── scripts/            # Build helpers (SPIFFS image, TFT font generator)
├── tests/              # Host-side component tests
├── third_party/        # Pinned esp-homekit-sdk submodule
└── .github/workflows/  # CI host tests and firmware builds
```

## Audio behaviour and limitations

- AirPlay and internet radio share the same I²S audio output. They are not mixed together.
- AirPlay takes priority and stops active radio playback.
- AirPlay volume follows the active sender's volume setting. The TFT's mute button silences AuraLink's own output only; it never changes the sender's volume or pauses the sender.
- Internet radio uses a fixed 0 dB output level.
- The standard firmware target is ESP32-S3 N16R8 with PCM5102A, SSD1306 OLED, Wi-Fi, AirPlay, internet radio, and native HomeKit. Other board families and optional platform components in the wider source tree are not part of this standard build.

## Contributing

Contributions are welcome. Please read [CONTRIBUTING.md](CONTRIBUTING.md) before submitting a pull request. The project uses clang-format for C and header files, and contributions are distributed under the project's licensing terms.

## License and acknowledgements

AuraLink is licensed under [GPL-3.0-or-later](LICENSE), with the additional permission described in [LICENSE-EXCEPTION](LICENSE-EXCEPTION).

The AirPlay receiver is based on [rbouteiller/airplay-esp32](https://github.com/rbouteiller/airplay-esp32), pinned to commit [35be6fcb58f7224a50b9f8500482fa8a2a989307](https://github.com/rbouteiller/airplay-esp32/commit/35be6fcb58f7224a50b9f8500482fa8a2a989307). Native HomeKit uses Espressif's [esp-homekit-sdk](https://github.com/espressif/esp-homekit-sdk) submodule. See [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md) for third-party components and their licenses.

AirPlay, Apple, and HomeKit are trademarks of Apple Inc. AuraLink is an independent project and is not affiliated with, endorsed by, or sponsored by Apple Inc.
