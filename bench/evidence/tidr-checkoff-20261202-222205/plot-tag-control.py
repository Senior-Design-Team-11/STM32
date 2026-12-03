from pathlib import Path
import csv
import numpy as np
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

out=Path(__file__).resolve().parent
with (out/'pilot-results.csv').open() as data:
    rows=list(csv.DictReader(data))
conditions=[('present','Near, powered'),('removed','Moved away'),('unpowered-away','Away, unplugged'),('returned','Returned, powered')]
fig, axes=plt.subplots(1,2,figsize=(9.6,4.2),sharey=True,layout='constrained')
for ax,att in zip(axes,[20,15]):
    for i,(key,label) in enumerate(conditions):
        v=[float(r['amplitude_at_2088Hz_counts']) for r in rows if r['condition']==f'{key}-915-{att}']
        if v:
            ax.scatter(i+np.linspace(-.11,.11,len(v)),v,color='#216c83',s=27,alpha=.85)
            ax.hlines(np.median(v),i-.22,i+.22,color='#172d38',lw=2)
    pll = [float(r['amplitude_at_2088Hz_counts']) for r in rows if r['condition']=='powered-tag-pll-only']
    if pll:
        ax.axhline(np.median(pll),color='#9b4a28',ls='--',lw=1.2,label='Returned tag, PLL only (median)')
    ax.set_xticks(range(4),[s for _,s in conditions],rotation=22,ha='right')
    ax.set_ylim(bottom=0)
    ax.set_title(f'{att} dB TX attenuation')
    ax.spines[['top','right']].set_visible(False)
    ax.grid(axis='y',alpha=.22)
axes[1].legend(loc='upper left',fontsize=8,frameon=False)
axes[0].set_ylabel('2.088 kHz amplitude, combined I/Q (ADC counts)')
fig.suptitle('915 MHz scanner receiver response to the powered tag',fontsize=14)
fig.savefig(out/'tag-control.png',dpi=175)


