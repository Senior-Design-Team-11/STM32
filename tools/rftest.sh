#!/usr/bin/env bash
# RF bring-up from the laptop over SWD (ST-LINK + Tag-Connect). See Core/Inc/app/rf_test.h.
# Connects in HOTPLUG mode: the board keeps running, nothing is reset or halted.
#
#   tools/rftest.sh status             show PLL / amplifier / attenuator / FWD_DET
#   tools/rftest.sh pll-on [MHz]       power up the synthesizer and lock (default 915)
#   tools/rftest.sh freq MHz           retune (PLL must be on), e.g. 902.75
#   tools/rftest.sh tx-on [dB]         amplifier on, attenuator at dB (default 31.75 = lowest power)
#   tools/rftest.sh atten dB           change attenuation, 0.25 dB steps
#   tools/rftest.sh tx-off             amplifier off (PLL stays locked)
#   tools/rftest.sh capture [N] [file] record N x 10 ms of raw I/Q (default 4, max 6) and
#                                      dump it to file (default capture.bin)
#   tools/rftest.sh sweep [file] [hops] ranging sweep: hop across the band, one short block
#                                      per channel (default sweep.bin, 20 hops over 902.75..927.25 MHz)
#   tools/rftest.sh locate [MHz]       live direction finding (PLL + amplifier on): sweep the
#                                      scanner slowly left/right past the tag, watch the arrow.
#                                      With MHz (e.g. 915): that frequency only (receiver debugging)
#   tools/rftest.sh locate-dump [file] stop it and save the log (default locate.bin)
#   tools/rftest.sh off                everything off (amplifier, then PLL)
#
# After a capture:  build/host-tests/ctrlf_replay capture.bin
#                   python3 tools/plot_capture.py capture.bin
#
# The firmware never lets attenuation go below its safety minimum (shown by `status`)
# while the amplifier is on, and turns the amplifier off by itself after 2 minutes.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ELF="${RFTEST_ELF:-$ROOT/build/Debug/SeniorDesign.elf}"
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

BASE_HEX="$("$NM" "$ELF" | awk '$3 == "g_rftest" {print $1}')"
[[ -n "$BASE_HEX" ]] || { echo "g_rftest not in $ELF (firmware without RfTest?)" >&2; exit 1; }
BASE=$((16#$BASE_HEX))

addr() { printf '0x%08X' $((BASE + $1)); }

# One SWD session running the given programmer operations. The Tag-Connect link is
# flaky, so retry a few times when the connection itself fails (that happens before any
# operation runs, so retrying never repeats a write).
swd() {
    local out try
    for try in 1 2 3 4 5; do
        out="$("$PROG" -c port=SWD mode=HOTPLUG freq=4000 "$@" 2>&1 | sed 's/\x1b\[[0-9;]*m//g')" || true
        if ! echo "$out" | grep -qE "No STM32 target found|Unable to get core ID|DEV_USB_COMM_ERR|DEV_CONNECT_ERR|No ST-LINK"; then
            echo "$out"
            return 0
        fi
        sleep 0.5
    done
    echo "$out" | grep -iE "error|voltage" | tail -3 >&2
    echo "Could not connect over SWD after 5 tries (Tag-Connect seated? ST-LINK stuck -> replug it)" >&2
    exit 1
}

# Parse the first 24-word memory dump in $1 into W[0..23].
parse_box() {
    W=()
    while read -r line; do
        # lines look like: 0x20000660 : 52465453 00000001 00000000 00000000
        for v in $(echo "$line" | sed -E 's/^0x[0-9A-Fa-f]+ *: *//'); do W+=($((16#$v))); done
    done < <(echo "$1" | grep -E '^0x[0-9A-Fa-f]+ *:' | head -6)
    [[ ${#W[@]} -ge 24 ]] || { echo "Unexpected read output:" >&2; echo "$1" | tail -8 >&2; exit 1; }
}

read_box() { parse_box "$(swd -r32 "$(addr 0)" 96)"; }

signed() { local v=$1; (( v >= 2147483648 )) && v=$((v - 4294967296)); echo "$v"; }

result_text() {
    case "$1" in
        0) echo "OK" ;;
        -1) echo "unknown command" ;;
        -2) echo "bad argument" ;;
        -3) echo "PLL programmed but did NOT lock (no PLL_LOCK). Check the 40 MHz reference, 3V3_PLL, D24" ;;
        -4) echo "PLL is off: run pll-on first" ;;
        -5) echo "refused: PLL not locked, amplifier stays off" ;;
        -6) echo "SPI3 write failed" ;;
        -7) echo "not implemented yet" ;;
        -8) echo "AD7380 ADC didn't answer (CONFIGURATION2 readback 0x$(printf %04X "${W[16]}"), expected 0x?100). RF board powered? J3 ribbon in?" ;;
        -9) echo "capture buffer full" ;;
        -10) echo "amplifier is off: run tx-on first" ;;
        *) echo "error $1" ;;
    esac
}

