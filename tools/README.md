# Capture and replay tools

Get raw I/Q samples off the board, run the scanner's real DSP code on them on
the laptop, and plot them. Built by `tests/run_tests.sh` into `build/host-tests/`.

The scanner PCB has **no UART or USB data path** (PD8/PD9 and PA11/PA12 are
unconnected). Captures go into a RAM buffer and are read out over **SWD**:
the Tag-Connect cable on the scanner PCB, or the ST-LINK on the Nucleo.

## The flow

```
firmware                      laptop
--------                      ------
CaptureRam_Begin()
CaptureRam_Add(rec, iq) ...   tools/capture_dump.sh capture.bin        (SWD read)
CaptureRam_Finish()           build/host-tests/ctrlf_replay capture.bin (DSP)
                              python3 tools/plot_capture.py capture.bin (plots)
```

## Tools

| Tool | What it does |
|---|---|
| `tools/capture_dump.sh [out.bin] [elf]` | Finds `g_ctrlf_capture` in the .elf and reads it over SWD (HOTPLUG: no reset). |
| `ctrlf_replay cap.bin` | Runs Stages 4–7 on a capture: per-channel tone SNR, phase, amplitude, weight, then a range per sweep. |
| `ctrlf_replay cap.bin --list` | Lists records and checks every CRC. |
| `ctrlf_replay cap.bin --csv out.csv` | Also writes per-channel results (for plotting / spreadsheets). |
| `ctrlf_replay cap.bin --cal-ns 50` | Subtracts the scanner's internal delay (ranging calibration). |
| `ctrlf_simcap out.bin --range 3 --noise 1e-3 --clock -0.02 --sweeps 2` | Writes a **simulated** capture in the same format, so every tool can be tried without hardware. |
| `python3 tools/plot_capture.py cap.bin [--record N] [--csv out.csv] [--save x.png]` | Raw I/Q vs. time, spectrum around the tone, phase vs. frequency per sweep. Needs `python3 -m pip install numpy matplotlib`. |

Try it now:

```sh
tests/run_tests.sh                                  # builds the tools too
cd build/host-tests
./ctrlf_simcap demo.bin --range 4 --noise 2e-3
./ctrlf_replay demo.bin --cal-ns 50 --csv demo.csv
python3 ../../tools/plot_capture.py demo.bin --csv demo.csv
```

Checking the SWD path on the Nucleo today: call `CaptureRam_SelfTest()` once
from `main()` (after init), flash, let it run, then `tools/capture_dump.sh` and
`ctrlf_replay capture.bin --list`. You should see 2 records with good CRCs.

## RF bring-up: `tools/rftest.sh`

Turns the synthesizer, attenuator and amplifier on and off from the laptop over SWD,
without reflashing. The firmware side is `Core/Src/app/rf_test.c` (a mailbox in RAM).
Nothing RF happens until you send a command.

```sh
tools/rftest.sh status          # PLL / amplifier / attenuator / FWD_DET
tools/rftest.sh pll-on          # lock at 915 MHz (D24 on the RF board should light)
tools/rftest.sh freq 902.75     # retune
tools/rftest.sh tx-on           # amplifier on at 31.75 dB attenuation (lowest power)
tools/rftest.sh atten 25        # less attenuation = more power (never below the safety minimum)
tools/rftest.sh off             # amplifier off, then PLL off
```

Safety: the attenuator can't go below `RF_TX_MIN_ATTEN_QDB` (20 dB, `Core/Inc/rf/rf_tx.h`)
while the amplifier is on, the amplifier turns itself off after 2 minutes or if the
PLL loses lock, and it won't turn on unless the PLL is locked.

## Capture format

Defined in `Core/Inc/protocol/capture.h`: a 32-byte file header, then records
of raw interleaved I/Q codes, each with frequency, flags (hop start, sweep
start, blank, PLL unlock), TX attenuation, FWD_DET, IMU heading, timestamp
and a CRC. The header is kept current after every record, so a capture that
stops part way is still readable.

## Placeholder tuning list (update from real captures)

Every number below is a guess that the simulator tests pass with. Replace
each one once real data exists. Most live in `Core/Inc/protocol/ctrlf_params.h`.

| Value | Where | How to set it from real data |
|---|---|---|
| Leakage level, noise level, tag step size | `tests/support/sim_signal.c` defaults | No-tag capture: leakage = ADC level before the high-pass settles; noise = RMS after settle. Tag capture: `amp` column from `ctrlf_replay`. |
| Tag tone frequency / clock tolerance | `CTRLF_PILOT_NOMINAL_HZ`, `CTRLF_TAG_CLOCK_TOL` | "tone found" line in `ctrlf_replay`, across several tags and temperatures. Narrow the tolerance if the tags are better than ±5%. |
| Hop settle time | `CTRLF_HOP_SETTLE_MS` | Top panel of `plot_capture.py`: how long the spike after a hop takes to reach the noise. |
| Analog high-pass corner | `CTRLF_RX_HPF_HZ` | Only changes if the 100 nF / 1 kΩ parts change ("HP provisional" on the schematic). |
| Clip threshold | `CTRLF_DSP_CLIP_CODE` | Where the ADC actually saturates. |
| Detection thresholds | `CTRLF_DSP_DETECT_MIN_SNR`, `CTRLF_DSP_HARM_MIN_FRAC` | No-tag captures must never detect; weakest real tag at max range must. |
| Channel weight rules | `CTRLF_DSP_MEAS_MIN_SNR`, `CTRLF_DSP_MEAS_SNR_CAP`, `CTRLF_DSP_SIGN_MIN_MARGIN` | Pick the values that give the most accurate ranges on captures at known distances. |
| **Ranging calibration** | `CTRLF_RANGE_CAL_DELAY_S` (or `--cal-ns`) | Tag at a known distance: cal = measured delay − 2 × distance / c. Repeat at several distances to check it's constant. |
| Phase sign | `dsp_measure.c` | Move the tag away: range must go up. If it goes down, negate the phase in Stage 6. |
| Ranging trust thresholds | `ranging_default_cfg()` | Captures with obstacles / reflections: tune outlier cutoff, keep fraction, max residual, max uncertainty. |
| Protocol format | `CTRLF_PREAMBLE`, `CTRLF_SYNC_BYTE`, ID length, bit rate | From Max. |
