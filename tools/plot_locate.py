#!/usr/bin/env python3
"""Plot a direction-finding log (tools/rftest.* locate-dump -> locate.bin).

    python3 tools/plot_locate.py locate.bin            # summary + polar plot
    python3 tools/plot_locate.py locate.bin --text     # summary only

Format: Core/Inc/app/locate.h (locate_log_hdr_t, then locate_log_entry_t records).
Each reading: IMU heading + the tag's strength on 4 channels. Strength = RMS over the
channels (one channel alone fades as the reflection's phase changes).
"""
import struct
import sys

HDR = struct.Struct("<8sHHII4I")              # 36 bytes
ENT = struct.Struct("<IHHBBH4f4f4f")          # 60 bytes (log version 2)
F_HEADING, F_TONE, F_BEARING = 1, 2, 4


def read_log(path):
    data = open(path, "rb").read()
    magic, ver, ebytes, count, tone_mhz, *ch = HDR.unpack_from(data, 0)
    if magic != b"CTRLFLOC":
        sys.exit(f"{path}: not a locate log (magic {magic!r}); was `locate` running?")
    if ebytes != ENT.size:
        sys.exit(f"{path}: entry size {ebytes}, this script expects {ENT.size}")
    rows = []
    for k in range(count):
        t, hd, br, fl, conf, late, *v = ENT.unpack_from(data, HDR.size + k * ENT.size)
        amps, snrs, phases = v[:4], v[4:8], v[8:12]
        rows.append(dict(t=t, heading=hd / 100.0, bearing=br / 100.0, flags=fl, conf=conf,
                         late=late, amps=amps, snrs=snrs, phases=phases,
                         amp=(sum(a * a for a in amps) / 4) ** 0.5))
    return tone_mhz / 1000.0, [c / 1e6 for c in ch], rows


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    path = sys.argv[1]
    tone, ch, rows = read_log(path)
    print(f"{path}: {len(rows)} readings, tag tone {tone:.1f} Hz, channels {', '.join(f'{c:.2f}' for c in ch)} MHz")
    if not rows:
        return
    good = [r for r in rows if r["flags"] & F_HEADING and r["flags"] & F_TONE]
    late = sum(r["late"] for r in rows)
    print(f"  with heading + tone: {len(good)}   late ADC samples: {late}"
          f"{'  <- timing NOT clean' if late else ''}")
    dur = (rows[-1]["t"] - rows[0]["t"]) / 1000.0
    print(f"  duration {dur:.1f} s")
    if good:
        hs = [r["heading"] for r in good]
        print(f"  headings covered: {min(hs):.0f} .. {max(hs):.0f} deg")
        best = max(good, key=lambda r: r["amp"])
        print(f"  strongest reading: {best['amp']*1e3:.2f} mV at heading {best['heading']:.1f} deg")
        # 10-degree bins (same as loc_track)
        bins = {}
        for r in good:
            bins.setdefault(int(r["heading"] // 10) * 10, []).append(r["amp"])
        print("  heading bin -> mean strength (mV), readings")
        top = max(sum(v) / len(v) for v in bins.values())
        for b in sorted(bins):
            m = sum(bins[b]) / len(bins[b])
            print(f"   {b:3d}-{b+10:3d}  {m*1e3:7.2f}  {len(bins[b]):3d}  {'#' * int(40 * m / top)}")
    br = [r for r in rows if r["flags"] & F_BEARING]
    if br:
        print(f"  firmware bearing (last): {br[-1]['bearing']:.1f} deg, confidence {br[-1]['conf']}%")
    else:
        print("  firmware bearing: none yet (sweep past the tag on both sides)")

    if "--text" in sys.argv or not good:
        return
    import numpy as np
    import matplotlib.pyplot as plt
    h = np.radians([r["heading"] for r in good])
    a = np.array([r["amp"] for r in good]) * 1e3
    fig = plt.figure(figsize=(11, 5))
    ax = fig.add_subplot(1, 2, 1, projection="polar")
    ax.set_theta_zero_location("N")
    ax.set_theta_direction(-1)
    ax.scatter(h, a, s=8, c=[r["t"] for r in good], cmap="viridis")
    if br:
        ax.plot([np.radians(br[-1]["bearing"])] * 2, [0, a.max()], "r-", lw=2, label="bearing")
        ax.legend(loc="lower left")
    ax.set_title("tag strength (mV) vs heading")
    ax2 = fig.add_subplot(1, 2, 2)
    t = np.array([r["t"] for r in good]) / 1000.0
    t -= t[0]
    ax2.plot(t, [r["heading"] for r in good], label="heading (deg)")
    ax2b = ax2.twinx()
    ax2b.plot(t, a, "C1", label="strength (mV)")
    ax2.set_xlabel("time (s)")
    ax2.set_ylabel("heading (deg)")
    ax2b.set_ylabel("strength (mV)")
    ax2.set_title("over time")
    fig.tight_layout()
    plt.show()


if __name__ == "__main__":
    main()
