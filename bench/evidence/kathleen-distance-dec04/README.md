# Kathleen pilot strength versus distance

The externally powered tag broadcast its blinking pilot. The scanner illuminated it at 915 MHz with 20 dB commanded attenuation and separate TX and RX antennas. The operator moved the tag between ruler marks while keeping its orientation as consistent as possible. Each row covers ten seconds.

| Distance and pass | Pilot-band level (dBFS) | Median pilot SNR (dB) | Status reads with pilot lock |
|---|---:|---:|---:|
| 15 cm outward | −76.0 | 24.3 | 20/20 |
| 30 cm outward | −94.9 | 2.9 | 0/33 |
| 45 cm | −82.4 | 17.3 | 30/33 |
| 30 cm return | −89.4 | 10.7 | 26/32 |
| 15 cm return | −87.7 | 12.5 | 34/34 |

Kathleen was detectable at 45 cm. Its pilot-band level there exceeded both readings at 30 cm. On the outward 30 cm pass the receiver never confirmed a pilot, so its reported level includes background in the pilot search band. This sweep supports displaying pilot strength and lock. A single strength threshold would misorder distances in this geometry.

The outward 15 cm row uses the median of the scanner's 1.5-second LOCATE power averages. After LOCATE ended during the next capture, the remaining four rows used the DEV pilot receiver at the same carrier and attenuation. The host sampled the firmware's linear pilot power, averaged the samples over each ten-second dwell and converted to dBFS with the LOCATE normalization. The raw DEV mailbox field `level_dbfs` retains its initializer in that mode. Use `pilot_power` for these rows. Lock fractions count debugger observations and do not count every DSP window. All five accepted intervals had zero reported missed DMA halves and zero new DMA faults. RF was switched off and both PA enable pins were verified low after the final capture.

[Plot](distance.png) · [Numerical summary](summary.json) · [Plot script](plot_distance.py)
