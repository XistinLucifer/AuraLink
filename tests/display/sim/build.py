"""Build tests/display/sim/sim_main.c: the real display.c on a virtual clock."""
import subprocess
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
U8G2 = ROOT / "components/u8g2/csrc"
DISPLAY = ROOT / "components/display"


def build(out_dir):
    out = Path(out_dir) / "sim"
    # The repository ignores sdkconfig.* files, so the stub config is kept
    # under another name and copied into place for the build.
    gen = Path(out_dir) / "gen"
    gen.mkdir(exist_ok=True)
    (gen / "sdkconfig.h").write_text((HERE / "stubs/cfg/display_config_stub.h").read_text())
    skip = {"u8g2_d_setup.c"}
    sources = sorted(p for p in U8G2.glob("*.c")
                     if p.name not in skip and not p.name.startswith(("mui", "u8log"))
                     and (not p.name.startswith("u8x8_d_") or p.name == "u8x8_d_ssd1306_128x64_noname.c"))
    cmd = ["cc", "-std=gnu11", "-O1", "-w", "-I", str(gen), "-I", str(HERE / "stubs"), "-I", str(U8G2),
           "-I", str(DISPLAY), "-I", str(DISPLAY / "include"), "-I", str(ROOT / "main"),
           str(HERE / "sim_main.c"), str(DISPLAY / "display_gfx.c"),
           str(DISPLAY / "display_screens.c")] + [str(s) for s in sources] + ["-lm", "-o", str(out)]
    subprocess.run(cmd, check=True)
    return out
