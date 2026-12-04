# Kathleen ID, pilot and I/Q bench evidence

On December 4 the scanner received Kathleen's Manchester uplink over the air at 915 MHz. Kathleen had external power. The scanner used separate TX and RX antennas, CW illumination and 20 dB of commanded attenuation. The NanoVNA was disconnected. The operator kept each placement fixed through three tag states. The second placement followed a request to bring the tag closer or move it sideways. Its exact distance and orientation were not recorded.

| Observation | Original position | Repositioned |
|---|---:|---:|
| Solid LED, CRC-valid ID frames in 18.2 s | 0 | 10, all 2026 |
| Blinking LED, median pilot SNR | 2.6 dB | 22.4 dB |
| Blinking LED, pilot lock at status reads | 0/47 | 48/48 |
| LED off, median pilot SNR | 2.5 dB | 2.3 dB |
| LED off, pilot lock at status reads | 0/48 | 0/51 |

In the second position the scanner reported the pilot most often at 2,100 Hz. The final blinking-tag ADC buffer had a peak near 2,085 Hz, with I at 0.337 and Q at 5.992 ADC counts peak. At that same frequency the quiet buffer gave I at 0.128 and Q at 0.285 counts. Each spectrum represents one 12.29 ms buffer. Zero-padding interpolates the plotted peak. The live pilot SNR compares combined I/Q power at the strongest low-band frequency with the mean power in six reference bins. The quiet control measures the background of that estimator. The dedicated I/Q screen runs with the scanner PA off and centers both traces individually.

The first valid ID in the second position appeared about 4.5 seconds into the run. Two frames were followed by a roughly six-second gap before the next CRC-valid frame. The final frame count therefore demonstrates successful, intermittent decoding. All six controlled runs ended with zero missed DMA halves and zero new stream faults.

**TIDR coverage.** These measurements support the tag identifier in 1.3 and I/Q digitization in 2.4. The pilot control also provides one measured frequency for 2.2. Distance, direction, full-band reception and wireless tag power require separate tests.

[Measurement plot](receiver-comparison.png) · [Numerical results](summary.json) · [Timestamped scanner status](samples.jsonl)

Run `python analyze.py` in an environment with NumPy and Matplotlib to regenerate the plot and summary. Active rows have mode 2 for Read ID and mode 1 for Pilot SNR. Each of the six raw ring files has a JSON sidecar giving the remaining DMA word count and sampling rate. The little-endian signed 16-bit words alternate Q then I. The separate I/Q screen trace was captured with the PA off.
