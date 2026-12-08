#!/usr/bin/env bash
#
# Check a Dipper build: fail on compiler warnings in our own code, and print
# flash and RAM use as Markdown (CI appends it to the job summary).
#
# usage: tools/ci-check.sh build.log [build/Dipper-H.elf]
#
# Allowed warnings (not ours, or not fixable here):
#  - anything in ChibiOS/ (vendored RTOS and CMSIS headers)
#  - ld: "has a LOAD segment with RWX permissions" (ChibiOS's linker script)
#
# GPL v3 or later, same as the rest of Dipper.

set -euo pipefail

log=${1:?usage: $0 build.log [elf]}
elf=${2:-build/Dipper-H.elf}
bin=${elf%.elf}.bin
ld=NANOVNA_STM32_F072/STM32F072xB.ld
prefix=${CROSS_PREFIX:-arm-none-eabi-}

status=0

# --- Warnings -----------------------------------------------------------------
warnings=$(grep -E 'warning:' "$log" \
  | grep -vE '^ChibiOS/' \
  | grep -vE 'LOAD segment with RWX permissions' \
  | sort -u || true)

if [ -n "$warnings" ]; then
  echo "::error::Build has compiler warnings in Dipper's own code" >&2
  echo "$warnings" >&2
  status=1
fi

# --- Sizes --------------------------------------------------------------------
read -r text data bss _ < <("${prefix}size" "$elf" | awk 'NR==2')

# Free RAM: ChibiOS's .heap takes whatever RAM is left after .data, .bss and
# the stacks, so its size is the free RAM (size's bss count includes it).
heap_hex=$("${prefix}objdump" -h "$elf" | awk '$2==".heap" {print $3}')
heap=$(( 16#${heap_hex:?no .heap section in $elf} ))

image=$(wc -c < "$bin" | tr -d ' ')

# Code area: flash0's length in the linker script, e.g. "len = 106k"
code_k=$(awk '/^[[:space:]]*flash0[[:space:]]*:/ {for (i=1;i<=NF;i++) if ($i ~ /^[0-9]+k,?$/) {gsub(/[k,]/,"",$i); print $i}}' "$ld")
code=$(( code_k * 1024 ))
free_flash=$(( code - image ))

ram=$(( 16 * 1024 ))
used_ram=$(( ram - heap ))

pct() { awk -v a="$1" -v b="$2" 'BEGIN {printf "%.1f", 100*a/b}'; }

cat <<EOF
## Dipper-H build

| | Bytes | |
|---|---:|---|
| Firmware image | $image | $(pct "$image" "$code") % of the ${code_k} KB code area |
| Free code flash | $free_flash | |
| RAM used | $used_ram | $(pct "$used_ram" "$ram") % of 16 KB |
| Free RAM (\`.heap\`) | $heap | |

\`arm-none-eabi-size\`: text $text, data $data, bss $bss (bss includes \`.heap\`).

Toolchain: $("${prefix}gcc" --version | head -1)
EOF

if [ "$status" -ne 0 ]; then
  echo
  echo "### Warnings"
  echo
  echo '```'
  echo "$warnings"
  echo '```'
fi

exit "$status"
