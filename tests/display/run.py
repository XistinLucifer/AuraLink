#!/usr/bin/env python3
"""Check the OLED status screens still draw, and are chosen, as verified.

golden.txt holds a checksum of every frame of every screen. It was written by
oracle/run_oracle.py, which proves those frames are pixel-identical to the
original preview sketches drawn with Adafruit_GFX. This test redraws them from
the firmware's own code (components/display/display_screens.c) on the real u8g2
frame buffer and compares.

Requires Python 3, a C compiler and the u8g2 submodule; no ESP-IDF or hardware.
Run from any directory with: python3 tests/display/run.py
"""

import subprocess
import sys
import tempfile
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import portbuild  # noqa: E402
from sim import build as simbuild  # noqa: E402

MODES = ["boot", "paired", "dino", "hk", "hk2", "radio", "setup", "standby", "volume"]

golden = {}
for line in (HERE / "golden.txt").read_text().split("\n"):
    if line:
        mode, index, crc = line.split()
        golden[(mode, int(index))] = crc

with tempfile.TemporaryDirectory(prefix="display-tests-") as temporary:
    port = portbuild.build(temporary)
    failures = 0
    for mode in MODES:
        out = Path(temporary) / f"{mode}.bin"
        subprocess.run([str(port), mode, str(out)], check=True)
        data = out.read_bytes()
        frames = [data[i:i + 1024] for i in range(0, len(data), 1024)]
        expected = sorted(i for (m, i) in golden if m == mode)
        if len(frames) != len(expected):
            print(f"{mode}: drew {len(frames)} frames, expected {len(expected)}")
            failures += 1
            continue
        bad = [i for i, f in enumerate(frames) if f"{zlib.crc32(f):08x}" != golden[(mode, i)]]
        print(f"{mode:8s} {len(frames):4d} frames  {'ok' if not bad else 'CHANGED at ' + str(bad[:5])}")
        failures += bool(bad)

    # How long each boot and device-connected step is held, against the sketches' delay() values.
    out = Path(temporary) / "delays.txt"
    subprocess.run([str(port), "delays", str(out)], check=True)
    boot = [int(l.split()[2]) for l in out.read_text().split("\n") if l.startswith("boot ")]
    paired = [int(l.split()[2]) for l in out.read_text().split("\n") if l.startswith("paired ")]
    # boot: 40 ripples @25, 16 line @12, 9 title @70, subtitle @200, 26 progress @18
    # (the last +150), then the flash: 90 on, 150 off
    expect_boot = [25] * 40 + [12] * 16 + [70] * 9 + [200] + [18] * 25 + [18 + 150] + [90, 150]
    # paired: 44 packets @20, 18 closing @15 (the last +100), CONNECTED held 2000
    expect_paired = [20] * 44 + [15] * 17 + [15 + 100] + [2000]
    for name, got, want in (("boot timing", boot, expect_boot), ("paired timing", paired, expect_paired)):
        ok = got == want
        print(f"{name:14s} {'ok' if ok else 'CHANGED'}")
        failures += not ok

    # Screen selection: the real display.c on a virtual clock (sim/sim_main.c).
    # Each line is the time a screen came up, in ms, and which; times may be
    # off by one tick of the polling interval.
    sim = simbuild.build(temporary)
    SCENARIOS = {
        "idle": [(0, "BOOT"), (2880, "IDLE"), (122880, "STANDBY"), (242880, "OFF")],
        # After the connected animation the panel rests on standby; the track
        # screen comes up when the track info arrives (17000), not before.
        "airplay": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY"),
                    (17000, "PLAYBACK"), (20000, "VOLUME"), (23000, "PLAYBACK"),
                    (30000, "VOLUME"), (32000, "PLAYBACK")],
        "playing_long": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY"),
                         (17000, "PLAYBACK"), (20000, "VOLUME"), (23000, "PLAYBACK"),
                         (30000, "VOLUME"), (32000, "PLAYBACK")],
        # Connected with nothing playing: standby, then panel off like any idle panel.
        "connected_idle": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY"),
                           (253250, "OFF"), (300000, "STANDBY"), (305000, "PLAYBACK")],
        "meta_late": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY"),
                      (100000, "PLAYBACK")],
        "no_meta": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY")],
        # Radio, then AirPlay takes the speaker: the station's screen goes at once
        # and the AirPlay track screen follows its info (checked below to use the
        # AirPlay layout, with a progress bar, not the radio's LIVE one).
        "radio_to_airplay": [(0, "BOOT"), (2880, "IDLE"), (10000, "RADIO"), (15000, "PLAYBACK"),
                             (32000, "STANDBY"), (36000, "PLAYBACK")],
        "wifi": [(0, "BOOT"), (2880, "IDLE"), (13000, "NO_WIFI"), (20000, "IDLE")],
        "setup": [(0, "BOOT"), (2880, "IDLE"), (10000, "SETUP")],
        "homekit": [(0, "BOOT"), (2880, "IDLE"), (10000, "HK_CODE"), (15000, "IDLE"),
                    (20000, "HK_CODE"), (25000, "CONNECT"), (28250, "IDLE")],
        "radio": [(0, "BOOT"), (2880, "IDLE"), (10000, "RADIO"), (15000, "PLAYBACK"), (60000, "IDLE")],
        "paused": [(0, "BOOT"), (2880, "IDLE"), (10000, "CONNECT"), (13250, "STANDBY"), (17000, "PLAYBACK"),
                   (140000, "STANDBY"), (260000, "OFF")],
        "wake": [(0, "BOOT"), (2880, "IDLE"), (122880, "STANDBY"), (242880, "OFF"),
                 (300000, "HK_CODE"), (301000, "IDLE")],
    }
    for name, want in SCENARIOS.items():
        run = subprocess.run([str(sim), name], capture_output=True, text=True, timeout=120)
        got = [(int(l.split()[0]), l.split()[1]) for l in run.stdout.split("\n") if l]
        ok = run.returncode == 0 and [g[1] for g in got] == [w[1] for w in want] and all(
            abs(g[0] - w[0]) <= 500 for g, w in zip(got, want))
        print(f"screens: {name:13s} {'ok' if ok else 'CHANGED ' + str(got)}")
        failures += not ok

    # Which layout the track screen used, from the markers the simulator prints.
    for name, wants in (("radio_to_airplay", ["[radio]", "[airplay]"]), ("radio", ["[radio]"]),
                        ("airplay", ["[airplay]"])):
        run = subprocess.run([str(sim), name], capture_output=True, text=True, timeout=120)
        layouts = [l.split()[2] for l in run.stdout.split("\n") if " PLAYBACK " in l]
        ok = run.returncode == 0 and layouts[:len(wants)] == wants
        print(f"layout: {name:16s} {'ok' if ok else 'CHANGED ' + str(layouts)}")
        failures += not ok

sys.exit(1 if failures else 0)
