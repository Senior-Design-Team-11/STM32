import json
import datetime as dt
from pathlib import Path
import numpy as np
import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator

out=Path(__file__).resolve().parent
samples=[json.loads(line) for line in (out/'samples.jsonl').read_text().splitlines()]
labels={'id-cw-A':'ID · original position','pilot-cw-A':'Pilot · original position','quiet-cw-A':'Quiet · original position','id-cw-B':'ID · second position','pilot-cw-B':'Pilot · second position','quiet-cw-B':'Quiet · second position'}
def selection(label,mode):
    return [s for s in samples if s['label']==label and s['mode']==mode]
def elapsed(rows):
    start=dt.datetime.fromisoformat(rows[0]['time'])
    return np.array([(dt.datetime.fromisoformat(s['time'])-start).total_seconds() for s in rows])
def raw_iq(label):
    p=out/(label+'-ring.bin')
    meta=json.loads(p.with_suffix('.json').read_text())
    words=np.fromfile(p,'<i2')
    offset=(-meta['ndtr'])%len(words)
    # After an odd final word, omit the incomplete pairs on either side of the wrap.
    if offset&1:
        ordered=np.concatenate((words[offset+1:],words[:offset-1]))
    else: ordered=np.roll(words,-offset)
    return ordered.reshape(-1,2)[:,::-1].astype(float)
def spectrum(x):
    x=x-x.mean(axis=0)
    w=np.hanning(len(x))
    a=np.abs(np.fft.rfft(x*w[:,None],n=32768,axis=0))*2/w.sum()
    return np.fft.rfftfreq(32768,3e-6),a
summary={}
for label in labels:
    mode=2 if label.startswith('id-') else 1
    rows=selection(label,mode)
    if not rows:continue
    f=np.array([s['tone_hz'] for s in rows]);snr=np.array([s['snr_x10']/10 for s in rows])
    summary[label]=dict(samples=len(rows),seconds=round(elapsed(rows)[-1],2),
        snr_q25_median_q75_db=np.percentile(snr,[25,50,75]).round(2).tolist(),
        range_db=[min(snr),max(snr)],locked_snapshots=sum(s['pilot_confirmed'] for s in rows),
        common_hz=int(np.unique(f,return_counts=True)[0][np.argmax(np.unique(f,return_counts=True)[1])]),
        new_frames=rows[-1]['frames'],id=rows[-1]['id'],max_bits=max(s['id_bits'] for s in rows),
        missed_halves=rows[-1]['missed_halves'],new_dma_faults=rows[-1]['dma_faults']-next(s['dma_faults'] for s in samples if s['label']==label+'-before'))
    if (out/(label+'-ring.bin')).exists():
        x=raw_iq(label);freq,a=spectrum(x);sel=(freq>=1900)&(freq<=2250)
        peak=np.flatnonzero(sel)[np.argmax((a[sel]**2).sum(1))]
        summary[label].update(snapshot_combined_peak_hz=int(round(freq[peak])),snapshot_iq_peak_counts=np.round(a[peak],3).tolist(),snapshot_mean_counts=x.mean(0).round(2).tolist(),snapshot_pp_counts=np.ptp(x,axis=0).tolist())
print(json.dumps(summary,indent=2))
(out/'summary.json').write_text(json.dumps(summary,indent=2))
fig,axs=plt.subplots(3,1,figsize=(9.0,9.2),layout='constrained')
colors={'A':'#007586','B':'#ac461c'}
for label in labels:
    if label not in summary:continue
    pos=label[-1];mode=2 if label.startswith('id-') else 1;rows=selection(label,mode)
    if mode==2:
        axs[0].step(elapsed(rows),[v['frames'] for v in rows],where='post',label=labels[label],color=colors[pos])
    else:
        axs[1].plot(elapsed(rows),[v['snr_x10']/10 for v in rows],label=labels[label],color=colors[pos],linestyle='--' if label.startswith('quiet') else '-',linewidth=1.25,alpha=.65 if label.startswith('quiet') else 1)
for label,style in [('pilot-cw-B','-'),('quiet-cw-B','--')] if 'quiet-cw-B' in summary else [('pilot-cw-A','-'),('quiet-cw-A','--')]:
    if label not in summary:continue
    f,a=spectrum(raw_iq(label));sel=(f>=1100)&(f<=3800)
    for ch,c in enumerate(['#a64717','#00626e']):
        axs[2].plot(f[sel]/1000,a[sel,ch],color=c,ls=style,label=f'{"IQ"[ch]} · '+labels[label],linewidth=1.25)
for ax in axs:
    ax.legend(frameon=False,fontsize=8,ncol=2);ax.spines[['top','right']].set_visible(False);ax.grid(axis='y',alpha=.2)
axs[0].set(title='CRC-valid Kathleen frames',xlabel='Time since first status sample (s)',ylabel='Decoded frames');axs[0].yaxis.set_major_locator(MaxNLocator(integer=True))
axs[1].set(title='Live scanner pilot-to-reference-bin power ratio',xlabel='Time since first status sample (s)',ylabel='Firmware SNR (dB)')
axs[2].set(title='One stopped ADC buffer per condition · 12.29 ms Hann window',ylabel='Peak amplitude (ADC counts)',xlabel='Baseband frequency (kHz)')
fig.savefig(out/'receiver-comparison.png',dpi=155)
