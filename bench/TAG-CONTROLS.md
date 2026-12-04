# Controlling the tag developer firmware

## Reproduce the 29162 broadcast

1. Power the tag from its usual external supply. Connect the STLINK-V3MINIE to USB and the TC2030 to tag J1. Leave the scanner powered with its antennas connected. The debugger reads target voltage through VTref.
2. Open PowerShell in the scanner repository's `bench` folder. On the bench laptop, use the commands below. The first reads the tag. The second writes the 16-bit ID into RAM, selects ID broadcast, and logs the tag for 30 seconds.

   ```powershell
   cd "$env:USERPROFILE\OneDrive\Documents\Purdue\Senior-Design\code\STM32\bench"
   python bench.py tag monitor
   python bench.py tag id --id 29162 --seconds 30 --label id-29162
   ```

3. In the tag output, look for `mode: 2`, `active_id: 29162`, and an increasing `tx_frames`. A running frame finishes with its existing ID before the next one picks up a change. On the scanner, tap **DEV → READ ID**. Allow up to 35 seconds for sync and a complete frame. **LAST ID 29162 · CRC OK** confirms reception by the scanner. The tag continues broadcasting after the logger exits. [Tag-side readback from the programmed board](evidence/tag-29162-20261203-213513/broadcast.jsonl)

## Choose an image

| Image | Startup and controls |
|---|---|
| [tag-diag-v2.bin](images/tag-diag-v2.bin) | The December 2 developer firmware used for the blind 29162 trial. Reset selects pilot and restores ID 101. Use SWD to select ID broadcast. |
| [tag-diag.bin](images/tag-diag.bin) | Current generic developer firmware, revision 3. Reset selects quiet/listen and restores ID 101. SW1 cycles listen → ID → pilot → listen. |
| [Named tag images](images) | Kathleen 2026, Allan 6769, Ava 420, Max 1111. Each resets to listen with its compiled ID. The same SWD commands work on these images. Changing the transmitted ID in RAM leaves the listen-mode address at its compiled value. |

To load a different image, connect STM32CubeProgrammer to the powered STM32U031 over **ST-LINK → SWD**. Use hot plug for a running tag. In **Erasing & Programming**, select the desired tag binary, set the start address to `0x08000000`, enable verification, program and reset. See the [bench backup and restore guide](README.md#evidence-and-restoration) for the archived boards. Mode and ID commands only write RAM.

## Change mode or read status

| PowerShell command from the bench folder | Result |
|---|---|
| `python bench.py tag quiet` | PB3 stays low. Revision 3 also listens for its compiled ID on the comparator and flashes three times on a valid addressed frame. |
| `python bench.py tag pilot` | Repeating ~2.14 kHz pilot. Revision 3 blinks the LED. |
| `python bench.py tag id --id 29162` | Repeated ID and CRC frames. Valid IDs are 0 through 65535 inclusive. Revision 3 lights the LED continuously. |
| `python bench.py tag monitor --seconds 30 --label demo` | Read-only SWD snapshots and a timestamped JSONL file in `evidence/`. Observe `version`, `mode`, `requested_id`, `active_id` and `tx_frames`. Revision 3 also reports `rx_frames`, `rx_matches` and `last_rx_id`. |

On another Windows laptop, install Python 3, STM32CubeProgrammer and the GNU Arm toolchain. Keep the repository's `images` directory with its ELF files. If the executables are installed elsewhere, set the two environment variables to their full paths before running the commands. These examples assume standard standalone CubeProgrammer and an Arm toolchain on PATH.

```powershell
$env:CTRLF_PROGRAMMER = "C:\Program Files\STMicroelectronics\STM32Cube\STM32CubeProgrammer\bin\STM32_Programmer_CLI.exe"
$env:CTRLF_ARM_NM = (Get-Command arm-none-eabi-nm.exe).Source
python bench.py tag monitor
```

If the probe reports 0.00 V, check the external tag supply, connector seating and orientation. If the tag reports advancing frames but the scanner is waiting, use DEV → READ ID for an arbitrary ID. Search → ID requires the selected inventory item's ID to match.

## ID broadcast timing

Both developer revisions use the nominal 4 MHz tag clock, a 312-cycle SysTick, and 2048 ticks per timing unit (159.744 ms). The backscatter subcarriers are nominally 2.137 and 3.205 kHz. One sync uses four high-tone units and one low-tone unit. Each zero then uses one high and one low unit (319.488 ms), and each one uses two high and one low unit (479.232 ms). The 16 ID bits and 16 CRC bits are sent MSB first. Clock tolerance changes the actual durations.

For ID 29162 (`0x71EA`), CRC-16/CCITT-FALSE is `0x7A03`. The 32-bit word contains 16 ones and 16 zeros. With sync, one frame takes 85 units or 13.57824 seconds. That gives **2.36 ID-plus-CRC bits/s** or **1.18 useful ID bits/s** averaged over a full frame. Other IDs can take a different time. The scanner's 10 kHz addressed AM downlink uses a separate encoding.
