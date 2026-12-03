"""Nominal two-node baseband model. Unit input = rectified current times R4."""
import csv
from pathlib import Path
import numpy as np
from scipy.linalg import expm
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
out=Path(__file__).resolve().parent
r4,c3,r6,c7=470e3,4.7e-12,10e6,33e-12
def model(cap):
    return np.array([[-(1/r4+1/r6)/cap,1/(r6*cap)],[1/(r6*c7),-1/(r6*c7)]])
def gain(f,cap):
    s=2j*np.pi*f
    return abs(s*r6*c7/(1+s*(r4*cap+r6*c7+r4*c7)+s*s*r4*cap*r6*c7))
def differential(f,portion):
    a=model(c3)
    half=.5/f
    e=expm(a*half)
    one=np.ones(2)
    # Periodic 0/1 forcing gives a complementary state in the second half.
    start=np.linalg.solve(np.eye(2)+e,e@one)
    x=one+expm(a*(portion*half))@(start-one)
    return x[0]-x[1]
rates=[1000,6000,10000,20000,25000,50000]
fpeak=1/(2*np.pi*np.sqrt(r4*c3*r6*c7))
print('loaded poles Hz',np.sort(-np.linalg.eigvals(model(c3))/(2*np.pi)), 'peak Hz',fpeak)
with (out/'screening.csv').open('w',newline='') as f:
    w=csv.writer(f);w.writerow(['Hz','half_us','sinusoidal_gain','dB_re_model_peak','mid_high_diff_fraction','end_high_diff_fraction'])
    for hz in rates:
        g=gain(hz,c3); row=[hz,5e5/hz,g,20*np.log10(g/gain(fpeak,c3)),differential(hz,.5),differential(hz,1)]
        print(' '.join(f'{x:.4g}' for x in row));w.writerow(row)
fig,axs=plt.subplots(1,2,figsize=(10,3.6),layout='constrained')
freq=np.geomspace(150,2e5,500)
for cap,style,label in [(c3,'-','Nominal BOM'),(c3+5e-12,'--','With 5 pF extra at C3 (illustrative)')]:
    axs[0].semilogx(freq/1000,20*np.log10(gain(freq,cap)),style,label=label)
axs[0].set(xlabel='Envelope frequency (kHz)',ylabel='Differential gain (dB re DC input scale)',title='Sinusoidal envelope');axs[0].legend(fontsize=8)
for hz in [1000,10000,50000]:
    t=np.linspace(0,1,250)
    axs[1].plot(t*100,[differential(hz,x) for x in t],label=f'{hz/1000:g} kHz')
axs[1].axhline(0,color='gray',lw=.7)
axs[1].set(xlabel='Progress through high half-cycle (%)',ylabel='(U2 pin 3 − pin 4) / input step',title='50% duty square wave, periodic state')
axs[1].legend(fontsize=8)
for ax in axs: ax.spines[['top','right']].set_visible(False);ax.grid(alpha=.2)
fig.savefig(out/'tag-slicer-response.png',dpi=165)
