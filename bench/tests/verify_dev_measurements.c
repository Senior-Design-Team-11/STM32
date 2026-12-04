/* Run on a host with the TFT driver mocked. No board access. */
#include "dev_measurements.h"
#include "ili9341.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned trace_columns;
void ILI9341_FillRect(int16_t x,int16_t y,int16_t w,int16_t h,uint16_t color)
{
    assert(x>=0 && y>=87 && x+w<=320 && y+h<=197);
    if (color==ILI9341_CYAN || color==ILI9341_YELLOW) ++trace_columns;
}

void ILI9341_DrawString(int16_t x,int16_t y,const char *s,uint16_t color,uint8_t scale)
{
    (void)color;
    assert(x>=0 && y>=87 && y+7*scale<197 && s[0]);
}

int main(void)
{
    int32_t sums[DEV_IQ_SAMPLES][2];
    for (unsigned k=0;k<DEV_IQ_SAMPLES;++k) {
        sums[k][0]=8*((k&1) ? -90 : -110);
        sums[k][1]=8*((k&1) ? 300 : 100);
    }
    DevIQTrace trace;
    DevIQ_Snapshot(&trace,sums);
    assert(trace.mean[0]==-100 && trace.mean[1]==200);
    assert(trace.span[0]==20 && trace.span[1]==200);
    DevIQ_Draw(&trace);
    assert(trace_columns==2*DEV_IQ_SAMPLES);
    char text[64];
    DevPower_Format(text,sizeof text,938,938); assert(strstr(text,"+0.0 dB"));
    DevPower_Format(text,sizeof text,702,938); assert(strstr(text,"-10.0 dB"));
    DevPower_Format(text,sizeof text,65535,938); assert(strstr(text,"UNAVAILABLE"));
    puts("PASS: paired signed I/Q, common trace scale and bounds, detector reference, delta dB and ADC error");
}
