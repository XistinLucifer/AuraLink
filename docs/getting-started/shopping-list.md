# Shopping list

You need two boards and a few wires. Everything is available on AliExpress or Amazon for
under $10 total.

| Component | What to search for | Price |
| --- | --- | --- |
| **ESP32-S3 dev board** | "ESP32-S3 N16R8" | ~$5 |
| **PCM5102A DAC board** | "PCM5102A I2S DAC" — the small purple board with a 3.5 mm jack | ~$3 |
| **Female 2.54 mm header** | "Female pin header 2.54mm single row" — 1×6 or longer, cut to size | ~$0.50 |

## Check the DAC board

Verify the solder bridges on your PCM5102A are in the same position as the picture below.
Boards ship with varying default configurations, and the wrong bridge position is a common
cause of silence.

<figure markdown>
  ![PCM5102A DAC board showing the expected solder bridge positions](../assets/PCM5102A.png){ width="500" }
  <figcaption>PCM5102A with the expected solder bridge configuration</figcaption>
</figure>

## Optional extras

The supported wiring includes an SSD1306 OLED for playback information. Other display,
button and network hardware is not part of this target configuration.
