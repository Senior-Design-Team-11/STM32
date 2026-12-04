"""Summarize labeled ten-second intervals from LOCATE and developer pilot mode."""
import json
from pathlib import Path
import statistics
import matplotlib.pyplot as plt

folder = Path(__file__).resolve().parent
labels = ["15cm-out", "30cm-out", "45cm", "30cm-back", "15cm-back"]
summary = []
for label in labels:
    rows = [json.loads(s) for s in (folder / (label + ".jsonl")).read_text().splitlines()]
    has_power = "pilot_power" in rows[0]
    if has_power:
        import math
        power = statistics.mean(row["pilot_power"] for row in rows)
        level = 10*math.log10(power / (2 * 511 * 32768)**2)
    else:
        level = statistics.median(row["level_dbfs"] for row in rows)
    summary.append(dict(mark=label, level_dbfs=round(level,1),
        method="sampled linear power mean" if has_power else "median of LOCATE averages",
        snr_db=statistics.median(r["snr_x10"] for r in rows)/10,
        locked=sum(r["pilot_confirmed"] for r in rows), samples=len(rows),
        missed=rows[-1]["missed_halves"], dma_fault_delta=rows[-1]["dma_faults"]-rows[0]["dma_faults"]))

fig, (signal,lock) = plt.subplots(2,1,figsize=(8,5.5),sharex=True,layout="constrained")
x = list(range(len(summary)))
for i,s in enumerate(summary):
    color = "#00736c" if s["locked"] else "#667385"
    signal.plot(i,s["level_dbfs"],"o",color=color,markersize=9)
    signal.annotate(f'{s["level_dbfs"]:g}',(i,s["level_dbfs"]),xytext=(0,9),
                    textcoords="offset points",ha="center")
    fraction = s["locked"]/s["samples"]
    lock.bar(i,100*fraction,color=color,width=.44)
    lock.text(i,100*fraction+3,f'{s["locked"]}/{s["samples"]}',ha="center")
signal.set(ylabel="Pilot-band level (dBFS)",title="Kathleen distance test at 915 MHz")
signal.margins(y=.32)
lock.set(ylabel="Reads with pilot lock (%)",ylim=(0,123),yticks=[0,25,50,75,100])
lock.set_xticks(x,["15 cm\noutward","30 cm\noutward","45 cm","30 cm\nreturn","15 cm\nreturn"])
for ax in (signal,lock):
    ax.grid(axis="y",alpha=.2)
    ax.spines[["top","right"]].set_visible(False)
fig.savefig(folder/"distance.png",dpi=160)
(folder/"summary.json").write_bytes((json.dumps(summary,indent=2)+"\n").encode())
print(json.dumps(summary))
