# Display Component

AuraLink's ESP32-S3 N16R8 profile uses a 128×64 SSD1306 OLED over I²C.
The display component keeps a stub implementation for builds where the
display is disabled.

## Default wiring

| OLED pin | ESP32-S3 GPIO |
|---|---:|
| SDA | 1 |
| SCL | 2 |
| VCC | 3.3 V |
| GND | GND |

The default I²C address is `0x3C`. Display configuration is defined by
`config/sdkconfig.defaults.airplay-s3`.
