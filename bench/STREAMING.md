# Streaming receiver and Manchester uplink

The five images for the current TA demo are in [images](images). The experimental builds are in [streaming-images](streaming-images). The original scanner understands the original pulse-width uplink. The experimental scanner has decoders for both formats. The experimental tags use Manchester in solid-LED ID mode. The button order is receive → ID → pilot → receive; blinking still indicates the continuous pilot. The 10 kHz addressed downlink uses its existing format.

## Data path

The STM32F746 uses its single Cortex-M7 for decoding and the UI. TIM2 drives ADC chip select on PA15 at 333,333 I/Q pairs/s. Two compare events send 16-bit NOPs to SPI2 via DMA, while a third DMA stream receives both ADC words into a circular buffer. The RX callback publishes a sequence number every 2,048 pairs (6.144 ms). The foreground takes a decimated snapshot, verifies that DMA still owns the opposite half, then processes the snapshot. A skipped or overwritten half resets frame synchronization. Faults and timeouts stop the stream and RF.

The fast decoder compares the two backscatter tones using overlapping 3.072 ms Hann windows, advancing every 1.536 ms. LOCATE and the legacy ID decoder use 12.288 ms windows. Touch polling runs every 10 ms while acquisition continues independently. The foreground also services new ADC data during long display writes.

An experimental tag sends eight alternating training chips, a five-high/three-low delimiter and 32 Manchester-coded bits (16-bit ID, then CRC-16/CCITT, MSB first). Each chip lasts 128 tag ticks, nominally 9.984 ms. This gives 50.08 coded data bits/s, one 798.72 ms frame and 20.03 ID payload bits/s including overhead. Entering ID mode midway through a frame can require the next complete frame. The scanner also recognizes a 20 ms chip for 25 bit/s receiver testing.

## Build and memory

