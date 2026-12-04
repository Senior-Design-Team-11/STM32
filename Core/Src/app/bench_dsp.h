#ifndef BENCH_DSP_H
#define BENCH_DSP_H
#include <math.h>
#include <stdint.h>
/* Boxcar decimation by eight after sampling, then Hann-windowed Goertzel
 * projections. The estimate is an in-band tone/noise ratio in ADC counts. */
enum { PAIRS = 4096, N = PAIRS/8, RATE = 333333 };
typedef struct { float freq, snr, high_snr; int symbol; float pilot_power; } Pilot;
static float samples[2][N], window[N];
static void spectrum_init(void)
{
    for (unsigned k=0;k<N;++k) window[k]=0.5f-0.5f*cosf(6.2831853f*k/(N-1));
}
static float power(float f)
{
    float coef=2*cosf(6.2831853f*f/(RATE/8.0f));
    float p=0;
    for (unsigned ch=0;ch<2;++ch) {
        float a=0,b=0;
        for (unsigned k=0;k<N;++k) {
            float next=samples[ch][k]+coef*a-b;
            b=a; a=next;
        }
        p+=a*a+b*b-coef*a*b;
    }
    return fmaxf(0,p);
}
static Pilot measure(const int16_t *iq)
{
    for (unsigned ch=0;ch<2;++ch) {
        float mean=0;
        for (unsigned k=0;k<N;++k) {
            int32_t sum=0;
            for (unsigned j=0;j<8;++j) sum+=iq[(8*k+j)*2+ch];
            samples[ch][k]=(float)sum;
            mean+=sum;
        }
        mean/=N;
        for (unsigned k=0;k<N;++k) samples[ch][k]=(samples[ch][k]-mean)*window[k];
    }
    float low=0, high=0, best=2000;
    for (int f=1900;f<=2250;f+=25) {
        float p=power(f);
        if (p>low) { low=p; best=(float)f; }
    }
    for (int f=2950;f<=3400;f+=25) high=fmaxf(high,power(f));
    float noise=(power(1150)+power(1350)+power(1550)+power(2600)+power(3650)+power(4050))/6;
    float snr=10*log10f((low+1e-9f)/(noise+1e-9f));
    float high_snr=10*log10f((high+1e-9f)/(noise+1e-9f));
    int symbol=-1;
    if (snr>=5 && low>2*high) symbol=0;
    if (high_snr>=5 && high>2*low) symbol=1;
    return (Pilot){best,snr,high_snr,symbol,low};
}
#endif
