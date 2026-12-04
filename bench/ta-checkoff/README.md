# TA checkoff and demo firmware

## Measurements to present

[Open the six-page measurement packet](TA-checkoff.pdf). These are December 2 measurements of the assembled scanner and externally powered tag. The [TIDR register](../evidence/INDEX.md) tracks the full signature sheet. Staff retain the checkoff decision.

| Page | Row | What to show |
|---:|---|---|
| 1–2 | 2.1 | RTL-SDR carrier peaks at the three requested frequencies and their separation from the RF-off baseline. Page 2 plots Hann-windowed spectra of raw CU8 samples. |
| 3 | 2.4 | I and Q digitized at each of the three RF settings. Each trace shows the first millisecond of the first record. The plotting script validates the CRC of all four records per file. Vertical scales vary by panel. |
| 4 | 2.3 | The measured 1 and 10 kHz envelopes and sidebands while the scanner switched its attenuator. |
| 5 | 2.3, 2.5 | The onboard forward detector follows the commanded AM depth. These are ADC counts; absolute dBm calibration remains open. |
| 6 | 1.3 | Completed transmit frames during the blind ID 29162 trial. The scanner screen reading came from the operator. The graph shows the independent tag-side record. |

The [raw SDR and board captures](../evidence/tidr-checkoff-20261202-222205), [AM waveforms](../evidence/sdr-bursts-20261202-220203) and [tag log](../evidence/blind-id-transmit-225636.jsonl) accompany the packet. Run `python plot.py` in this folder with NumPy, Matplotlib and the Git LFS captures present to regenerate it.

## Load the matching images

Use [scanner-diag.bin](../images/scanner-diag.bin) on the STM32F746 scanner. For each STM32U031 tag, select its assigned binary below in STM32CubeProgrammer, use flash address `0x08000000`, verify and reset. The tag needs its own power when using the ST-LINK. The firmware boots with its assigned ID on each power cycle.

| Tag | Category | Tag firmware |
|---|---|---|
| Kathleen | CMPE | [2026](../images/Kathleen-2026.bin) |
| Allan | EE | [6769](../images/Allan-6769.bin) |
| Ava | EE | [420](../images/Ava-420.bin) |
| Max | EE | [1111](../images/Max-1111.bin) |

KEYS (101, PERSONAL) remains the first inventory item. The search matches names case-insensitively and accepts a complete numeric tag ID. Typing K offers KEYS and Kathleen. View or Edit → item → ID / LOCATE reaches the same controls. Editing the inventory changes the scanner's local association in RAM. The physical tag retains the ID compiled into its image.

## Demonstrate one tag at a time

1. **Listen, LED off.** Leave the tag in its power-up state. Select its item and tap ID. The scanner sends that item's address and CRC over 10 kHz attenuator AM at 915 MHz, then listens for an uplink. A listening tag that receives its own valid address flashes its LED three times and stays quiet. A different selected ID should produce no flashes. Tap ID again to repeat. Receiving the downlink alone leaves the scanner waiting for an uplink.
2. **Identify, LED solid.** Press SW1 once from listen. The tag repeats its ID by backscatter. Tap ID for the selected item and allow up to 35 seconds for frame synchronization. TAG DETECTED requires a complete CRC-valid uplink with the selected ID. Repeat with a wrong selection as a control.
3. **Locate, LED blinking.** Press SW1 again, select LOCATE, and slowly sweep the scanner across different headings. The receiver uses the 2 kHz pilot strength and the IMU headings to estimate bearing. The existing smoothed, buffered arrow appears when there is enough angular coverage and signal contrast. Pilot RSSI is averaged in linear power over 1.5-second windows and displayed in dBFS relative to the ADC. The pilot is shared by all four tags; only the intended target should be in pilot mode.
4. **Loss and cancellation.** Press SW1 again to return to listen. Check that a previously detected pilot produces TAG LOST and the reposition prompt. CANCEL returns Home and shuts down RF. Each search run also has a 60-second RF cutoff. One ID detection or valid pilot bearing increments the item's times-located field once per selection.

The new images were built and the decoder, button bounce/hold, LED states, wrong-address rejection and touchscreen navigation were exercised on the host. The December 2 measurements predate these images. Record the addressed LED response, selected-ID result, pilot strength, bearing and loss against the physical boards before signing the corresponding rows. For direction requirements, score five trials with known tag positions, including scanner turns, and record the outcome against the three-of-five threshold.

[Addressed-downlink software loopback](address-loopback-host-test.txt) · [Button and LED regression](tag-host-test.txt) · [ID uplink decoder regression](scanner-decoder-host-test.txt)
