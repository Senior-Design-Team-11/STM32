#ifndef STREAM_DECODE_H
#define STREAM_DECODE_H
#include "bench_link.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* 512 raw I/Q pairs per hop, summed by eight. A 128-point Hann window
 * spans 3.072 ms and overlaps the preceding window by half. */
enum { HOP=64, WINDOW=128, TONES=11 };
typedef struct { float freq,snr,high_snr; int symbol; float pilot_power; } StreamTone;
typedef struct {
    float samples[2][WINDOW], hann[WINDOW], coef[TONES];
    unsigned hops;
} ToneFilter;
static const unsigned frequencies[TONES]={2000,2075,2150,2225,3050,3200,3350,1100,1400,3800,4200};

static inline void stream_decimate(const volatile int16_t *src, int32_t block[][2], unsigned count)
{
    for (unsigned k=0;k<count;k++) {
        int32_t i=0,q=0;
        for (unsigned j=0;j<8;j++) {
            q+=*src++; /* AD7380 A */
            i+=*src++; /* AD7380 B */
        }
        block[k][0]=i; block[k][1]=q;
    }
}

static inline void tone_init(ToneFilter *f)
{
    memset(f,0,sizeof *f);
    for (unsigned i=0;i<WINDOW;i++) f->hann[i]=0.5f-0.5f*cosf(6.2831853f*i/(WINDOW-1));
    for (unsigned i=0;i<TONES;i++) f->coef[i]=2*cosf(6.2831853f*frequencies[i]/(333333.33f/8));
}

static inline StreamTone classify(ToneFilter *f,const int32_t input[HOP][2])
{
    float power[TONES]={0};
    for (unsigned ch=0;ch<2;ch++) {
        float *x=f->samples[ch], weighted[WINDOW], mean=0;
        memmove(x,x+HOP,HOP*sizeof *x);
        for (unsigned i=0;i<HOP;i++) x[HOP+i]=(float)input[i][ch];
        for (unsigned i=0;i<WINDOW;i++) mean+=x[i];
        mean/=WINDOW;
        for (unsigned i=0;i<WINDOW;i++) weighted[i]=(x[i]-mean)*f->hann[i];
        for (unsigned j=0;j<TONES;j++) {
            float a=0,b=0,c=f->coef[j];
            for (unsigned i=0;i<WINDOW;i++) {
                float next=weighted[i]+c*a-b;
                b=a; a=next;
            }
            power[j]+=fmaxf(0,a*a+b*b-c*a*b);
        }
    }
    unsigned peak=0;
    for (unsigned j=1;j<4;j++) if (power[j]>power[peak]) peak=j;
    float low=power[peak], high=fmaxf(power[4],fmaxf(power[5],power[6]));
    float noise=(power[7]+power[8]+power[9]+power[10])*0.25f+1e-6f;
    float snr=10*log10f((low+1e-6f)/noise), hs=10*log10f((high+1e-6f)/noise);
    int symbol=-1;
    if (++f->hops>=2) {
        if (snr>=5 && low>2*high) symbol=0;
        if (hs>=5 && high>2*low) symbol=1;
    }
    return (StreamTone){frequencies[peak],snr,hs,symbol,low};
}

typedef struct {
    int previous,first;
    uint32_t edge,center,half,word;
    unsigned chips;
    bool synced;
} ManchesterReader;

/* Header ends with five high chips followed by three low chips. Sample
 * centers follow that falling edge. Each mandatory mid-bit transition nudges
 * the clock to track independent oscillator drift over the payload. */
static inline bool manchester_sample(ManchesterReader *r,int level,uint32_t us,uint16_t *id)
{
    if (r->synced && (int32_t)(us-r->center)>(int32_t)(r->half/3)) r->synced=false;
    if (level<0) return false;
    if (level!=r->previous) {
        uint32_t width=us-r->edge;
        if (!r->synced && level==0 && r->previous==1) {
            uint32_t half=width>=44000 && width<=56000 ? 10000 :
                          width>=90000 && width<=110000 ? 20000 : 0;
            if (half) {
                r->synced=true; r->half=half; r->chips=0; r->word=0;
                r->center=us+3*half+half/2;
            }
        } else if (r->synced && !r->chips && level==1 && width<5*r->half/2) {
            r->synced=false; /* delimiter low was cut short */
        } else if (r->synced && (r->chips&1u)) {
            int32_t error=(int32_t)(us-(r->center-r->half/2));
            if (error>-(int32_t)(r->half/3) && error<(int32_t)(r->half/3)) r->center+=error/2;
        }
        r->edge=us; r->previous=level;
    }
    if (!r->synced || (int32_t)(us-r->center)<0) return false;
    if (us-r->center>r->half/3) { r->synced=false; return false; }
    r->center+=r->half;
    if (!(r->chips++&1u)) { r->first=level; return false; }
    if (r->first==level) { r->synced=false; return false; }
    r->word=(r->word<<1)|(unsigned)r->first;
    if (r->chips!=64) return false;
    r->synced=false;
    uint16_t candidate=(uint16_t)(r->word>>16);
    if (id_crc(candidate)!=(uint16_t)r->word) return false;
    *id=candidate;
    return true;
}
#endif
