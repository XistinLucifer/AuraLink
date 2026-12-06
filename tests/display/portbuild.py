"""Build tests/display/port_main.c against the real display code and u8g2."""
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
U8G2 = ROOT / "components/u8g2/csrc"
DISPLAY = ROOT / "components/display"


def build(out_dir):
    out = Path(out_dir) / "port"
    # Everything the frame buffer needs, without the font tables and without
    # u8g2_d_setup.c, which references every display driver there is.
    skip = {"u8g2_d_setup.c", "u8g2_fonts.c", "u8x8_fonts.c"}
    sources = sorted(p for p in U8G2.glob("*.c")
                     if p.name not in skip and not p.name.startswith(("mui", "u8log"))
                     and (not p.name.startswith("u8x8_d_") or p.name == "u8x8_d_ssd1306_128x64_noname.c"))
    cmd = ["cc", "-std=gnu11", "-O1", "-w", "-I", str(U8G2), "-I", str(DISPLAY),
           str(HERE / "port_main.c"), str(DISPLAY / "display_gfx.c"),
           str(DISPLAY / "display_screens.c")] + [str(s) for s in sources] + ["-lm", "-o", str(out)]
    subprocess.run(cmd, check=True)
    return out
