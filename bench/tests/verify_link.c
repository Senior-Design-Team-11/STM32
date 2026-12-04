/* Native regression test for the scanner's diagnostic decoder. */
#include "bench_link.h"
#include "bench_dsp.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static int16_t block[2*PAIRS];
static void feed(IdReader *reader,int high,unsigned duration,unsigned *ms)
{
    for (unsigned t=0;t<duration;t+=16) {
        id_sample(reader, high, *ms);
        *ms+=16;
    }
}
static void frame(IdReader *r,uint16_t id,int bad,unsigned *ms)
{
    uint32_t word=((uint32_t)id<<16) | (id_crc(id) ^ bad);
    feed(r,0,160,ms); feed(r,1,640,ms); feed(r,0,160,ms);
    for (int i=31;i>=0;--i) {
        feed(r,1,(word & (1UL<<i))?320:160,ms); feed(r,0,160,ms);
    }
}
int main(void)
{
    spectrum_init();
    for(int s=0;s<2;++s) {
        for(unsigned i=0;i<PAIRS;++i) {
            block[2*i]=(int16_t)(400+80*sin(6.2831853*(s?3120:2080)*i/RATE));
            block[2*i+1]=-250;
        }
        Pilot p=measure(block);
        assert(p.symbol==s);
        if(!s) assert(fabsf(p.freq-2080)<30 && p.snr>15);
    }
    memset(block,0,sizeof block);
    assert(measure(block).symbol==-1);
    IdReader r={.level=-1}; unsigned ms=0;
    assert(id_crc(0)==0x1d0f);
    frame(&r,0,0,&ms); assert(r.frames==1 && r.id==0);
    frame(&r,65535,0,&ms); assert(r.frames==2 && r.id==65535);
    frame(&r,101,0,&ms); assert(r.frames==3 && r.id==101);
    frame(&r,101,1,&ms); assert(r.frames==3 && r.rejected==1);
    const uint16_t demo[]={2026,6769,420,1111};
    for(unsigned k=0;k<4;++k) {
        frame(&r,demo[k],0,&ms);
        assert(r.frames==4+k && r.id==demo[k]);
    }
    puts("PASS: four demo IDs (2026, 6769, 420, 1111)");
    puts("PASS: pilot, second tone, silence, ID 0 / 101 / 65535, corrupted CRC");
    return 0;
}
