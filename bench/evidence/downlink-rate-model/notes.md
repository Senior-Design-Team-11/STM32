# Tag downlink frequency selection

Use a 915 MHz carrier, 50% duty envelope and 250 ms bursts. Start at 10 kHz, compare at 20 kHz and then use 50 kHz as a stress test. Keep distance, orientation and the RF-on level fixed. At 10 kHz compare the existing 15 to 31.75 dB attenuator step with verified carrier gating. Record RF on/off contrast with the SDR when available.

The populated netlist has R4 = 470 kΩ and C3 = 4.7 pF from the detector output to ground. R6 = 10 MΩ feeds C7 = 33 pF from that node to form the comparator reference. U2 compares the fast node (pin 3) to the slow node (pin 4). model.py drives the network with an ideal equivalent rectified current. The normalized input is that current times R4. Its transfer to differential comparator voltage is

    H(s) = s R6 C7 / [1 + s (R4 C3 + R6 C7 + R4 C7) + s² R4 C3 R6 C7].

Including the reference branch loading gives poles of 461 Hz and 75.5 kHz and a nominal peak at 5.89 kHz. The CSV and plot give both sinusoidal gain and the differential voltage during a 50% square wave. No diode conduction curve, package/board capacitance, probe loading or comparator switching behavior was fitted to this assembled tag. The plot includes an explicitly illustrative extra 5 pF at C3. Its results are engineering estimates, separate from checkoff measurements.

Probe TLV7031 U2 pin 1 (DATA) against U2 pin 2 (GND), 10×, DC coupled, rising edge trigger around 1 V. Verify U2 pin 5 is near tag VDD first. At 10 kHz start at 20 µs/div and 0.5 V/div. Use normal triggering with persistence for intermittent pulses. For absolute evidence of a silent tag, use a timed acquisition or an independent modulation trigger. At U2 input pins a passive probe's capacitance and resistance materially change the circuit. In particular a 10 MΩ probe on pin 4 divides its DC reference with R6.

At 10 kHz, 250 ms of modulation gives 2500 rising edges if the tag recovers one edge per cycle. Use the scope or a hardware edge counter. The installed tag diagnostic samples PB4 at approximately 12.8 kHz and cannot measure the 10–50 kHz rate reliably. The installed scanner UI emits 1 kHz. An earlier temporary scanner image produced approximately 10.08 kHz in the SDR capture.

Component source: ../../../../Docs/passive-tag-final-review-2026-11-04/connections.txt
Comparator data: https://www.ti.com/lit/ds/symlink/tlv7031.pdf
