# Architecture

AuraLink is a dedicated ESP32-S3 N16R8 network speaker firmware. Its audio
sources are AirPlay 2 and internet radio; both use the PCM5102A I²S output.

## Audio signal flow

```mermaid
flowchart LR
    APP["iPhone / iPad / Mac"] --> WIFI["Wi-Fi"]
    WIFI --> AP["AirPlay 2 receiver"]
    RADIO["HTTPS MP3 station"] --> MP3["Radio stream decoder"]
    AP --> DECODE["Audio decode and buffering"]
    MP3 --> DECODE
    DECODE --> ARB["Audio source selection"]
    ARB --> I2S["I²S output"]
    I2S --> DAC["PCM5102A"]
    DAC --> AMP["Amplifier and speakers"]
    classDef source stroke:#5c6bc0,stroke-width:2px
    class APP,RADIO source
```

AirPlay discovery uses mDNS. RTSP carries session control, including the
sender's volume, and PTP provides clock synchronisation. AirPlay 2 buffered
AAC and realtime ALAC streams use separate receive and timing paths.

Internet radio retrieves HTTPS MP3 streams and extracts Icecast/Shoutcast
metadata before decoding. Radio uses a fixed unity-gain output level. AirPlay
volume is stored on the active RTSP connection and follows the volume chosen
on the iPhone, iPad, or Mac. There is no device-wide audio-volume setting.

AirPlay takes priority when it starts: active radio playback is stopped and
does not resume automatically when the AirPlay session ends.

## HomeKit

The native HomeKit server is independent of the AirPlay RTSP/HAP pairing
implementation. It exposes two accessories:

- **Radio**, with station selection and playback controls.
- **Status LED**, with master On/Off and brightness.

The radio accessory intentionally has no speaker-volume or mute service.
AirPlay volume remains controlled by the sender.

## Network and setup

Wi-Fi starts in access-point mode when no credentials are stored. The
`AuraLink Setup` captive portal serves the initial configuration page at
`http://192.168.4.1/`. After joining the configured network, the web server
provides radio-station management, device settings, playback status, and logs.

## Display and indicators

The standard build uses a 128×64 SSD1306 OLED over I²C and the ESP32-S3 RGB
status LED on GPIO48. The display shows playback metadata and radio information.
The HomeKit LED accessory controls the status, error, and RGB LED outputs
together.

## Source layout

```text
main/
├── main.c                  # Startup and audio-source arbitration
├── radio.c                 # Internet-radio station and stream handling
├── playback_control.c      # AirPlay transport commands and pause fallback
├── playback_events.c       # Playback state and metadata events
├── settings.c              # Wi-Fi, device, LED and protocol settings
├── homekit/                # Native HomeKit accessories and state
├── audio/                  # AirPlay receive, decode, timing and I²S output
├── rtsp/                   # AirPlay RTSP server, session and volume handling
├── hap/                    # AirPlay HAP pairing and crypto
├── plist/                  # Apple property-list parsing
└── network/                # Wi-Fi, mDNS, PTP, NTP and web server

components/
├── boards/                 # ESP32-S3 board support and pin defaults
├── dac/                    # DAC abstraction
├── dac_pcm51xx/             # PCM51xx DAC driver component
├── display/                # OLED driver and disabled-display stub
├── homekit/                # Espressif HomeKit SDK submodule
└── spiffs_storage/          # Web UI filesystem
```

## Build profile

The repository builds one target: ESP32-S3 N16R8 with 16 MB flash, 8 MB PSRAM,
PCM5102A I²S DAC, SSD1306 OLED, Wi-Fi, AirPlay 2, internet radio, and native
HomeKit. Optional Bluetooth, USB audio, Ethernet, S/PDIF, alternate DAC,
TFT/LVGL, and software-EQ implementations are not part of this firmware.
