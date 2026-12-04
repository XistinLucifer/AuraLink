---
title: AuraLink
hide:
  - navigation
---

# AuraLink

**Turn an ESP32-S3 N16R8 and PCM5102A DAC into an AirPlay 2 speaker with internet radio.**

AuraLink receives AirPlay 2 audio from your Apple devices and can play live internet radio.
The firmware is configured for an ESP32-S3 N16R8, PCM5102A DAC and SSD1306 OLED.

No cloud. No app. Just tap and play.

!!! tip "Build the firmware"

    Run **Build AuraLink ESP32-S3 firmware** from the repository's Actions tab, then
    download the `AuraLink-ESP32S3-N16R8` artifact. See the
    [flashing guide](getting-started/flashing.md).

<div class="grid cards" markdown>

-   __New here?__

    Get the ESP32-S3 N16R8 and PCM5102A DAC.

    [Start here](getting-started/index.md)

-   __Already have a board?__

    ESP32-S3 N16R8 with a PCM5102A DAC.

    [Pick your board](boards/index.md)

-   __Something not working?__

    No setup WiFi, no sound, missing web pages, build errors.

    [Troubleshooting](troubleshooting.md)

-   __Want to hack on it?__

    Build environments, audio pipeline, protocol stack.

    [Architecture](reference/architecture.md)

</div>

## What you are building

<figure markdown>
  ![An ESP32-S3 with a PCM5102A DAC plugged onto it, forming a small stacked board with a 3.5 mm jack](assets/ESP_PCM_front.png){ width="240" }
  <figcaption>Two boards, one pin header, no soldering — the 3.5 mm jack goes to your amplifier</figcaption>
</figure>

## How it works in 30 seconds

```mermaid
flowchart LR
    P["iPhone / Mac"]
    W(("WiFi"))
    E["ESP32<br/><small>this firmware</small>"]
    D["DAC"]
    S["Your speakers"]

    P -->|AirPlay| W --> E -->|I2S| D -->|analog| S

    classDef hi stroke:#26a69a,stroke-width:3px
    class E hi
```

Your phone sees an AirPlay speaker on the network. The ESP32 receives the encrypted
stream, decodes it, keeps it clock-synced to the sender, and pushes the audio out over I2S
to a DAC. The DAC drives your amplifier. Full detail in
[architecture](reference/architecture.md).

## Supported hardware

The supported hardware is an **ESP32-S3 N16R8** with an external **PCM5102A I2S DAC**
and **SSD1306 OLED**. See the [board guide](boards/esp32s3-pcm5102a.md) for wiring.

## Features

- **AirPlay 2** — appears natively in Control Center and every AirPlay-capable app
- **ALAC and AAC decoding** — handles both live streaming (Siri, calls) and music playback
- **Internet radio** — HTTPS MP3 streams with station controls and now-playing metadata
- **Multi-room** — PTP-based timing for synchronised playback across devices
- **OLED display** — station name and playback information
- **WiFi** — network configuration through the web UI
- **Web configuration** — set WiFi and device name from a browser
- **OTA updates** — update over WiFi; USB is only needed for the first flash
- **48 kHz output** — optional 44.1 → 48 kHz conversion for DACs and S/PDIF receivers that need it

### Limitations

- Audio only — no AirPlay video or photos
- Needs a decent WiFi signal for stable streaming

## Acknowledgements

- [Shairport Sync](https://github.com/mikebrady/shairport-sync) — the reference AirPlay implementation
- [openairplay/airplay2-receiver](https://github.com/openairplay/airplay2-receiver) — Python AirPlay 2 implementation
- [Espressif](https://github.com/espressif) — ESP-IDF framework and codec libraries

## License

Copyright © 2026 Rémi Bouteiller and the airplay-esp32 contributors.

AuraLink is based on airplay-esp32 and is distributed under
**[GPL-3.0-or-later](https://github.com/rbouteiller/airplay-esp32/blob/main/LICENSE)**. You
may use, modify and redistribute it, including commercially, provided you release your
source under the GPL as well.

An
[additional permission](https://github.com/rbouteiller/airplay-esp32/blob/main/LICENSE-EXCEPTION)
allows the firmware to be linked against Espressif's closed binary components, such as the
`esp_audio_codec` ALAC, AAC and MP3 decoders. The licenses of everything else that ends up in
the firmware are listed in
[THIRD-PARTY-NOTICES.md](https://github.com/rbouteiller/airplay-esp32/blob/main/THIRD-PARTY-NOTICES.md).

## Legal

This is an independent project based on protocol analysis. It is not affiliated with
Apple Inc., is not guaranteed to work with future iOS or macOS versions, and is provided
as-is without warranty.
