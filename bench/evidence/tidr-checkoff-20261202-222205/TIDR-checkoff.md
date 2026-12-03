# CTRL+RF preliminary TIDR checkoff evidence

This is the preliminary demonstration plan. Later bench work confirmed the switched bleed on the tag, demonstrated a 16-bit ID uplink, and integrated the diagnostic menu into the scanner. Use the [updated row-by-row register](../INDEX.md) for current results.


Team 11 • December 2, 2026 • Bench copy for preparing the staff demonstration

The [preliminary signature sheet](https://docs.google.com/document/d/1EsClI298sSnFAQ6bqroQuSsWEa56uP6H/edit) has 32 non-stretch rows. With equal credit per row, 20/32 = 62.5% and 19/32 = 59.375%. Both printed 4.15 rows have separate signature cells and distinct tests. All staff signature fields were blank when read. The [development plan](https://docs.google.com/document/d/1Raspn7bxTSH116an6E3LBlcYLCUH2_D2/edit#heading=h.u790sw6g7t5) lists 27 base rows and would require 17/27 under the same rule. Confirm the grading list with staff.

## Tag

| Sheet | Requirement | Evidence and next demonstration |
|---|---|---|
| 1.1 | Wireless power | Open. Remove external power and debugger from tag, scope C18 from a discharged start, and compare scanner RF off/on at fixed distance. Record VDD rise and whether the pilot starts. |
| 1.2 | Regulate tag supply to ≤2.6 V | Design gap. D9 charges C18 directly. U1 senses voltage. The board review found no upper clamp. A voltage reading at one distance only establishes that operating point. Monitor C18 and stop the approach if it nears 2.6 V. |
| 1.3 | Contains a unique digital identifier | The STM32U031K8 contains a factory 96-bit UID. Read the three words starting at 0x1FFF3E50 over SWD on the externally powered tag. The pilot firmware transmits a repeating tone. Confirm with staff whether a factory serial satisfies the requested ID. |
| 1.4 | Smaller than 100 × 100 mm | CAD outline measures 73 × 28 mm. Photograph the assembled tag next to a ruler in both axes. |
| 1.5 | Tag receives AM at 915 MHz | Open. Monitor U2 pin 1 (DATA, also U4 PB4) against local ground during scanner AM. Record the recovered frequency and its disappearance when modulation stops. External tag power isolates demodulation from harvesting. Record that condition. |

## RF transceiver

| Sheet | Requirement | Evidence and next demonstration |
|---|---|---|
| 2.1 | Internal PLL generates 902–928 MHz | Board reported lock and an independent RTL-SDR measured 902.74975, 915.00050 and 927.25025 MHz. Carrier margins versus RF off were 59.9, 60.0 and 60.0 dB. These are the project's three representative channels. See external-tx-evidence.json and rf-checks.log. |
| 2.2 | Receives 902–928 MHz | Open. With externally powered tag at 20–30 cm and 20 dB TX attenuation, the installed project's receive test measured 14.7, 10.2 and 11.5 dB at the three channels. Its threshold is 15 dB. The repeat at 15 dB attenuation gave 3.3, 2.3 and 1.6 dB. See the tag-present-three-frequencies logs and controlled 915 MHz results below. |
| 2.3 | AM via attenuator | Measured over air at 915 MHz with the PE43711 alternating 15 and 31.75 dB in a temporary test build. Measured modulation ~1.008 and 10.08 kHz with ~10 dB received swing. Image, IQ and log in ../sdr-bursts-20261202-220203. Original scanner firmware restored and verified. The installed firmware can step the attenuator from the debugger. |
| 2.4 | Digitizes both I and Q | The three board captures each contain four CRC-verified records of paired I/Q samples. Zero late samples at each channel. See board-*.bin, pilot-results.csv and rf-checks.log. |
| 2.5 | Continuously measures transmitted power | FWD_DET is polled in the firmware, and ADC readings follow RF state. At 915 MHz the bench log shows 423 counts with PLL only and 938 with PA on at 20 dB. Demonstrate repeated readings and a change in attenuation. Absolute power calibration remains open. |

## Scanner power and housing

| Sheet | Requirement | Evidence and next demonstration |
|---|---|---|
| 3.1 | Handheld without fixed infrastructure | Battery operation observed. Show the assembled scanner with debugger and other cables detached and open Search on the touchscreen. |
| 3.2 | Three minutes of continuous battery operation | Bench verified. Operator confirmed battery-only power and debugger used for data. Over 185 s the firmware tick advanced 186,438 ms and the main-loop heartbeat advanced 15,889. See runtime.csv. |
| 3.3 | Enclosure covers energized conductors | Requires physical inspection. Close housing in its normal portable configuration and inspect switch, boost-board wiring, ports and seams. Photograph the finished unit. |

## Touchscreen

Host tests compiled the production scanner.c, injected touch press/release events, and captured strings drawn by the LCD driver interface. Results are in ui-host-results.txt. Repeat on the physical display for staff. The test edits used host RAM.

| Sheet | Required behavior | Evidence or remaining check |
|---|---|---|
| 4.1 | Selected tag direction, 3/5 | Open. The Finding screen can show a synthetic target bearing. Need a real selected tag and five scored trials. |
| 4.2 | Search suggestions | Typing K displayed KEYS. |
| 4.3 | Open Search without reset | Opened from Home. |
| 4.4 | Open View without reset | Opened from Home. |
| 4.5 | Open Edit without reset | Opened from Home. |
| 4.6 | Error for Tag ID outside 1–65535 | Both 0 and 65536 rejected. Input is limited to five characters, so also show what happens on an attempted sixth digit. |
| 4.7 | Edit tag display name | Changed KEYS to HAMMER and read it back in Details. |
| 4.8 | Edit category | Changed category to TOOLS and verified Details. |
| 4.9 | View name, Obj ID, Tag ID, category, date and times located | All six fields render. Firmware increments timesLocated when a search opens. A count of successful physical finds still needs a success event. |
| 4.10 | View inventory items | Five inventory names rendered. |
| 4.11 | Direction to selected tag in range, 3/5 | Open. No selected-ID association in the continuous pilot. The Locate command and UI search have separate entry points. |
| 4.12 | Lost-tag notice and prompt to reposition, 3/5 | Open. No verified lost-tag/reposition screen. Test removing and returning the tag during active tracking. |
| 4.13 | Direction updates as scanner turns, 3/5 | Open. IMU-driven changes with a fixed test bearing cannot establish tag tracking. Score five turns with known tag positions. |
| 4.14 | Reject duplicate Tag ID | Changing KEYS to existing ID 102 displayed an error. |
| 4.15 (empty) | Reject empty Tag ID, name or category | Each of the three fields independently displayed EMPTY. |
| 4.15 (text) | Reject nonnumeric Tag ID | Entering A displayed DIGITS ONLY. |
| 4.16 | Show NO MATCH | Searching KZ displayed NO MATCH. |
| 4.17 | Cancel search to Home without reset | Selected KEYS and canceled Finding back to Home. |
| 4.18 | Show details access count | Reopening Details increased the visible count from 1 to 2. Tested within one session. |

## How the two documents line up

- Tag 1.1, 1.3 and 1.4, RF 2.1 and 2.2, power/housing 3.1–3.3 and UI 4.1–4.5 describe corresponding goals. The signature sheet adds tag 1.2 and 1.5, and RF 2.4 and 2.5.
- Plan 2.3 requires communication with a passive tag. The signature sheet uses 2.3 for AM via the attenuator. The rf.cmd tidr-2.3 command implements the plan's present/removed/returned test. Passing a transmitter AM demonstration addresses the sheet wording only.
- Plan 4.6 and 4.8 correspond to sheet 4.7 and 4.8. Plan 4.7 asks for an editable Obj ID. The installed UI edits Tag ID and keeps Obj ID fixed.
- Plan 4.9–4.14 separately cover the six fields grouped under sheet 4.9. The plan asks for searches and the signature sheet says times located. The current counter measures searches.
- Plan 4.15 asks for the number of inventory items. Sheet 4.10 asks to view the items. The UI displayed the list. A numeric total remains to be demonstrated for the plan.
- Plan 4.16, 4.17 and 4.20 correspond to sheet 4.11, 4.12 and 4.13. The sheet also contains ID validation, empty-field validation, NO MATCH, cancel-to-Home and access-count rows.

## Bench sequence with one ST-LINK

1. Leave SWD on scanner for the RF tests. For valid comparisons record distance, orientation, external tag power and attenuation. Keep the scanner antenna and cables fixed. A return of the same frequency and amplitude after removing and replacing the tag is good attribution evidence.
2. For downlink and harvesting, solder short signal/ground pairs on the unpowered tag. Use C18 pad 1 (VDD) and pad 2 (GND), and U2 pin 1 (DATA) with a nearby ground on the same board. Probe the logic nodes with 10× high-impedance probes. Avoid adding leads to the RF matching network. Use a short ground return for rail ripple at hundreds of kHz to MHz.
3. After scanner-controlled tests finish, turn off RF and power down before moving the single Tag-Connect to the tag. Apply normal external tag power and read its factory UID. Disconnect the programmer and external tag supply for the harvesting demonstration.
4. For class checkoff, combine a timed battery-only portable demo, the touchscreen sequence, enclosure inspection and a ruler photo. Keep RF, UI and physical evidence identified separately. Reuse the same five localization trials across rows only if each row's success condition was separately observed and staff accepts it.


## Probe locations on the as-built scanner and RFFE

For the reported 100 kHz to MHz rail ripple, start at scanner J2 pin 1 and pin 2 (replacement boost output and GND). On both RFFE board layouts, C100 pad 1 is VIN_6V, C101 pad 1 is the U18 5V_QUIET output, and C109 pad 1 is the 5V_RX side of the U18-to-U20 jumper. Pad 2 of each capacitor is board GND. Check continuity to the installed jumper with power off. Use short local signal/ground pairs and compare the two ends under the same load. First place a probe tip and ground on the same GND pad to measure the pickup floor with the same settings. Record probe ratio, bandwidth, coupling, Vpp and ripple frequency. The historical ~680 Hz baseband hum and the reported 100 kHz-to-MHz rail ripple are separate observations. The battery capture is quieter than the historical bench capture, but the source of that change has not been isolated.

The scanner board netlist ties STM32 VBAT (pin 6) to regulated +3.3 V. PA3 samples FWD_DET via R17. No ADC-connected pack-voltage divider was identified on the reviewed board. Battery runtime here was measured from elapsed time and the running firmware heartbeat.


## Controlled 915 MHz pilot test

The tag used external power. The scanner ran on battery and used its original firmware. The four independent records at each setting contained 5,000 I/Q pairs each at 333,333 samples/s. Each plotted dot is the amplitude at a fixed 2,088 Hz using a Hann window and both ADC channels. The detector separately searches for its strongest tone from 1,800 to 2,600 Hz. It requires 15 dB SNR. The amplitude plot and the SNR test therefore answer different questions.

| Condition | Median amplitude at 2,088 Hz, ADC counts at 20 dB TX attenuation | Median amplitude at 15 dB TX attenuation |
|---|---:|---:|
| Powered and positioned 20–30 cm away | 0.67 | 0.99 |
| Moved away | 1.20 | 0.30 |
| Moved away and external supply disconnected | 0.21 | 0.24 |
| Returned to original position and powered | 1.78 | 1.41 |

At 20 dB the returned-tag peak was 2,076–2,080 Hz and exceeded 15 dB SNR in three of four records. The unplugged and distant tag gave no recurring pilot at either attenuation. Moving the tag away alone did not reliably suppress it. With the tag returned, PLL on and PA off, the median fixed-frequency amplitude was 1.60 counts and three of four records exceeded threshold. Turning the PLL fully off produced no repeatable peak in that band and increased the Q baseline. The powered tag is associated with the pilot, but these measurements leave possible paths through synthesizer leakage and pickup from the powered tag or its leads. The PA-on signal alone cannot establish batteryless communication. With a short ground return, measure U3 pin 2 (SW_CTRL) to confirm the actual pilot frequency and keep lead routing fixed when comparing tag power states.

When repeated after returning the tag, the project's three-frequency 20 dB test gave 11.4, 14.1 and 2.6 dB in ascending channel order. The receiver check remains open. Preserve the 15 dB threshold for the demonstration. On the next run keep tag orientation, lead dressing and antenna spacing marked. Change one factor at a time. For an independent receiver test, an RF source with a known sideband at each channel would decouple the tag and reader sensitivities.

See tag-control.png, pilot-results.csv, analyze-pilot.py, powered-tag-no-tx.log and tag-returned-three-frequencies.log in this directory. The original 1 MiB flash readback matched its pre-test SHA-256. The transmitter AM test image and source patch against ecc22a0 were saved with the earlier SDR burst capture.


## A 20-row demonstration with room for an extra check

Start with the 14 host-exercised UI rows whose behavior matches the sheet directly. These are 4.2–4.8, 4.10, 4.14, both 4.15 rows, and 4.16–4.18. Run them on the touchscreen in front of staff. Add 1.4 (measure the assembled tag), 2.1 (three generated carriers), 2.3 (attenuator AM), 2.4 (digitized I/Q), 3.1 (untethered handheld operation), and 3.2 (battery runtime). That makes 20 candidate rows. This route leaves the meaning of “times located,” the 2.6 V limit, and the four direction/loss rows out of the total. An enclosed-hardware inspection for 3.3 and the independent evidence for 1.3 and 2.5 provide additional opportunities.


### Touchscreen demonstration order

1. From Home, open Search. Type K and photograph the KEYS suggestion. Add Z and record NO MATCH. Remove Z, choose KEYS, then cancel back to Home.
2. Open View, photograph the inventory, then open the same item's details twice and record both access counts. Include the six detail fields in the photo.
3. Open Edit and select KEYS. Clear each editable field separately and attempt to save it. In Tag ID, try 0, 65536, A and the existing ID 102. Record the error message after each entry.
4. Save a temporary name and category, return to View, and verify them. Restore the item's original name and category at the end. Keep the scanner running throughout to demonstrate navigation without a reset.