The packaged tag images use [Tag commit fb1bc70](https://github.com/Senior-Design-Team-11/Tag/commit/fb1bc700d18ebe757be92a1a5960ae950a560fc4). Build from matching streaming-id scanner and tag checkouts with `python bench/build.py` in the scanner repository. It writes the new scanner, the four individually labeled tags and a generic diagnostic tag to streaming-images. The packaged scanner uses integer display formatting and omits the floating-point printf library. The regular CMake default keeps float formatting for standalone IMU console tests.

| Scanner release build | Demo | Streaming |
|---|---:|---:|
| Linked RAM, including fixed-address gaps and minimum heap/stack reservation | 309,984 B | 266,752 B |
| Remaining above the linker reservation (320 KiB total) | 17,696 B | 60,928 B |
| Flash | 93,572 B | 92,300 B |

RF capture, legacy localization and streaming reuse one 20,000-byte sample buffer. The linker places that buffer and short-window workspaces in SRAM1 between the fixed SWD capture and mailbox addresses. The linked margin is a memory budget; runtime stack high-water still needs a board measurement. Each named tag binary grew from 2,336 to 2,344 bytes.

## Verification

Native tests feed synthetic raw I/Q with independent channel offsets and noise through decimation, tone estimation, timing recovery and CRC. They cover four assigned IDs, the 0 and 65535 endpoints, ID 29162, repeated frames, ±1% relative clock drift at 50 bit/s, 25 bit/s reception, timestamp wrap, signal dropout, bad CRC and the legacy 29162 waveform. Tag-side tests check each assigned image's chip ordering plus the button, LED, addressed downlink and quiet acknowledgement behavior. For a native C11 compiler, build the scanner tests with Core/Src/app on the include path and link libm where required. Build Tag/tests/tag_modes.c with Tag/tests/mock on the include path and set TAG_ID per image.

Replaying the four saved returned-tag records at 915 MHz and 20 dB attenuation yielded 14.67–17.43 dB pilot SNR in the production long-window estimator. Three of four crossed the existing 15 dB LOCATE threshold. The four matching unpowered-away records yielded −0.37 to 3.38 dB. These are offline replays of the [December 2 captures](evidence/tidr-checkoff-20261202-222205), not a new board checkoff.

## Developer screen

Tap DEV on Home. CW enables a steady carrier. AM sends repeated bursts using the selected rate and depth. TX POWER starts at the maximum 31.75 dB commanded attenuation and saves its first forward-detector reading as the reference. STEP ATTEN cycles 30, 25, 20, 15 and 31.75 dB. The screen estimates relative output change from the detector voltage. The LT5538 typical slope used here is 19 mV/dB at 880 MHz. Absolute output calibration at the assembled scanner SMA remains open. [LT5538 data sheet](https://www.analog.com/media/en/technical-documentation/data-sheets/5538f.pdf)

I/Q enables the receiver LO and ADC with the PA off. It displays simultaneous signed baseband traces, individual means and peak-to-peak counts over 3.072 ms. The traces share one vertical scale and are centered individually for visibility. RX: CW / EXT selects the illumination source for the developer ID and pilot receivers. EXT leaves the PA off for a conducted external input. Search uses scanner CW. For the high-power manual ID test, select 915 MHz and RX: CW, put the tag in solid-LED ID mode, then tap READ ID. This commands 2.25 dB pre-PA attenuation for a nominal +30 dBm (1 W) at the TX SMA. Actual output can exceed 1 W because the TX connector power is uncalibrated. BACK / STOP ends the transmission. READ ID shows a CRC-valid 16-bit number, its name from the editable library when present, and the frame count. PILOT SNR reports pilot frequency and tone-to-noise ratio. IMU ARROW latches the current heading with RF off and redraws a world-fixed arrow as the scanner rotates. BACK / STOP returns to the menu. HOME ends the session.

LOCATE displays an estimated distance in whole centimeters alongside pilot level and change from the initial reference. Each 1.5-second window averages linear pilot power. At least half of the observed windows must confirm the pilot before a number appears. The screen shows `EST -- cm` while acquiring or after losing it. Tapping LOCATE for a selected tag starts 915 MHz CW with 5.25 dB pre-PA attenuation (estimated +27 dBm conducted into 50 ohms). This manual setting has no absolute power calibration. CANCEL stops transmission, and the LOCATE session expires after 60 seconds. DEV PILOT uses 15 dB pre-PA attenuation. LOCATE subtracts the nominal 14.75 dB drive increase when applying the original 20 dB attenuation distance calibration. The dBFS readout still shows the measured level. At the calibration power the backscatter model is `distance_cm = 15 * 10^((-76.7 - level_dbfs) / 40)`. The reference is the median equivalent 15 cm level across the four locked stops in the [Kathleen bench sweep](evidence/kathleen-distance-dec04/README.md), using an assumed inverse fourth-power relationship. All tags use this initial calibration. Reflections and tag orientation can reverse the ordering by distance. The actual 45 cm stop gives an estimate of about 21 cm with this model.

## First board run

1. With the experimental scanner and a previous tag, select the matching ID and confirm TAG DETECTED. Use LOCATE with the tag in pilot mode for the weak-signal comparison.
2. Put a Manchester tag in solid-LED mode. In DEV → READ ID, confirm that the displayed ID matches, CRC OK appears and the frame count advances approximately once every 0.8 s. In Search, select the matching ID and a different ID in successive runs.
3. With the ST-LINK on the experimental scanner, run `python bench/bench.py scanner monitor --streaming --seconds 60`. Exercise touchscreen updates while receiving. Compare the change in fast_frames and dma_faults, and check missed_halves and max_service_cycles. A half-buffer lasts 1,327,104 cycles at 216 MHz. Aim for zero skipped halves and DMA faults with service time comfortably inside that budget. The JSONL output is written to bench/evidence. With the prior scanner, omit --streaming.
4. Scope PA15 (ADC_CS) and SPI2 SCLK together. Confirm a 3 µs period, about 2.5 µs CS low and two groups of 16 clocks per conversion. Receiver processing timing has been measured on the assembled scanner. Scope verification of individual edges and physical tag link sensitivity remain open. [December 3 conducted bench results](evidence/conducted-vna-dec03/README.md)
