# Conducted scanner measurements, December 3

The flashed image in firmware/03-dma-dev matches the readback recorded in [on-board-replay.json](on-board-replay.json). The previous full scanner image matched the saved original SHA-256. The final check found Home active and both PA control pins low.

## Port 2 measurement

The operator reported a direct SMA cable from scanner TX to S-A-A V2 Port 2. Instrument identity over COM3 was V2, hardware revision 2, firmware 1.0. Each CSV contains eight 51-point sweeps at 2 kHz spacing. The plot uses the median reading per frequency. USB values are raw receiver waves. The ordinate is 10 log10 of the Port 2 to internal reference power ratio. Port 1 supplies the internal reference. This setup has no measured absolute through-path power reference. [Instrument interface](https://nanorfe.com/nanovna-v2-user-manual.html)

![Conducted scanner leakage](conducted-leakage.png)

At 15 dB of commanded pre-PA attenuation, the 915.000 MHz synthesizer produced peaks at 914.978 and 914.976 MHz on two runs. Moving the synthesizer to 915.025 MHz moved the peak to 915.004 MHz. Peak levels were −72.4 and −72.6 dB on the two 915 MHz runs and −70.0 dB after the frequency shift. The RF-off repeat had a strongest bin of −80.8 dB. The shifted peak supports attribution to the scanner. Retain the frequency offset between the two instruments in comparisons.

The forward detector, raw NanoVNA data and programmed attenuation are different observables. This sweep measured synthesizer leakage through the disabled chain. It cannot calibrate the enabled PA or establish an absolute SMA power. The PE43711 acts ahead of the GRF5509. For a PA-on measurement, a power-rated external attenuator or a characterized coupled-port connection with a terminated main output can provide a suitable receiver level. A calibrated 915 MHz source or power meter establishes dBm at the connector. [PA data sheet](https://www.guerrilla-rf.com/includes/prodFiles/5509/GRF5509DS.pdf)

## Firmware and receiver checks

The developer menu ran on the scanner under SWD control. Its IMU latched 318.875 degrees while stationary. In the final test the scanner serviced 9,257 DMA halves across the receive-only modes. The external-source ID mode ran for over 35 seconds, with zero missed halves, DMA faults or accepted IDs during that no-driven-tag control. Its maximum observed service time was 1,110,638 CPU cycles (5.14 ms at 216 MHz); one half spans 6.144 ms. Both digitized channels varied. Individual sample variation includes receiver noise and does not establish RF phase coherence. The [SWD log](scanner-commissioning.jsonl) includes the PA GPIO and mailbox state.

A separate RAM-only program on the same M7 exercised the production decimator, Manchester decoder, pilot estimator and bearing estimator. It produced two valid results each for 2026, 6769, 420 and 1111, and zero accepted frames for corrupted 2026. The input frames were synthesized. Replaying the first 4,096 pairs of each of the four archived returned-tag captures produced 14.7, 15.0, 17.4 and 15.5 dB at 2,075 Hz; matching unplugged captures produced −0.4, 1.6, 3.4 and 2.8 dB. Five simulated angular sweeps produced bearing estimates within 1.3 degrees of the model headings. These are digital processing checks. Live named-tag reception, physical bearing accuracy and phase-derived distance remain open.

The RAM replay reads eight interleaved int16 I/Q records beginning at 0x20022000, four from returned-915-20.bin followed by four from unpowered-away-915-20.bin in the December 2 archive. Each input record contributes only its first 4,096 pairs after the CTRLFCAP header and record metadata. Its result structure at 0x20017C00 is preserved in the [debugger output](openocd-results.log). After reset the scanner application flash was independently compared to the packaged binary.

[Frequency and power summaries](conducted-results.json) · [Firmware verification](scanner-installations.json) · [On-board replay results](on-board-replay.json)
