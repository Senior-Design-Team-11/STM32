#ifndef BENCH_DSP_H
#define BENCH_DSP_H
#include <math.h>
#include <stdint.h>

//tone detection

// this is the TAG DETECTION file the one that actually works on the board
// every capture it answers one question is the tags low tone there or the high tone or neither
// how it works
//   1 squish the samples down by 8 (add up groups of 8) so theres less math to do
//   2 subtract the average to get rid of the dc carrier leakage then apply a hann window
//   3 use goertzel filters to check how much energy is at specific freqs (way cheaper than a full fft)
//   4 compare the tone energy to the noise energy to get an snr in dB and decide which tone won
// bench_link.h then takes those tone decisions and turns the timing into bits and an id

// PAIRS = how many I/Q sample pairs we grab per capture (4096 at 333khz is about 12ms of signal)
// N = how many samples are left after squishing by 8 (512)
// RATE = adc sample rate 333333 per second (the design said 500k but the spi couldnt keep up)
enum { PAIRS = 4096, N = PAIRS/8, RATE = 333333 };

// what one measurement gives back
//   freq = which freq in the low band was strongest (the tags low tone drifts so this tells you where it is)
//   snr = how strong the low tone is vs noise in dB
//   high_snr = same thing for the high tone
//   symbol = the decision 0 means low tone 1 means high tone -1 means cant tell
typedef struct { float freq, snr, high_snr; int symbol; } Pilot;

// samples[0] is I and samples[1] is Q after squishing and window is the hann window shape
// static so they live in normal ram instead of eating the stack
static float samples[2][N], window[N];

// builds the hann window once (scanner_diag calls this when the dev menu opens)
// its a smooth bump shape 0 at the edges 1 in the middle so the start and end of a capture dont cause fake freqs
static void spectrum_init(void)
{
    for (unsigned k=0;k<N;++k) window[k]=0.5f-0.5f*cosf(6.2831853f*k/(N-1));
}

// goertzel filter measures how much energy is at exactly freq f
// does it for I and Q and ADDS them together so even if one channel is dead (like our I rn) the other still works
static float power(float f)
{
    // the goertzel coefficient for freq f the sample rate here is RATE/8 since we squished by 8 (about 41.7khz)
    float coef=2*cosf(6.2831853f*f/(RATE/8.0f));
    float p=0;
    // ch 0 is I ch 1 is Q
    for (unsigned ch=0;ch<2;++ch) {
        // a and b are the filters memory (the last 2 outputs)
        float a=0,b=0;
        for (unsigned k=0;k<N;++k) {
            // the goertzel step new = sample + coef*last - one before that
            float next=samples[ch][k]+coef*a-b;
            b=a; a=next;
        }
        // turns the last 2 outputs into the energy at freq f and adds this channels share
        p+=a*a+b*b-coef*a*b;
    }
    // rounding can make it a tiny bit negative so clamp at 0
    return fmaxf(0,p);
}

//tag detection
// the main detection function runs once per capture
// iq is the raw adc data laid out I0 Q0 I1 Q1 and so on
static Pilot measure(const int16_t *iq)
{
    // step 1 and 2 squish clean up and window each channel
    for (unsigned ch=0;ch<2;++ch) {
        float mean=0;
        for (unsigned k=0;k<N;++k) {
            // add up 8 samples in a row (boxcar) this averages out noise and cuts the data 8x
            // iq[(8*k+j)*2+ch] picks out just I (ch 0) or just Q (ch 1) from the interleaved data
            int32_t sum=0;
            for (unsigned j=0;j<8;++j) sum+=iq[(8*k+j)*2+ch];
            samples[ch][k]=(float)sum;
            mean+=sum;
        }
        mean/=N;
        // subtract the average (kills the dc from carrier leakage) then multiply by the window
        for (unsigned k=0;k<N;++k) samples[ch][k]=(samples[ch][k]-mean)*window[k];
    }

    // step 3 check the freqs
    // low = strongest energy in the low band high = strongest in the high band best = which low freq won
    float low=0, high=0, best=2000;
    // each goertzel check is about 81hz wide (41.7khz / 512 samples) so 25hz steps overlap and the tone cant slip between them
    // low tone band 1900 to 2250 hz in 25hz steps the tag aims for about 2137hz but its clock isnt exact
    for (int f=1900;f<=2250;f+=25) {
        float p=power(f);
        if (p>low) { low=p; best=(float)f; }
    }
    // high tone band 2950 to 3400 hz the tag aims for about 3205hz
    for (int f=2950;f<=3400;f+=25) high=fmaxf(high,power(f));
    // 2600 sits between the low and high bands the rest are below or above both so none of them land on a tag tone
    // noise level = average energy at 6 freqs where theres no tag tone so we know what nothing looks like
    float noise=(power(1150)+power(1350)+power(1550)+power(2600)+power(3650)+power(4050))/6;

    // step 4 snr in dB = how many times stronger than noise on a log scale
    // the 1e-9 is just so we never do log of 0 or divide by 0
    float snr=10*log10f((low+1e-9f)/(noise+1e-9f));
    float high_snr=10*log10f((high+1e-9f)/(noise+1e-9f));

    // THE DECISION start at -1 (cant tell)
    int symbol=-1;
    // 5dB = about 3x the noise power   2x = about 3dB so one tone has to clearly beat the other
    // low tone wins if its at least 5dB over noise AND more than 2x the high tone
    if (snr>=5 && low>2*high) symbol=0;
    // high tone wins if its at least 5dB over noise AND more than 2x the low tone
    if (high_snr>=5 && high>2*low) symbol=1;
    // both rules cant be true at once so theres never a tie
    return (Pilot){best,snr,high_snr,symbol};
}
#endif
