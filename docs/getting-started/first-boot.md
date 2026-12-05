# First boot

On its first start the device has no Wi-Fi credentials, so it creates its own
network and a captive portal for setup.

1. Power the ESP32-S3 N16R8 over USB-C.
2. Join the **AuraLink Setup** Wi-Fi network from a phone or laptop.
3. Open the captive portal, or browse to [http://192.168.4.1/](http://192.168.4.1/).
4. Select your home Wi-Fi network and enter its password.
5. Save the settings. AuraLink restarts and joins your network.
6. Open an AirPlay-capable app and select AuraLink as the audio output.

Settings are stored in NVS and survive restarts and firmware updates.

!!! tip "If Wi-Fi setup fails"

    After repeated connection failures the device returns to setup mode.
    Rejoin `AuraLink Setup` and correct the credentials.

## Web interface

Once AuraLink joins your network, open its IP address in a browser. The web
interface provides:

- Device name and Wi-Fi configuration.
- Internet-radio station management and play/stop controls.
- Playback status, track metadata, and live logs.
- LED brightness and display settings.
- Device restart.

AuraLink has no local audio-volume slider. During AirPlay playback, use the
volume controls on the iPhone, iPad, or Mac sending the audio. Internet radio
uses a fixed output level.

Firmware updates are flashed over USB. See the [flashing guide](flashing.md).

## Something not working?

If the setup network never appears, the portal shows "file not found", or
playback is silent, see [Troubleshooting](../troubleshooting.md).
