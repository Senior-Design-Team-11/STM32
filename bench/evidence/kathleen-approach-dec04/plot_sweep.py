"""Plot the three trial medians at each measured distance and the lock rate."""
import json
from pathlib import Path
import matplotlib.pyplot as plt

folder = Path(__file__).resolve().parent
summaries = sorted(
    (json.loads(path.read_text()) for path in folder.glob("*in/summary.json")),
    key=lambda row: row["distance_inches"],
)
fig, (levels, locks) = plt.subplots(2, 1, sharex=True, figsize=(7, 5.5), layout="constrained")
for row in summaries:
    distance = row["distance_inches"]
    for offset, trial in zip((-.25, 0, .25), row["trials"]):
        levels.scatter(distance + offset, trial["median_dbfs"], s=38, color="#235478",
                       facecolors="#235478" if trial["locked"] else "none")
    percent = 100 * row["locked"] / row["reads"]
    locks.bar(distance, percent, width=1, color="#346965")
    locks.text(distance, percent + 3, f'{row["locked"]}/{row["reads"]}', ha="center")
levels.set(title="Kathleen pilot at 915 MHz · 17 dB TX attenuation",
           ylabel="Trial median (dBFS)")
levels.text(.02, .97, "Hollow points: no sampled lock in that trial",
            transform=levels.transAxes, fontsize=9, va="top")
levels.margins(y=.3)
locks.set(ylabel="Reads with pilot lock (%)", xlabel="Measured distance (inches)",
          ylim=(0, 118), xticks=[r["distance_inches"] for r in summaries])
for ax in (levels, locks):
    ax.spines[["top", "right"]].set_visible(False)
    ax.grid(axis="y", alpha=.2)
fig.savefig(folder / "pilot-by-distance.png", dpi=155)