print_status() {   # optional: heartbeat from an earlier read, to check the loop is alive
    local prev_hb=${1:-}
    read_box
    if (( W[0] != 0x52465453 )); then
        echo "Mailbox not initialised (magic 0x$(printf %08X "${W[0]}")). Is the new firmware flashed?" >&2; exit 1
    fi
    local st=${W[7]}
    printf 'PLL        : %s%s\n' "$( (( st & 1 )) && echo "powered" || echo "off")" \
        "$( (( st & 2 )) && printf ', LOCKED at %d.%03d MHz' $((W[8] / 1000)) $((W[8] % 1000)) || { (( st & 1 )) && echo ", NOT locked"; } || true)"
    printf 'Amplifier  : %s\n' "$( (( st & 4 )) && printf 'ON (auto-off in %d s)' $((W[11] / 1000)) || echo "off")"
    (( st & 8 )) && echo "             (was turned off by the safety timer or loss of lock)"
    printf 'Attenuator : %d.%02d dB  (minimum while transmitting: %d.%02d dB)\n' \
        $((W[9] / 4)) $((W[9] % 4 * 25)) $((W[13] / 4)) $((W[13] % 4 * 25))
    printf 'FWD_DET    : %d / 4095 raw (%.3f V)\n' "${W[10]}" "$(echo "${W[10]} * 3.3 / 4095" | bc -l)"
    if (( W[14] > 0 )); then
        printf 'Capture    : %d records, %d bytes, %d late samples%s\n' "${W[14]}" "${W[17]}" "${W[15]}" \
            "$( (( W[15] > 0 )) && echo "  <- sample timing NOT clean" || echo "")"
        (( W[18] > 0 )) && printf 'ADC timing : %d ns per sample (budget 3000 ns at 333 kS/s)\n' "${W[18]}"
    fi
    if (( (W[19] & 0xFF) != 0 )); then
        local ph=$(( (W[19] >> 16) & 0xFFFF )); (( ph >= 32768 )) && ph=$((ph - 65536))
        local names=("off" "searching for the tag's tone" "tracking (sweep left/right past the tag)" "BEARING FOUND")
        local b; b=$(signed "${W[22]}")
        printf 'Locate     : %s; %d readings; heading %s deg; bearing %s; strength %s mV; phase %d deg\n' "${names[W[19] & 0xFF]}" "${W[20]}" \
            "$(echo "$(signed "${W[21]}") / 100" | bc -l | xargs printf '%.1f')" \
            "$( (( b >= 0 )) && echo "$b / 100" | bc -l | xargs printf '%.1f deg' || echo -)" \
            "$(echo "${W[23]} / 1000" | bc -l | xargs printf '%.2f')" "$ph"
    fi
    printf 'Last cmd   : %d -> %s  (%d commands so far)\n' "${W[6]}" "$(result_text "$(signed "${W[5]}")")" "${W[4]}"
    if [[ -n "$prev_hb" ]] && (( W[12] == prev_hb )); then
        echo "WARNING: heartbeat isn't changing, so the main loop isn't running."
        echo "         (Stuck in Error_Handler? e.g. touch controller missing -> Scanner_Init failed.)"
    fi
}

send() {   # cmd arg
    # One session: read the mailbox, then write arg, then cmd (the firmware acts on cmd != 0).
    parse_box "$(swd -r32 "$(addr 0)" 96 -w32 "$(addr 12)" "$(printf '0x%08X' "$2")" \
                                         -w32 "$(addr 8)" "$(printf '0x%08X' "$1")")"
    local count=${W[4]} hb=${W[12]}
    for _ in $(seq 1 20); do
        sleep 0.2
        read_box
        if (( W[2] == 0 && W[4] != count )); then
            echo "-> $(result_text "$(signed "${W[5]}")")"
            print_status "$hb"
            return
        fi
    done
    echo "Firmware didn't pick up the command (main loop not running?)" >&2
    exit 1
}

mhz_to_khz() { echo "$1" | awk '{ printf "%d", $1 * 1000 + 0.5 }'; }
db_to_qdb() { echo "$1" | awk '{ q = int($1 * 4 + 0.5); if (q < 0 || q > 127) exit 1; print q }' || {
    echo "attenuation must be 0 .. 31.75 dB" >&2; exit 1; }; }

case "${1:-status}" in
    status)  read_box; print_status "${W[12]}" ;;
    pll-on)  send 1 "$(mhz_to_khz "${2:-915}")" ;;
    freq)    [[ $# -ge 2 ]] || { echo "usage: $0 freq MHz" >&2; exit 1; }; send 6 "$(mhz_to_khz "$2")" ;;
    tx-on)   send 3 "$(db_to_qdb "${2:-31.75}")" ;;
    atten)   [[ $# -ge 2 ]] || { echo "usage: $0 atten dB" >&2; exit 1; }; send 5 "$(db_to_qdb "$2")" ;;
    tx-off)  send 4 0 ;;
    pll-off) send 2 0 ;;
    capture|sweep)
        if [[ "$1" == capture ]]; then send 7 "${2:-4}"; OUT="${3:-capture.bin}"
        else send 8 "${3:-0}"; OUT="${2:-sweep.bin}"; fi
        read_box
        if (( W[5] == 0 )); then
            for try in 1 2 3 4 5; do
                "$ROOT/tools/capture_dump.sh" "$OUT" "$ELF" && break
                echo "(dump failed, retrying)"; sleep 0.5
            done
            echo "Next: build/host-tests/ctrlf_replay $OUT   and   python3 tools/plot_capture.py $OUT"
        fi ;;
    off)     send 99 0 ;;
    locate)  send 9 "$( [[ -n "${2:-}" ]] && mhz_to_khz "$2" || echo 0)" ;;
    locate-dump)
        send 10 0
        read -r CADDR CSIZE _ < <("$NM" -S "$ELF" | awk '$4 == "g_ctrlf_capture" {print $1, $2}')
        swd -u "0x$CADDR" "$((16#$CSIZE))" "${2:-locate.bin}" >/dev/null
        echo "Saved ${2:-locate.bin}" ;;
    *) sed -n '2,25p' "$0"; exit 1 ;;
esac
