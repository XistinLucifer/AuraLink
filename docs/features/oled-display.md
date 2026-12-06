# OLED display

A small OLED screen can show the currently playing track: title, artist, album, a progress
bar and playback time. Long text scrolls automatically and a pause indicator appears when
playback is paused.

These panels are widely available for $1–2. Search for "0.96 inch OLED I2C SSD1306".

## Status screens

The display reacts to what the device is doing. The animated screens are drawn for a
128×64 panel. When several things apply at once, the highest one in this list is shown;
when it ends, the one underneath comes back.

| Priority | Screen | Shown when |
| --- | --- | --- |
| 1 | Boot animation | Every boot, about 3 seconds |
| 2 | HomeKit setup code | A controller is pairing with HomeKit for the first time. Shows the code from the serial console and goes away when pairing ends or fails |
| 3 | Device connected | An AirPlay device connects, or HomeKit pairing succeeds |
| 4 | Volume | The AirPlay sender changes the volume. Shown for 2 seconds, restarted by each change, then the previous screen returns. Volume 0 reads `MUTE` |
| 5 | Wi-Fi setup | No Wi-Fi credentials are stored yet (first boot) |
| 6 | No Wi-Fi (dinosaur) | Stored Wi-Fi has been unreachable for 3 seconds. Goes away on reconnect |
| 7 | Radio connecting | The radio is connecting to a stream or refilling its buffer |
| 8 | Playback | Track information, unchanged |
| 9 | Standby animation | Nothing playing and no activity for the standby delay |
| 10 | Logo | Idle, before standby starts |
| – | Off | The panel switches off after the panel off delay |

Activity (a connection, volume change, pairing, Wi-Fi change, a radio start) restarts the
idle timer and wakes the panel at once. Playing audio prevents standby; a paused session
does not. The Wi-Fi setup and No Wi-Fi screens stay up until the situation changes.

!!! note "HomeKit code on the display"

    While an unpaired accessory is being added in the Home app the setup code is visible
    on the OLED, in addition to the serial console. It is only shown when no controller is
    paired yet.

## Supported displays

| Controller | Resolution | Bus |
| --- | --- | --- |
| SSD1306 | 128×64 | I2C or SPI |
| SH1106 | 128×64 | I2C or SPI |
| SSD1309 | 128×64 | I2C or SPI |

128×32 panels (SSD1306 and SH1106) also work and switch to a compact two-line layout.

## Wiring (I2C, the default)

| OLED pin | ESP32 GPIO | Function |
| --- | --- | --- |
| SDA | 21 | I2C data |
| SCL | 22 | I2C clock |
| VCC | 3.3 V | Power |
| GND | GND | Ground |

The default I2C address is `0x3C`. If your panel uses `0x3D`, change it under
**AuraLink Configuration → Display Configuration**.

## Enabling the display

The display is **disabled by default**.

=== "ESP-IDF"

    ```bash
    idf.py menuconfig
    # AuraLink Configuration → Display Configuration
    #   Enable "Enable OLED display"
    #   Select your driver (SSD1306, SH1106 or SSD1309)
    #   Select bus type (I2C or SPI) and set GPIO pins if needed
    ```

=== "PlatformIO"

    Run menuconfig through PlatformIO:

    ```bash
    pio run -e esp32s3 -t menuconfig
    ```

    Or add the options to your sdkconfig defaults directly:

    ```ini
    CONFIG_DISPLAY_ENABLED=y
    CONFIG_DISPLAY_I2C_SDA=21
    CONFIG_DISPLAY_I2C_SCL=22
    ```

## Options

| Option | Default | Description |
| --- | --- | --- |
| Display driver | SSD1306 | SSD1306, SH1106 or SSD1309 |
| Display height | 64 pixels | 64 or 32 |
| Bus type | I2C | I2C or SPI |
| I2C SDA GPIO | 21 | Data line, I2C mode |
| I2C SCL GPIO | 22 | Clock line, I2C mode |
| I2C address | 0x3C | 7-bit address, 0x3C or 0x3D |
| Flip display | No | Rotate output 180° |
| Refresh interval | 500 ms | How often Wi-Fi and radio state are checked (capped at 500 ms), 100–5000 ms |
| Standby animation delay | 120000 ms | Idle time before the standby animation; 0 disables it |
| Panel off delay | 120000 ms | Time after standby starts before the panel switches off; 0 keeps standby on |

SPI mode exposes additional GPIO settings for CLK, MOSI, CS, DC and RST.

!!! note "Submodules required"

    OLED rendering uses the `u8g2` and `u8g2-hal-esp-idf` git submodules. Clone with
    `--recursive`, or run `git submodule update --init --recursive` in an existing
    checkout, otherwise the build fails.
