# CTRL+RF diagnostic bench firmware

The [firmware archive](../firmware) contains the original readbacks, earlier demo binaries and current DMA developer builds. The [streaming receiver guide](STREAMING.md) covers the experimental Manchester firmware, its separate images, memory usage and bench checks.

The scanner runs the bench from its touchscreen. The ST-LINK can stay on the externally powered tag during the RF tests. The scanner boots into its normal Home screen. Tap DEV in the upper right to open diagnostics. The original scanner and tag firmware are archived in originals. The [evidence register](evidence/INDEX.md) covers all 32 rows of the preliminary TIDR sheet.

The [TA demo guide](ta-checkoff/README.md) covers Search, Edit, ID, LOCATE and the button-controlled demo tags. The [printable measurement packet](ta-checkoff/TA-checkoff.pdf) uses the December 2 bench captures.

For exact SWD commands, firmware versions, and ID broadcast timing, see [Controlling the tag developer firmware](TAG-CONTROLS.md).

## Scanner touchscreen

Start with both scanner antennas connected as in the previous bench checks. The scanner boots with RF off. Each test starts at the selected channel, with a fresh 60-second wall-clock limit. A new selection ends the old test. STOP RF turns off the PA and PLL. A PLL lock failure also shuts down RF. The display labels FWD in raw detector ADC counts.

| Control | What to observe |
|---|---|
| PILOT SNR | The scanner sends CW at 20 dB attenuation. It displays a live combined-I/Q peak frequency and estimated tone-to-noise ratio in dB for the 1.9–2.25 kHz pilot band. SEEN starts at 15 dB. Record the result with tag mode pilot and again with quiet. This live estimator uses a shorter frequency grid and different noise bins than the class checkoff script. |
| READ ID | Keep scanner and tag orientation fixed. Set the tag to ID mode using the command below. A full slow diagnostic frame takes about 12–17 seconds. Allow up to 35 seconds to acquire sync and a complete frame. A successful decode shows LAST ID, CRC OK and a frame count. Photograph the scanner beside the tag status log. Change ID and repeat to exclude a hard-coded scanner display. The last successful ID remains visible after STOP. |
| AM | Runs 250 ms of square-wave AM once each second through the PE43711. The high carrier level uses 15 dB of attenuation. The low level uses 15 dB plus the selected depth. Between bursts the scanner sends CW at 20 dB attenuation. At 1 and 10 kHz, FWD HI and LO show raw detector readings averaged over 32 matched half-cycle pairs. |
| DEPTH | Selects 0, 3, 6, 12, or 16.75 dB of commanded amplitude separation, with RF off after each change. The default is 16.75 dB. At 0 dB both halves of the burst have the same level, and the between-burst level still differs. |
| RATE | Default 10 kHz. Cycles through 20, 50, 1 and 10 kHz with RF off after each change. At 10 kHz expect roughly 1,000 PB4 rising edges in each full 100 ms active window, fewer in partial windows, and a gap between bursts. Record a STOP baseline. |
| VDD / CW | Steady CW for a maximum of 60 seconds. With the tag on its external supply, read and compare VDD with a scope probe on C18. To demonstrate harvesting, disconnect external tag power and debugger and record the C18 cold-start waveform as the carrier turns on. Stop if it approaches 2.6 V. A live ADC measurement requires a running MCU and cannot capture pre-boot voltage or fast spikes. |
| CHANNEL | Cycles 915.00, 927.25 and 902.75 MHz with RF off after each change. Tap the desired test again to transmit. |
| STOP RF | Ends the active test. HOME also shuts down the PA and PLL and returns to normal scanner operation. |

## Tag-side measurement and logging

Run these commands in this folder with the probe on tag J1. Mode and ID changes are in RAM. The new demo images reset to listen mode with the assigned ID. The generic diagnostic image uses 101. An assigned 16-bit product ID is independent of the MCU's factory UID. This bench build accepts 0 through 65535 inclusive. Permanent provisioning and uniqueness across tags require a separate assignment scheme.

```powershell
python bench.py tag quiet --seconds 4 --label comparator-baseline
python bench.py tag quiet --seconds 12 --label downlink-am
python bench.py tag pilot --seconds 8 --label pilot
python bench.py tag id --id 101 --seconds 35 --label id-101
python bench.py tag id --id 65535 --seconds 35 --label id-65535
```

The tag's VREFINT ADC uses its individual factory calibration to estimate MCU VDDA in mV at about 10 samples/s. The log includes current, minimum and maximum sampled voltage since boot, ADC errors, the ST-LINK probe voltage, PB4 state, cumulative edges, and a 32-window history of rising edges. Tag revision 2 routes PB4 to TIM3_CH1 (AF2) so the timer counts asynchronously arriving rising edges in hardware. The ~12.8 kHz SysTick reads the accumulated timer count. Tag revision 1 sampled PB4 levels in software. Logs identify the revision in the version field. Each history window is about 100 ms (399,360 MCU clock cycles). A continuous 10, 20 or 50 kHz input should produce about 1,000, 2,000 or 5,000 edges per full window. [Hardware-counter verification](evidence/tag-v2-counter-verification.json) used an internal timer source; RF reception at these rates requires a separate test. Adjacent host polls overlap. Count windows once by their window index. A burst pattern matching the scanner's AM-on and AM-off timing is stronger evidence than a nonzero edge count alone. ST-LINK VTref senses the target and supplies no operating power.

The diagnostic tag uses PB3 to drive the RF switch. Pilot mode emits approximately 2.14 kHz. ID mode alternates the pilot and a roughly 3.2 kHz subcarrier. The high-tone duration encodes sync (640 ms), zero (160 ms) and one (320 ms), with 160 ms of low tone between symbols. It sends the ID and CRC-16/CCITT-FALSE, MSB first, repeatedly. The scanner accepts an ID only after a full CRC-valid frame. This bench encoding is specific to these two test images. Select ID mode on the tag and READ ID on the scanner independently. Successful bench downlink and ID uplink are separate measurements.

## Evidence and restoration

The folder evidence contains the archived checkoff traces, raw I/Q and SDR data, image captures, and an SHA-256 inventory for the original archive. New tag monitor sessions create timestamped JSONL logs. Use a descriptive label and save physical-screen photographs alongside those logs. A completed host test or an externally powered tag trace has its verification level listed in the register.

To restore, connect the ST-LINK to the externally powered target named by the command. The tool checks MCU family, capacity, physical UID and saved backup hash, programs the saved original, then verifies the full program-flash readback.

```powershell
python bench.py scanner restore
python bench.py tag restore
```

To rebuild both diagnostic images on this laptop, run `python -X utf8 build.py`. Place both branch checkouts side by side as STM32 and Tag, or set CTRLF_TAG_REPO to the Tag checkout. The build reads scanner sources from this checkout and tag sources from Tag/Src. It uses the installed Windows GNU Arm toolchain and STM32Cube CMake/Ninja. The tested binaries and matching ELF symbol files are in images. Original per-board flash dumps are in originals. The host regression in tests/verify_link.c uses the headers in ../Core/Src/app.
