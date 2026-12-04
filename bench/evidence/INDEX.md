# TIDR evidence register

The [Kathleen distance sweep](kathleen-distance-dec04/README.md) records pilot strength and lock at 15, 30 and 45 cm on a fixed bench setup.

The [December 4 Kathleen receiver measurements](kathleen-rx-dec04/README.md) add ten CRC-valid reads of ID 2026 for 1.3 and paired pilot-on and quiet I/Q spectra at 915 MHz for 2.4 and the single-frequency portion of 2.2.

The [December 3 conducted bench record](conducted-vna-dec03/README.md) adds scanner DMA, stationary IMU, on-board ID replay and PA-off synthesizer leakage measurements. Absolute PA power and physical ranging remain open.

December 2 bench evidence for each preliminary signature-sheet row. The two 4.15 entries are separate. Staff signoff is pending. Raw captures, logs and the original host results are retained in the adjacent folders.

[Printable plots for the TA](../ta-checkoff/TA-checkoff.pdf) cover 1.3, 2.1, 2.3, 2.4 and 2.5. The [demo guide](../ta-checkoff/README.md) distinguishes newer firmware features from those captured measurements.

| Sheet | Requirement or observed behavior | Verification level | Evidence or next measurement |
|---|---|---|---|
| 1.1 | Wireless power | Open | Scope a discharged C18 with external tag supply disconnected. |
| 1.2 | Upper voltage limit | Switched bleed implemented; 2.6 V ceiling unverified | U1 XC6135C25A9R-G drives fitted R8 (100 kΩ) to ground when its CMOS output goes high. Nominal rising release is 2.625 V with about 26 µA of bleed at turn-on. Measure C18 and the top of R8 together under harvested power. [Board connections](design/connections.txt) and [Torex part specifications](https://product.torexsemi.com/en/series/xc6135). |
| 1.3 | Tag identifier | Factory UID read; blind 16-bit ID uplink verified with external tag power | [Factory UID](tag-identification.log). Operator reported “it does show crc ok.” The [tag-side readback](20261202-225617-507703-tag-scanner-crc-observed.jsonl) recorded active ID 101 and nine completed frames. The numeric scanner readout was not transcribed in this trial. In the blind second trial the operator reported LAST ID **29162**, matching the [tag SWD log](blind-id-transmit-225636.jsonl) as the completed-frame counter advanced from 11 to 12. Test ID was assigned in RAM. |
| 1.4 | Tag size | CAD evidence | 73 × 28 mm. [Fabrication outline](design/Passive-Tag-V1-Edge_Cuts.gm1). Add a ruler photo. |
| 1.5 | Tag AM reception | Tested; no sampled comparator response | Scanner operator reported 17 bursts at the requested 915 MHz setting. The externally powered tag logged zero additional PB4 rising edges. [Trial summary](downlink-20261202-225942/result.json), [tag trace](downlink-20261202-225942/pb4-downlink.png) and [raw SWD log](downlink-20261202-225942/tag.jsonl). Independent RF capture unavailable during this trial. A subsequent [scanner-side depth sweep](scanner-am-depth-10khz.png) verifies the 10 kHz source. Tag-side reception at 10 kHz remains open. |
| 2.1 | PLL carrier generation | Bench measured | [Three SDR peaks](tidr-checkoff-20261202-222205/external-tx-evidence.json) and [RF log](tidr-checkoff-20261202-222205/rf-checks.log) |
| 2.2 | Receive across band | Partial | [Returned-tag sweep](tidr-checkoff-20261202-222205/tag-returned-three-frequencies.log) and [controlled captures](tidr-checkoff-20261202-222205/pilot-results.csv) |
| 2.3 | Attenuator AM | Bench measured | [1 and 10 kHz waveform](sdr-bursts-20261202-220203/modulation-bursts.png) and [command timing](sdr-bursts-20261202-220203/events.json). The integrated scanner demonstrated five commanded AM depths at 10 kHz. [Forward detector sweep](scanner-am-depth-10khz.png) and [paired readings](scanner-am-depth-20261202-232816.jsonl). |
| 2.4 | I/Q digitization | Bench measured | [Raw 915 MHz I/Q](tidr-checkoff-20261202-222205/board-915MHz.bin) and [RF log](tidr-checkoff-20261202-222205/rf-checks.log) |
| 2.5 | Forward power monitoring | Raw detector demonstrated | [RF log](tidr-checkoff-20261202-222205/rf-checks.log). ADC codes at multiple PA states. Absolute scale is uncalibrated. [High and low half-cycle measurements](scanner-am-depth-20261202-232816.jsonl) each average 32 observations. |
| 3.1 | Portable handheld operation | Physical demo pending | Disconnect bench tethers and demonstrate local controls. |
| 3.2 | Three-minute battery runtime | Bench measured | [185-second heartbeat record](tidr-checkoff-20261202-222205/runtime.csv). Operator confirmed battery-only power. |
| 3.3 | Housing protection | Inspection pending | Add photo of closed housing and inspection result. |
| 4.1 | Selected target feedback | Open | Needs five scored physical trials. |
| 4.2 | Typing K draws KEYS as a suggestion | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.3 | Home to Search with one initialization | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.4 | View opens from Home | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.5 | Edit mode opens from Home | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.6 | 0 and 65536 both rejected | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.7 | Renamed KEYS to HAMMER and read back detail | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.8 | Changed category to TOOLS and read back detail | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.9 | Six required labels and values render; located increments on opening Finding | Fields rendered; counts searches | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.10 | View renders five inventory names | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.11 | In-range direction | Open | Needs five scored physical trials. |
| 4.12 | Loss and reposition prompt | Open | Needs five scored physical trials. |
| 4.13 | Update on turn | Open | Needs five scored physical trials. |
| 4.14 | Duplicate 102 is rejected for KEYS | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.15-empty | Blank name, Tag ID and category each draw EMPTY | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.15-nonnumeric | A in Tag ID draws DIGITS ONLY | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.16 | KZ gives NO MATCH | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.17 | Select KEYS, cancel Finding to Home | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |
| 4.18 | Reopening details changes access count from 1 to 2 | Host UI exercised | [UI trace](tidr-checkoff-20261202-222205/ui-host-results.txt) |


## Temporary diagnostic firmware

[Scanner hardware telemetry](scanner-mode-smoke.jsonl) shows successful pilot and ID-listen acquisition at 915 MHz with zero late samples. The scanner emitted two completed AM bursts and was already RF-off at the post-burst status read. The cause of that early stop is unconfirmed. No over-air ID or comparator reception is claimed from this run. The [native decoder trace](link-host-test.txt) verifies synthesized low and high tones, silence, CRC rejection and the complete 16-bit ID range endpoints. Physical ID verification uses an independent scanner display observation and tag transmission log.

Tag diagnostic revision 2 counted internal 10, 20 and 50 kHz test pulses through the complete timer-to-log path. The timer was returned to PB4 and the tag left in quiet mode. The earlier 1 kHz RF trial used revision 1. [On-tag timer test](tag-v2-counter-verification.json) and [firmware readback](tag-v2-install.json).

## Integrated scanner firmware

The scanner boots to its standard Home screen. The upper-right DEV control opens the diagnostic menu. [Touch navigation check](integrated-ui-navigation.txt) and [full-flash verification](scanner-integrated-install.json). The [scanner log](scanner-am-depth-20261202-232816.jsonl) records completed bursts at 1, 10, 20 and 50 kHz, with five depth settings measured at 10 kHz. An exit from active AM returned the scanner to Home with the PA and PLL off.
