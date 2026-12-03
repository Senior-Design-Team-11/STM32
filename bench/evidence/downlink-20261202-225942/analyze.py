import json, sys, csv
from pathlib import Path
from collections import defaultdict, Counter
from statistics import median
from datetime import datetime
import matplotlib.pyplot as plt

p=Path(sys.argv[1])
rows=[json.loads(s) for s in (p/'tag.jsonl').read_text(encoding='utf-8-sig').splitlines() if s.strip()]
cue=datetime.fromisoformat((p/'cue.txt').read_text(encoding='utf-8-sig').strip()).timestamp()
idx0=rows[0]['windows']
dt=(datetime.fromisoformat(rows[-1]['time']).timestamp()-datetime.fromisoformat(rows[0]['time']).timestamp())/(rows[-1]['ticks']-rows[0]['ticks'])
anchor=median(datetime.fromisoformat(r['time']).timestamp() - (r['ticks']-idx0*1280)*dt for r in rows)
obs=defaultdict(list)
for r in rows:
    n=r['windows']
    for i,v in enumerate(r['rises_per_100ms'], n-len(r['rises_per_100ms'])):
        if i>=idx0: obs[i].append(v)
series=[(i,anchor+((i-idx0)+.5)*1280*dt-cue,Counter(v).most_common(1)[0][0]) for i,v in sorted(obs.items())]
with (p/'pb4-windows.csv').open('w',newline='') as f:
    w=csv.writer(f); w.writerow(['window','seconds_from_tap_cue','rising_edges']); w.writerows(series)
bursts=[]
for i,t,v in series:
    if v>0:
        if not bursts or i-bursts[-1][-1][0]>1: bursts.append([])
        bursts[-1].append((i,t,v))
print('samples',len(rows),'s/window',round(dt*1280,5),'baseline windows, edges',sum(t<0 for _,t,_ in series),sum(v for _,t,v in series if t<0),'edge delta',rows[-1]['edges']-rows[0]['edges'])
print('active intervals (s from cue, total edges, peak edges/window)',[(round(g[0][1],2),sum(a[2] for a in g),max(a[2] for a in g)) for g in bursts][:75])
print('max',max(v for _,_,v in series),'vdd range',[min(r['vdd_mv'] for r in rows),max(r['vdd_mv'] for r in rows)],'ADC errors',rows[-1]['adc_errors'])
fig,ax=plt.subplots(figsize=(9,3.3),layout='constrained')
ax.bar([t for _,t,_ in series],[v for _,_,v in series],width=dt*1280, color='#216c83')
ax.axvline(0,color='#a45524',linestyle='--',label='Cue to tap AM')
ax.set_ylim(0,max(105,max(v for _,_,v in series)*1.12));ax.set(xlabel='Seconds from operator cue',ylabel='PB4 rising edges / 100 ms',title='915 MHz downlink test on externally powered tag')
ax.legend(frameon=False);ax.spines[['top','right']].set_visible(False);fig.savefig(p/'pb4-downlink.png',dpi=175)
