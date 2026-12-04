"""Rebuild the TA packet from retained bench measurements."""
import binascii
import json
import struct
from pathlib import Path
from datetime import datetime

import matplotlib.pyplot as plt
import numpy as np
from matplotlib.backends.backend_pdf import PdfPages

out = Path(__file__).resolve().parent
evidence = out.parent / "evidence"
trial = evidence / "tidr-checkoff-20261202-222205"
with PdfPages(out / "TA-checkoff.pdf") as pdf:
    def save(fig, name):
        fig.savefig(out / name, dpi=165, bbox_inches="tight")
        pdf.savefig(fig, bbox_inches="tight")
        plt.close(fig)

    rows = json.loads((trial / "external-tx-evidence.json").read_text())
    fig, axes = plt.subplots(1, 3, figsize=(10, 3.9), sharey=True, layout="constrained")
    for ax, row in zip(axes, rows):
        ax.bar(["RF off", "RF on"], [v + 100 for v in [row["strongest_off_dBFS"], row["peak_dBFS_on"]]],
               bottom=-100, color=["#88959e", "#236389"])
        ax.set_ylim(-100, 0)
        ax.set_title(f'{row["request_MHz"]:g} MHz command\n{row["SDR_MHz"]:.5f} MHz measured', fontsize=10)
        ax.set_xlabel(f'{row["margin_dB"]:.1f} dB separation')
    axes[0].set_ylabel("SDR peak level (dBFS)")
    fig.suptitle("2.1   PLL carrier generation across three channels")
    save(fig, "2.1-carriers.png")

    # Select the highest-power 4 ms window of each independently recorded
    # CU8 file at the requested channel, then plot the entire local spectrum.
    fig, axes = plt.subplots(3, 1, figsize=(8, 6.6), sharex=True, layout="constrained")
    fs, n = 1024000, 4096
    window=np.hanning(n)
    sum_window=window.sum()
    offsets=np.fft.fftshift(np.fft.fftfreq(n,1/fs))-250000
    nearby=abs(offsets)<=10000
    for name,ax in zip(["902.75","915","927.25"],axes):
        iq=np.memmap(trial/f"sdr-{name}MHz.cu8",mode="r",dtype=np.uint8)
        best=-np.inf
        for start in range(0,len(iq)-2*n+1,2*n*12):
            block=(iq[start:start+2*n].astype(float)-127.5)/127.5
            z=block[::2]+1j*block[1::2]
            spec=20*np.log10(np.maximum(abs(np.fft.fftshift(np.fft.fft(z*window)))/sum_window,1e-10))
            peak=spec[nearby].max()
            if peak>best: best=peak; selected=spec[nearby]
        ax.plot(offsets[nearby]/1000,selected,lw=1)
        ax.set(ylabel="dBFS",title=f"{name} MHz requested")
    axes[-1].set_xlabel("Frequency offset from requested carrier (kHz)")
    fig.suptitle("2.1   Recorded carrier spectra · 250 Hz bin spacing")
    save(fig,"2.1-spectra.png")

    fig, axes = plt.subplots(3, 2, figsize=(10, 7), layout="constrained")
    for name, row in zip(["902.75", "915", "927.25"], axes):
        raw = (trial / f"board-{name}MHz.bin").read_bytes()
        ident, ver, pos, rate, count, used, flags = struct.unpack_from("<8sHHIIII", raw)
        assert ident == b"CTRLFCAP" and ver == 1 and flags & 1
        for idx in range(count):
            magic, seq, tick, rf, n, flags, atten, fwd, heading, crc = struct.unpack_from("<IIIIHHHHhH", raw, pos)
            payload = raw[pos+28:pos+28+4*n]
            assert magic == 0x4B4C4243 and seq == idx
            assert binascii.crc_hqx(raw[pos:pos+26]+payload, 65535) == crc
            if idx == 0:
                iq = np.frombuffer(payload, dtype="<i2").reshape(-1, 2)
                for ch, ax in enumerate(row):
                    length = min(n,round(.001*rate))
                    ax.plot(np.arange(length)*1000/rate, iq[:length,ch], lw=.85, color=["#236389","#9d4924"][ch])
                    ax.set_title(f'{name} MHz  ·  {"IQ"[ch]}',fontsize=10)
                    ax.set_ylabel("Raw ADC counts")
                    ax.ticklabel_format(axis="y",style="plain",useOffset=False)
            pos += 28+4*n
        assert pos == used
    for ax in axes[-1]: ax.set_xlabel("Time in first record (ms)")
    fig.suptitle("2.4   Digitized I and Q · first millisecond on each channel\nIndependent vertical scales show each ADC channel")
    save(fig, "2.4-digitization.png")

    for path in [evidence/"sdr-bursts-20261202-220203/modulation-bursts.png", evidence/"scanner-am-depth-10khz.png"]:
        img = plt.imread(path)
        fig, ax = plt.subplots(figsize=(10, 7),layout="constrained")
        ax.imshow(img); ax.axis("off")
        ax.set_title("2.3   Attenuator AM measured over air" if "bursts" in path.name else "2.3 / 2.5   AM depth and forward detector response")
        pdf.savefig(fig,bbox_inches="tight"); plt.close(fig)

    trace=[json.loads(line) for line in (evidence/"blind-id-transmit-225636.jsonl").read_text().splitlines()]
    ts=[datetime.fromisoformat(r["time"]) for r in trace]
    fig,ax=plt.subplots(figsize=(8,3.4),layout="constrained")
    ax.plot([(t-ts[0]).total_seconds() for t in ts],[r["tx_frames"] for r in trace],"o",color="#236389")
    ax.set(xlabel="Elapsed time (s)",ylabel="Completed TX frames",title="1.3   Tag transmitted ID 29162 · external tag power")
    ax.set_yticks(sorted({r["tx_frames"] for r in trace}))
    ax.set_xlabel("Elapsed time (s) · scanner display independently read as 29162")
    save(fig,"1.3-id-generation.png")
