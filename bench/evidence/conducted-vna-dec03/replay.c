/* RAM-only bench test. Run with RF off. Results are read back over SWD. */
#include "stream_decode.h"
#include "bench_dsp.h"
#include "loc_track.h"

typedef struct {
    uint32_t magic, complete, cases, errors;
    uint32_t received[5], frames[5];
    int32_t pilot_snr_x10[8],pilot_hz[8],bearing_x10[5];
} ReplayResult;
volatile ReplayResult results __attribute__((section(".report")));
static ToneFilter filter;
static int16_t sine_table[256];
static int16_t raw[2*8*HOP];
static int32_t decimated[HOP][2];

void replay_start(void)
{
    __asm volatile("cpsid i");
    results=(ReplayResult){.magic=0x52504c59};
    for (unsigned p=0;p<256;p++)
        sine_table[p]=(int16_t)lroundf(110*sinf(6.2831853f*p/256));
    const uint16_t ids[]={2026,6769,420,1111,2026};
    for (unsigned test=0;test<5;test++) {
        ManchesterReader reader={.previous=-1};
        uint32_t phase=0,us=0,noise=2026;
        unsigned written=0;
        tone_init(&filter);
        uint32_t word=((uint32_t)ids[test]<<16)|id_crc(ids[test]);
        if (test==4) word^=1;
        for (unsigned frame=0;frame<2;frame++) {
            for (unsigned chip=0;chip<80;chip++) {
                unsigned high=chip<8 ? !(chip&1u) : chip<16 ? chip<13 :
                              ((word>>(31-(chip-16)/2))^(chip&1u))&1u;
                uint32_t step=high ? 41297700 : 27531800;
                for (unsigned pair=0;pair<3328;pair++) {
                    phase+=step;
                    noise=noise*1664525u+1013904223u;
                    int n=(int)(noise>>27)-16;
                    raw[written++]=300+sine_table[phase>>24]+n;
                    raw[written++]=-800+sine_table[((phase>>24)+64u) & 255u]/2-n;
                    if (written!=2*8*HOP) continue;
                    written=0;
                    stream_decimate(raw,decimated,HOP);
                    StreamTone chip_tone=classify(&filter,decimated);
                    uint16_t found;
                    us+=1536;
                    if (manchester_sample(&reader,chip_tone.symbol,us,&found)) {
                        results.received[test]=found;
                        ++results.frames[test];
                    }
                }
            }
        }
        bool valid=test<4 ? results.frames[test]==2 && results.received[test]==ids[test]
                          : results.frames[test]==0;
        if (!valid) ++results.errors;
        ++results.cases;
    }
    spectrum_init();
    const int16_t *archive=(const int16_t *)0x20022000;
    for (unsigned i=0;i<8;i++) {
        Pilot p=measure(archive+2*PAIRS*i);
        results.pilot_snr_x10[i]=(int32_t)lroundf(10*p.snr);
        results.pilot_hz[i]=(int32_t)p.freq;
    }
    const float directions[]={0,45,110,235,355};
    for (unsigned trial=0;trial<5;trial++) {
        loc_cfg_t cfg;
        loc_track_t tracker;
        loc_estimate_t estimate;
        loc_default_cfg(&cfg);
        loc_init(&tracker,&cfg);
        for (int k=0;k<73;k++) {
            float heading=fmodf(directions[trial]+270+2.5f*k,360);
            float lobe=cosf((heading-directions[trial])*0.01745329f);
            float amp=0.1f+fmaxf(0,lobe)*fmaxf(0,lobe);
            loc_add_strength(&tracker,k*25,heading,amp,50);
        }
        loc_estimate(&tracker,1800,&estimate);
        results.bearing_x10[trial]=estimate.bearing_valid ? lroundf(estimate.bearing_deg*10) : -1;
    }
    results.complete=1;
    for (;;) __asm volatile("nop");
}
