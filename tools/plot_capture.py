#!/usr/bin/env python3
"""
Plot a CTRL+F capture file (and, optionally, the replay tool's CSV).

    python3 tools/plot_capture.py capture.bin                 # record 0
    python3 tools/plot_capture.py capture.bin --record 5
    python3 tools/plot_capture.py capture.bin --csv out.csv    # + phase vs frequency
    python3 tools/plot_capture.py capture.bin --save plots.png # write a file instead of a window

Needs numpy and matplotlib:  python3 -m pip install numpy matplotlib

Panels:
  1. Raw I and Q vs time for one record (volts), with the 1 ms settle time shaded.
  2. Spectrum of I + jQ after the settle time, around the tag's tone and harmonics.
  3. (with --csv) Per-channel phase vs frequency for each sweep, unwrapped, with
     a straight-line fit: the slope is what Stage 7 turns into distance.

File format: Core/Inc/protocol/capture.h (all little-endian).
"""
import argparse
import struct
import sys

import numpy as np

HDR = struct.Struct("<8sHHIIII4x")          # 32 bytes
REC = struct.Struct("<IIIIHHHHhH")          # 28 bytes
REC_MAGIC = 0x4B4C4243
ADC_FS_V = 2.5
SETTLE_S = 1e-3
C = 299792458.0


def read_capture(path):
    data = open(path, "rb").read()
    magic, ver, hbytes, rate, count, used, flags = HDR.unpack_from(data, 0)
    if magic != b"CTRLFCAP" or ver != 1:
        sys.exit(f"{path}: not a CTRL+F capture")
    recs, pos, end = [], hbytes, min(used, len(data))
    while pos + REC.size <= end:
        f = REC.unpack_from(data, pos)
        if f[0] != REC_MAGIC:
            print(f"bad record magic at byte {pos}, stopping", file=sys.stderr)
            break
        n = f[4]
        iq = np.frombuffer(data, dtype="<i2", count=2 * n, offset=pos + REC.size)
        recs.append(dict(seq=f[1], t_us=f[2], rf_hz=f[3], n=n, flags=f[5],
                         i=iq[0::2] * ADC_FS_V / 32768, q=iq[1::2] * ADC_FS_V / 32768))
        pos += REC.size + 4 * n
    return rate, bool(flags & 1), recs


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("capture")
    ap.add_argument("--record", type=int, default=0)
    ap.add_argument("--csv", help="per-channel CSV from: ctrlf_replay capture.bin --csv out.csv")
    ap.add_argument("--save", help="save the figure to this file instead of showing it")
    a = ap.parse_args()

    import matplotlib
    if a.save:
        matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    rate, complete, recs = read_capture(a.capture)
    print(f"{a.capture}: {len(recs)} records, {rate} S/s, {'complete' if complete else 'INCOMPLETE'}")
    if not recs:
        sys.exit("no records")
    r = recs[min(a.record, len(recs) - 1)]

    npanels = 3 if a.csv else 2
    fig, ax = plt.subplots(npanels, 1, figsize=(10, 3.2 * npanels))

    t_ms = np.arange(r["n"]) / rate * 1e3
    ax[0].plot(t_ms, r["i"] * 1e3, lw=0.6, label="I")
    ax[0].plot(t_ms, r["q"] * 1e3, lw=0.6, label="Q")
    ax[0].axvspan(0, SETTLE_S * 1e3, color="0.85", label="settle (dropped)")
    ax[0].set(xlabel="time (ms)", ylabel="mV",
              title=f"record {r['seq']}: {r['rf_hz'] / 1e6:.3f} MHz, {r['n']} samples, flags 0x{r['flags']:02x}")
    ax[0].legend(loc="upper right")

    k0 = int(SETTLE_S * rate)
    x = (r["i"][k0:] - r["i"][k0:].mean()) + 1j * (r["q"][k0:] - r["q"][k0:].mean())
    if len(x) > 16:
        w = np.hanning(len(x))
        X = np.fft.fftshift(np.fft.fft(x * w, 8 * len(x)))
        f = np.fft.fftshift(np.fft.fftfreq(8 * len(x), 1 / rate))
        p = 20 * np.log10(np.abs(X) / w.sum() + 1e-12)
        keep = np.abs(f) < 12e3
        ax[1].plot(f[keep] / 1e3, p[keep], lw=0.7)
        for h in (1, 2, 4, 5):
            ax[1].axvline(h * 2.133, color="r", lw=0.5, ls=":")
            ax[1].axvline(-h * 2.133, color="r", lw=0.5, ls=":")
        ax[1].set(xlabel="frequency (kHz)  [red: nominal tag tone and harmonics]",
                  ylabel="dB (V)", title="spectrum of I + jQ after settle")

    if a.csv:
        rows = np.genfromtxt(a.csv, delimiter=",", names=True)
        rows = np.atleast_1d(rows)
        for s in np.unique(rows["sweep"]):
            d = rows[(rows["sweep"] == s) & (rows["weight"] > 0)]
            if len(d) < 3:
                continue
            o = np.argsort(d["rf_hz"])
            fr, ph = d["rf_hz"][o], np.unwrap(d["phase_rad"][o])
            slope, icpt = np.polyfit(fr - fr.mean(), ph, 1, w=np.sqrt(d["weight"][o]))
            tau = -slope / (2 * np.pi)
            ax[2].plot(fr / 1e6, np.degrees(ph), ".", label=f"sweep {int(s)}: delay {tau * 1e9:.1f} ns "
                                                               f"(= {C * tau / 2:.2f} m before calibration)")
            ax[2].plot(fr / 1e6, np.degrees(icpt + slope * (fr - fr.mean())), lw=0.8)
        ax[2].set(xlabel="channel (MHz)", ylabel="unwrapped phase (deg)",
                  title="tag phase vs frequency (slope = round-trip delay)")
        ax[2].legend(fontsize=8)

    fig.tight_layout()
    if a.save:
        fig.savefig(a.save, dpi=120)
        print(f"saved {a.save}")
    else:
        plt.show()


if __name__ == "__main__":
    main()
