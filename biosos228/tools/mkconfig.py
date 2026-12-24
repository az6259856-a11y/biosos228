#!/usr/bin/env python3
"""Generate boot_config.asm / boot_config.h from boot.txt.

Invalid or unknown options are silently ignored; defaults are used.
Usage: mkconfig.py [boot.txt] [boot_config.asm] [boot_config.h]
"""
import re
import sys

boot_txt = sys.argv[1] if len(sys.argv) > 1 else "boot.txt"
asm_out = sys.argv[2] if len(sys.argv) > 2 else "build/boot_config.asm"
h_out = sys.argv[3] if len(sys.argv) > 3 else "build/boot_config.h"

COLORS = {
    "black": 0x00000000,
    "blue": 0x00101080,
    "darkgreen": 0x00104010,
    "maroon": 0x00601010,
    "purple": 0x00401050,
}

width, height = 0, 0          # 0x0 = auto VBE mode
text_scale = 2                # 1..3; 2 is readable on a TV
start_color = 0x00000000      # 0x00RRGGBB
cpushow = 1                   # draw core icons in main menu
hints = 1                     # draw hints at the top of UI

try:
    with open(boot_txt, "r", encoding="utf-8", errors="replace") as f:
        lines = f.readlines()
except OSError:
    lines = []

for raw in lines:
    line = raw.split("#", 1)[0].strip()
    if not line or "=" not in line:
        continue
    key, val = line.split("=", 1)
    key = key.strip().lower()
    val = val.strip().lower()

    if key == "resolution":
        if val == "auto":
            width = height = 0
            continue
        m = re.fullmatch(r"(\d{2,4})\s*x\s*(\d{2,4})", val)
        if m:
            w, h = int(m.group(1)), int(m.group(2))
            if 640 <= w <= 1920 and 480 <= h <= 1200:
                width, height = w, h
    elif key == "text_scale":
        if val.isdigit():
            n = int(val)
            if 1 <= n <= 3:
                text_scale = n
    elif key == "cpushow":
        if val in ("1", "yes", "true", "on"):
            cpushow = 1
        elif val in ("0", "no", "false", "off"):
            cpushow = 0
    elif key == "hints":
        if val in ("1", "yes", "true", "on"):
            hints = 1
        elif val in ("0", "no", "false", "off"):
            hints = 0
    elif key == "start_color":
        if val in COLORS:
            start_color = COLORS[val]
        else:
            s = val[2:] if val.startswith("0x") else val
            if re.fullmatch(r"[0-9a-f]{6}", s):
                start_color = int(s, 16)

with open(asm_out, "w", encoding="ascii") as f:
    f.write("; Generated from boot.txt by tools/mkconfig.py\n")
    f.write(f"CFG_WIDTH equ {width}\n")
    f.write(f"CFG_HEIGHT equ {height}\n")

with open(h_out, "w", encoding="ascii") as f:
    f.write("// Generated from boot.txt by tools/mkconfig.py\n")
    f.write("#pragma once\n#include <stdint.h>\n")
    f.write(f"#define CFG_WIDTH {width}u\n")
    f.write(f"#define CFG_HEIGHT {height}u\n")
    f.write(f"#define CFG_TEXT_SCALE {text_scale}u\n")
    f.write(f"#define CFG_START_COLOR 0x{start_color:08X}u\n")
    f.write(f"#define CFG_CPUSHOW {cpushow}\n")
    f.write(f"#define CFG_HINTS {hints}\n")
