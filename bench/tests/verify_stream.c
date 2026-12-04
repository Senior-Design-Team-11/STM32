/* Native end-to-end test of the streaming receive path, starting at SPI words. */
#include "stream_decode.h"
#include "bench_dsp.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    ToneFilter filter;
    ManchesterReader fast;
    IdReader slow;
    uint32_t us, noise;
    double phase;
    unsigned n, fast_frames, long_count;
    uint16_t fast_id;
    int16_t raw[2*8*HOP];
} Receiver;

static void tone(Receiver *r, double hz, unsigned pairs)
{
    while (pairs--) {
        r->noise=r->noise*1664525u+1013904223u;
        int noise=(int)(r->noise>>26)-32;
        r->phase+=6.28318530718*hz/333333.333333;
        if (r->phase>6.28318530718) r->phase-=6.28318530718;
        r->raw[r->n++]=(int16_t)(1800+noise+(hz ? 190*cos(r->phase) : 0));
        r->raw[r->n++]=(int16_t)(-2300-noise+(hz ? 85*sin(r->phase) : 0));
        if (r->n==2*8*HOP) {
            int32_t sum[HOP][2];
            r->n=0;
            stream_decimate(r->raw,sum,HOP);
            StreamTone t=classify(&r->filter,sum);
            r->us+=1536;
            if (manchester_sample(&r->fast,t.symbol,r->us,&r->fast_id)) ++r->fast_frames;
            pilot_load(r->long_count,sum,HOP);
            r->long_count+=HOP;
            if (r->long_count==N) {
                id_sample(&r->slow,pilot_finish().symbol,r->us/1000);
                r->long_count=0;
            }
        }
    }
}

static void fast_case(uint16_t id,unsigned pairs,double drift,bool bad_crc,bool dropout)
{
    Receiver r={0};
    tone_init(&r.filter);
    r.fast.previous=r.slow.level=-1;
    r.us=0xffff0000u; /* Frame straddles microsecond timer wrap. */
    uint32_t bits=((uint32_t)id<<16)|(id_crc(id)^(unsigned)bad_crc);
    tone(&r,0,1234+id%512);
    for (unsigned repeat=0;repeat<2;repeat++) {
        for (unsigned chip=0;chip<80;chip++) {
            unsigned high=chip<8 ? !(chip&1) : chip<16 ? chip<13 :
                          ((bits>>(31-(chip-16)/2))^(chip&1))&1u;
            double hz=high ? 3205.13 : 2136.75;
            tone(&r,dropout && chip>=31 && chip<39 ? 0 : hz/drift,(unsigned)(pairs*drift));
        }
    }
    tone(&r,0,2048);
    unsigned expected=bad_crc||dropout ? 0 : 2;
    if (r.fast_frames!=expected) fprintf(stderr,"ID %u, chips %u, drift %.3f: %u frames, expected %u\n",id,pairs,drift,r.fast_frames,expected);
    assert(r.fast_frames==expected && (!expected || r.fast_id==id) && !r.slow.frames);
}

static void legacy_case(void)
{
    Receiver r={0};
    r.fast.previous=r.slow.level=-1;
    tone_init(&r.filter);
    const uint16_t id=29162;
    uint32_t word=((uint32_t)id<<16)|id_crc(id);
    const unsigned unit=53248; /* 2048 tag ticks at 78 us each */
    tone(&r,2136.75,unit);
    tone(&r,3205.13,4*unit);
    tone(&r,2136.75,unit);
    for (unsigned k=0;k<32;k++) {
        tone(&r,3205.13,(word>>31 ? 2 : 1)*unit);
        tone(&r,2136.75,unit);
        word<<=1;
    }
    assert(r.slow.frames==1 && r.slow.id==id && r.fast_frames==0);
}

int main(void)
{
    spectrum_init();
    const uint16_t ids[]={2026,6769,420,1111,0,65535,29162};
    for (unsigned k=0;k<sizeof ids/sizeof *ids;k++) {
        fast_case(ids[k],3328,0.99,false,false);
        fast_case(ids[k],3328,1.01,false,false);
        fast_case(ids[k],6656,1,false,false);
    }
    fast_case(1111,3328,1,true,false);
    fast_case(2026,3328,1,false,true);
    legacy_case();
    puts("PASS: raw I/Q, 25/50 bit/s, seven IDs, drift, CRC rejection, signal dropout, timestamp wrap, legacy 29162");
    return 0;
}
