#!/usr/bin/env python3
"""Check the firmware's status screens against the original preview sketches.

Builds Adafruit_GFX and the eight preview .ino sketches on the desktop, records
every frame each one draws, then compares them, pixel for pixel, with the same
frames drawn by the firmware's own code (components/display/display_screens.c on
the real u8g2 frame buffer).

    python3 tests/display/oracle/run_oracle.py ADAFRUIT_GFX_SRC SKETCH_DIR [--golden]

ADAFRUIT_GFX_SRC  the "src" folder of github.com/adafruit/Adafruit-GFX-Library
SKETCH_DIR        the folder holding boot_animation.ino and the other sketches
--golden          rewrite tests/display/golden.txt from the verified frames

Needs g++ and gcc. Not run by CI, which has only golden.txt.
"""
import subprocess, sys, tempfile, zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(HERE.parent))
import portbuild  # noqa: E402

SKETCHES = [
    # mode, sketch file, port mode(s)
    ("BOOT", "boot_animation.ino", ["boot"]),
    ("PAIRED", "device_paired_animation.ino", ["paired"]),
    ("DINO", "dino_no_internet.ino", ["dino"]),
    ("HK", "homekit_code_screen.ino", ["hk"]),
    ("RADIO", "radio_connecting.ino", ["radio"]),
    ("SETUP", "setup_screen.ino", ["setup"]),
    ("STANDBY", "standby_screen.ino", ["standby"]),
    ("VOLUME", "volume_animation.ino", ["volume"]),
]


def frames(path):
    data = Path(path).read_bytes()
    return [data[i:i + 1024] for i in range(0, len(data), 1024)]


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    golden = "--golden" in sys.argv
    gfx_src, sketch_dir = Path(args[0]), Path(args[1])
    tmp = Path(tempfile.mkdtemp(prefix="oled-oracle-"))
    port = portbuild.build(tmp)
    failures = 0
    lines = []

    for mode, sketch, port_modes in SKETCHES:
        exe = tmp / f"oracle_{mode}"
        src = sketch_dir / sketch
        subprocess.run(
            ["g++", "-std=gnu++17", "-O1", "-w", "-DARDUINO=100", f"-DMODE_{mode}",
             f'-DSKETCH="{src}"', "-I", str(HERE / "stubs"), "-I", str(gfx_src),
             str(HERE / "oracle_main.cpp"), str(gfx_src / "Adafruit_GFX.cpp"),
             "-o", str(exe)], check=True)
        ref_file = tmp / f"ref_{mode}.bin"
        subprocess.run([str(exe), str(ref_file)], check=True)
        ref = frames(ref_file)

        pm = port_modes[0]
        got_file = tmp / f"port_{pm}.bin"
        subprocess.run([str(port), pm, str(got_file)], check=True)
        got = frames(got_file)

        # The sketches end boot/paired by blanking the panel for the app; the
        # firmware hands straight to the next screen, so those blank frames
        # are not drawn.
        extra_ok = all(f == bytes(1024) for f in ref[len(got):])
        n = len(got)
        bad = [i for i in range(n) if ref[i] != got[i]]
        status = "ok"
        if len(ref) < len(got) or not extra_ok or bad:
            status = f"MISMATCH (frames {bad[:8]}{'...' if len(bad) > 8 else ''}, "\
                     f"ref={len(ref)} port={len(got)})"
            failures += 1
        print(f"{mode:8s} {len(got):4d} frames  {status}")
        for i, f in enumerate(got):
            lines.append(f"{pm} {i} {zlib.crc32(f):08x}")

    # A second code through the HomeKit screen: only the digits differ.
    src = tmp / "hk2.ino"
    src.write_text((sketch_dir / "homekit_code_screen.ino").read_text().replace("123-45-678", "987-65-432"))
    exe = tmp / "oracle_HK2"
    subprocess.run(["g++", "-std=gnu++17", "-O1", "-w", "-DARDUINO=100", "-DMODE_HK", f'-DSKETCH="{src}"',
                    "-I", str(HERE / "stubs"), "-I", str(gfx_src), str(HERE / "oracle_main.cpp"),
                    str(gfx_src / "Adafruit_GFX.cpp"), "-o", str(exe)], check=True)
    subprocess.run([str(exe), str(tmp / "ref_hk2.bin")], check=True)
    subprocess.run([str(port), "hk2", str(tmp / "port_hk2.bin")], check=True)
    same = frames(tmp / "ref_hk2.bin") == frames(tmp / "port_hk2.bin")
    print(f"HK2      {800:4d} frames  {'ok' if same else 'MISMATCH'}")
    failures += 0 if same else 1
    for i, f in enumerate(frames(tmp / "port_hk2.bin")):
        lines.append(f"hk2 {i} {zlib.crc32(f):08x}")

    if golden and not failures:
        (HERE.parent / "golden.txt").write_text("\n".join(lines) + "\n")
        print("wrote tests/display/golden.txt")
    sys.exit(1 if failures else 0)


main()
