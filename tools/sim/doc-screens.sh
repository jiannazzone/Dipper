#!/bin/sh
# Copies the simulator's frames used by doc/manual.md into doc/screens,
# shrunk to a 64-colour palette. Run make sim first, then this.
#
# GPL v3 or later, same as NanoVNA-D.
cd "$(dirname "$0")/../.." || exit 1
mkdir -p doc/screens
python3 - <<'PY'
from PIL import Image
frames = """
90-first-boot-welcome        first-boot-welcome
95-generator-chip            first-boot-chip
96-generator-check-si5351    first-boot-chip-check
97-first-boot-calibrate-offer first-boot-calibrate
60-menu                      menu
20-groups                    band-groups
23-hf-bands                  band-hf
01-dipole-20m                swr-20m
02-marker-jog                swr-marker
09-no-cal-6m                 swr-no-cal
130-cal-hub                  cal-hub
40-cal-open                  cal-open
43-cal-wrong-open-not-short  cal-wrong-part
46-cal-done-20m              cal-done
134-pass-every-band          cal-every-band
121-tune-at-the-dip          tune
67-scan-prompt               scan-prompt
64-scan-done                 scan
80-settings                  settings
100-help-main                help
82-main-daylight             theme-daylight
85-main-night-red            theme-night-red
"""
for line in frames.split("\n"):
    if not line.strip():
        continue
    src, dst = line.split()
    im = Image.open(f"build/sim/{src}.png").convert("RGB").quantize(64)
    im.save(f"doc/screens/{dst}.png", optimize=True)
PY
