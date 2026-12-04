# Getting started

Building an AirPlay speaker from scratch takes four steps and about half an hour, most of
which is waiting for a firmware flash.

```mermaid
flowchart LR
    A["1. Shopping list<br/><small>~$10, two boards</small>"]
    B["2. Assembly<br/><small>no soldering</small>"]
    C["3. Flash<br/><small>from your browser</small>"]
    D["4. First boot<br/><small>join setup WiFi</small>"]
    E(["Playing music"])

    A --> B --> C --> D --> E

    OWN["Already own a<br/>supported board?"] -.->|skip ahead| C

    classDef done stroke:#26a69a,stroke-width:2px
    class E done
```

1. **[Shopping list](shopping-list.md)** — two boards and a pin header, roughly $10
2. **[Assembly](assembly.md)** — the DAC plugs straight onto the ESP32, no soldering
3. **[Flash the firmware](flashing.md)** — download the GitHub Actions artifact or use PlatformIO / ESP-IDF
4. **[First boot](first-boot.md)** — join the setup WiFi and point it at your network

If you already have the supported ESP32-S3 N16R8 and PCM5102A, skip the first two steps
and go straight to [flashing](flashing.md).

!!! tip "Which chip should I buy?"

    Use an **ESP32-S3 N16R8** module. The N16R8 designation means 16 MB flash and
    8 MB PSRAM, both required by this firmware configuration.
