# Bluetooth A2DP

ESP32-based boards can receive audio over **Bluetooth Classic A2DP**, letting any phone,
tablet or laptop stream music without an Apple device. The receiver appears as a standard
Bluetooth speaker with AVRCP metadata and volume control.

!!! warning "ESP32 only"

    Bluetooth Classic exists only on the original ESP32. The ESP32-S3, S2 and C5 have
    Bluetooth LE or nothing at all, so A2DP is not available there. The generic `esp32s3`
    build contains no Bluetooth support.

The Bluedroid stack is used for A2DP. It is very tight on both RAM and flash, which is why
Bluetooth builds are separate environments rather than being enabled everywhere.

## How it works

- AirPlay and Bluetooth coexist in the firmware but are **mutually exclusive at runtime**
- When a Bluetooth device connects, AirPlay is suspended automatically
- When it disconnects, AirPlay resumes
- Bluetooth discoverability is disabled during an active AirPlay session, so a stray phone
  cannot interrupt playback
- AVRCP provides volume sync and track metadata (artist, title, album) for the display
- The phone's volume is applied on the DAC where it has a volume control, and otherwise
  in software, where the bottom of the phone's slider is silence
- Bluetooth volume is saved to NVS and restored on reconnect
- Audio goes through the same channel mode and [software EQ](software-eq.md) as AirPlay

The [coexistence state diagram](../reference/architecture.md#runtime-coexistence-rules)
shows how the two protocols hand off to each other.

## Pairing

The device advertises the same name as your AirPlay device name, which you set in the web
interface. Pairing uses a fixed PIN, `05032026` by default, configurable under
**Bluetooth Configuration** in `menuconfig`.

Secure Simple Pairing (SSP) can optionally be enabled for Bluetooth 2.1+ devices, which
uses numeric confirmation instead of a PIN. SSP needs a display to show the confirmation
number, and that is not implemented yet.

## Availability on this target

The retained ESP32-S3 N16R8 target does not support Bluetooth Classic A2DP. The
Bluetooth implementation and defaults remain in the source for other ESP32
hardware, but no such board target is configured or built in this repository.

## Buttons over Bluetooth

Unlike AirPlay, [hardware buttons](buttons.md) work fully over Bluetooth regardless of
protocol settings, because AVRCP passthrough carries play/pause and track-skip commands
natively.
