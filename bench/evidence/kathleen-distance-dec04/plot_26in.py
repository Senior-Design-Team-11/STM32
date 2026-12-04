"""Compare two 915 MHz LOCATE captures at the same measured distance."""
import json
from pathlib import Path
import re
from statistics import median

import matplotlib.pyplot as plt

folder = Path(__file__).resolve().parent
fig, (snr_ax, range_ax) = plt.subplots(2, 1, figsize=(8, 5.6), sharex=True, layout="constrained")
summary = {}
for label, color in [("original", "#005e73"), ("repositioned", "#b85421")]:
    rows = [json.loads(line) for line in (folder / f"26in-{label}.jsonl").read_text().splitlines()]
    times = [row["elapsed"] for row in rows]
    snr = [row["snr_x10"] / 10 for row in rows]
    levels, estimates = [], []
    for row in rows:
        level = re.search(r"(-?\d+) dBFS", row["level_line"])
        if level:
            levels.append(int(level[1]))
        distance = re.match(r"EST (\d+) cm", row["level_line"])
        if distance:
            estimates.append(int(distance[1]))
            range_ax.plot(row["elapsed"], int(distance[1]), ".", color=color)
    snr_ax.plot(times, snr, color=color, label=label.capitalize(), linewidth=1.3)
    summary[label] = dict(
        seconds=round(times[-1]-times[0], 1), reads=len(rows),
        locked_reads=sum(row["pilot_confirmed"] for row in rows), median_snr_db=median(snr),
        median_displayed_dbfs=median(levels) if levels else None,
        display_range_dbfs=[min(levels), max(levels)] if levels else [],
        numeric_reads=len(estimates), median_displayed_cm=median(estimates) if estimates else None,
        displayed_range_cm=[min(estimates),max(estimates)] if estimates else [],
        missed_halves=rows[-1]["missed_halves"], new_dma_faults=rows[-1]["dma_faults"]-rows[0]["dma_faults"])

snr_ax.set(title="Kathleen at 26 inches (66.04 cm)", ylabel="Pilot SNR (dB)")
snr_ax.legend(frameon=False)
range_ax.axhline(66.04, color="#555555", linestyle="--", label="Measured distance")
if not any(item["numeric_reads"] for item in summary.values()):
    range_ax.text(.5, .3, "No numerical distance displayed in either run",
                  transform=range_ax.transAxes, ha="center")
largest_estimate = max(max(s["displayed_range_cm"], default=0) for s in summary.values())
range_ax.set(ylabel="Displayed distance (cm)", xlabel="Time since capture began (s)",
             ylim=(0, max(80, 5 + largest_estimate)))
range_ax.legend(frameon=False)
for ax in (snr_ax, range_ax):
    ax.spines[["top","right"]].set_visible(False)
    ax.grid(axis="y", alpha=.2)
fig.savefig(folder/"26in-comparison.png", dpi=145)
(folder/"26in-summary.json").write_bytes((json.dumps(summary, indent=2)+"\n").encode())
print(json.dumps(summary))
