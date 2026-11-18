#!/usr/bin/env bash
# Read the firmware's RAM capture buffer (g_ctrlf_capture) over SWD into a file.
#
#   tools/capture_dump.sh                 -> capture.bin, using build/Debug/SeniorDesign.elf
#   tools/capture_dump.sh my_run.bin      -> my_run.bin
#   tools/capture_dump.sh out.bin path/to/firmware.elf
#
# Connects in HOTPLUG mode: the board keeps running (no reset), so call it
# after the firmware has called CaptureRam_Finish(). Works with the Nucleo's
# built-in ST-LINK or a Tag-Connect cable on the scanner PCB.
# Then:  build/host-tests/ctrlf_replay capture.bin
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
OUT="${1:-capture.bin}"
ELF="${2:-$ROOT/build/Debug/SeniorDesign.elf}"
BUNDLES="$HOME/Library/Application Support/stm32cube/bundles"

NM="$(command -v arm-none-eabi-nm || true)"
if [[ -z "$NM" ]]; then
    for c in "$BUNDLES"/gnu-tools-for-stm32/*/bin/arm-none-eabi-nm; do [[ -x "$c" ]] && NM="$c"; done
fi
PROG="$(command -v STM32_Programmer_CLI || true)"
if [[ -z "$PROG" ]]; then
    for c in "$BUNDLES"/programmer/*/bin/STM32_Programmer_CLI; do [[ -x "$c" ]] && PROG="$c"; done
fi
[[ -n "$NM" ]]   || { echo "arm-none-eabi-nm not found" >&2; exit 1; }
[[ -n "$PROG" ]] || { echo "STM32_Programmer_CLI not found" >&2; exit 1; }
[[ -f "$ELF" ]]  || { echo "$ELF not found: build the firmware first" >&2; exit 1; }

# address and size of the buffer, from the symbol table
read -r ADDR SIZE _ < <("$NM" -S "$ELF" | awk '$4 == "g_ctrlf_capture" {print $1, $2}') || true
if [[ -z "${ADDR:-}" ]]; then
    echo "g_ctrlf_capture not in $ELF. The linker drops it unless the firmware calls" >&2
    echo "CaptureRam_Begin()/Add() somewhere (see Core/Inc/drivers/capture_ram.h)." >&2
    exit 1
fi
echo "g_ctrlf_capture at 0x$ADDR, $((16#$SIZE)) bytes -> $OUT"
"$PROG" -c port=SWD mode=HOTPLUG -u "0x$ADDR" "$((16#$SIZE))" "$OUT"
