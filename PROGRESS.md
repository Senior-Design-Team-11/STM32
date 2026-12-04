# CTRL+RF firmware and TIDR progress

December 2–3, 2026 · Team 11

The scanner boots into its normal touchscreen UI. The upper-right DEV button opens pilot SNR, ID readout, CW and selectable-depth AM. Returning Home switches off the PA and PLL. The matching tag firmware supports quiet, pilot and ID transmit modes while logging VDD and comparator edge counts. [Scanner bench guide](bench/README.md) · [Tag firmware branch](https://github.com/Senior-Design-Team-11/Tag/tree/bench-diagnostics-dec02)

## December 3 demo build

Search, View and Edit now reach ID and LOCATE for the selected inventory item. The four labeled tag images boot listening and use SW1 to select ID or pilot. The new 10 kHz addressed downlink, selected-ID flow and live pilot bearing still require TA bench trials. [Demo guide and binaries](bench/ta-checkoff/README.md) · [Six-page measurement packet](bench/ta-checkoff/TA-checkoff.pdf)

## What the bench demonstrated

| Requirement | Observed result | Remaining work |
|---|---|---|
| 1.3, tag ID | With external tag power, the scanner displayed 29162 in a blind 16-bit uplink trial, matching the value read independently from the tag. | Demonstrate the production ID assignment and persistence if required. |
| 1.5, downlink | The tag timer counted exactly 4,992 edges in each 99.84 ms window with an internal 50 kHz stimulus. The earlier 1 kHz RF trial recorded zero new comparator edges over 17 reported bursts. | Log PB4 during actual 10 and 50 kHz RF bursts with a quiet control. Incoming ID decoding remains unimplemented. |
| 2.1–2.5, RF | Independent SDR peaks at 902.75, 915 and 927.25 MHz, valid I/Q records, and measured attenuator AM. At 915 MHz and 10 kHz the scanner's detector high/low readings were 1049/1047 counts at zero commanded depth and 1043/708 at 16.75 dB depth. | Receive-across-band evidence is partial. Absolute forward power needs calibration. |
| 3.2, runtime | The scanner ran from its battery for the 185-second heartbeat capture. | Demonstrate untethered operation and inspect the enclosure separately. |
| 4.x, scanner UI | The host UI exercises cover search, filtering, validation, edit and navigation. The integrated Home–DEV–Home path was exercised. | Run the UI cases on the touchscreen for staff. Pilot SNR is available; the direction, loss and reposition requirements still need scored physical trials. |

The tag relied on external power for RF validation. Harvested cold start and the 2.6 V ceiling remain open. The XC6135 drives a switched bleed through R8. A scope capture at C18 under harvested power is still needed. The assembled scanner used a replacement 5 V boost module, a direct-wired power switch and the RFFE U18 output bridged to the former U20 output. Previously reported rail noise was present with the PA off. Its amplitude on battery power remains unquantified.

## Requirements and class checkoff

The preliminary signature sheet has 32 non-stretch rows, counting the two separate 4.15 tests. With equal credit, 20 signed rows would reach 62.5%. The development plan has 27 base rows, where 17 would reach 63.0%. Staff signatures were blank in the reviewed copy. The 20-row demonstration plan identifies candidates for checkoff; the evidence register records which have board measurements, host results, or outstanding work. [Current TIDR register](bench/evidence/INDEX.md) · [Preliminary TIDR checkoff and demonstration order](bench/evidence/tidr-checkoff-20261202-222205/TIDR-checkoff.md)

The next bench run uses one ST-LINK on the externally powered tag. Record quiet PB4 windows, start maximum-depth scanner AM at fixed antenna geometry, then stop RF and record the return to baseline. Compare the 0 dB control with the 16.75 dB run at the same frequency. If PB4 stays quiet, probe U2 pin 1 against local ground, then compare the comparator inputs. [Timer verification](bench/evidence/tag-v2-counter-verification.json) · [Scanner depth sweep](bench/evidence/scanner-am-depth-10khz.png)
