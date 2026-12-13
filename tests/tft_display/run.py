#!/usr/bin/env python3
"""Run the TFT renderer on the host.

Builds the firmware's own drawing code (tft_gfx.c, tft_ui.c, tft_clock.c,
fonts, icons), the visualizer's analysis (tft_spectrum.c) and the PCM tap with
sanitizers,
renders every screen state and checks the redraw area and touch target the
display task relies on. Requires Python 3 and a C compiler; no ESP-IDF installation or hardware needed.

Run from any directory with:  python3 tests/tft_display/run.py [output-dir]
If an output directory is given, each rendered screen is written there as a
PPM image for inspection.
"""

import os
from pathlib import Path
import shlex
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
COMPONENT = ROOT / "components" / "tft_display"

with tempfile.TemporaryDirectory(prefix="tft-tests-") as temporary:
    binary = Path(temporary) / "test"
    out_dir = sys.argv[1] if len(sys.argv) > 1 else temporary
    command = shlex.split(os.environ.get("CC", "cc")) + [
        "-std=gnu11", "-Wall", "-Wextra", "-Werror", "-g",
        "-fsanitize=address,undefined",
        "-I", str(HERE / "stubs"),
        "-I", str(COMPONENT), "-I", str(ROOT / "main"),
        "-I", str(ROOT / "main" / "audio"),
        str(HERE / "test.c"),
        str(COMPONENT / "tft_gfx.c"), str(COMPONENT / "tft_ui.c"),
        str(COMPONENT / "tft_fonts.c"), str(COMPONENT / "tft_icons.c"),
        str(COMPONENT / "tft_spectrum.c"),
        str(COMPONENT / "tft_clock.c"),
        str(ROOT / "main" / "audio" / "audio_tap.c"),
        "-lm", "-o", str(binary),
    ]
    subprocess.run(command, check=True)
    subprocess.run([str(binary), out_dir], check=True)
