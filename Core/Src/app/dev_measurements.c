#include "dev_measurements.h"
#include "ili9341.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

void DevIQ_Snapshot(DevIQTrace *trace, const int32_t sums[][2])
{
    /* The ADC stream supplies sums of eight signed samples per channel. */
    for (unsigned ch = 0; ch < 2; ++ch) {
        int low = INT16_MAX, high = INT16_MIN, total = 0;
        for (unsigned k = 0; k < DEV_IQ_SAMPLES; ++k) {
            int value = sums[k][ch] / 8;
            trace->sample[k][ch] = (int16_t)value;
            total += value;
            if (value < low) low = value;
            if (value > high) high = value;
        }
        trace->mean[ch] = (int16_t)(total / DEV_IQ_SAMPLES);
        trace->span[ch] = (uint16_t)(high - low);
    }
}

void DevIQ_Draw(const DevIQTrace *live)
{
    /* Display writes yield to the receiver. Keep one coherent snapshot for
     * both traces and the same vertical scale on both axes. */
    DevIQTrace frame = *live;
    int peak = 1;
    for (unsigned k = 0; k < DEV_IQ_SAMPLES; ++k)
        for (unsigned ch = 0; ch < 2; ++ch) {
            int magnitude = abs(frame.sample[k][ch] - frame.mean[ch]);
            if (magnitude > peak) peak = magnitude;
        }

    ILI9341_FillRect(0,87,320,106,ILI9341_BLACK);
    for (unsigned ch = 0; ch < 2; ++ch) {
        int center = 110 + 42*(int)ch;
        uint16_t color = ch == 0 ? ILI9341_CYAN : ILI9341_YELLOW;
        ILI9341_DrawString(4,center-4,ch == 0 ? "I" : "Q",color,2);
        int previous_y = center;
        for (unsigned k = 0; k < DEV_IQ_SAMPLES; ++k) {
            int y = center - 19*(frame.sample[k][ch] - frame.mean[ch])/peak;
            int top = k && previous_y < y ? previous_y : y;
            ILI9341_FillRect(26+2*k,top,2,k ? abs(previous_y-y)+1 : 1,color);
            previous_y=y;
        }
    }
    char scale[48];
    snprintf(scale,sizeof scale,"3.072 ms   shared +/- %d counts AC",peak);
    ILI9341_DrawString(5,179,scale,ILI9341_WHITE,1);
}

void DevPower_Format(char *text, size_t size, uint32_t sample, uint32_t reference)
{
    if (sample > 4095 || reference > 4095) {
        snprintf(text,size,"FORWARD DETECTOR UNAVAILABLE");
        return;
    }
    /* LT5538 typical slope at 880 MHz is 19 mV/dB. The coupler loss
     * cancels for a difference at the same frequency and reference plane. */
    const float mv_per_count = 3300.0f/4095.0f;
    int tenths = (int)lroundf(((int)sample-(int)reference)*mv_per_count*10.0f/19.0f);
    snprintf(text,size,"FWD CHANGE %c%d.%d dB (est)",tenths<0 ? '-' : '+',
             abs(tenths)/10,abs(tenths)%10);
}
