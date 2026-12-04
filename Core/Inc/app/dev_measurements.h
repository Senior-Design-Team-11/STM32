#ifndef DEV_MEASUREMENTS_H
#define DEV_MEASUREMENTS_H
#include <stddef.h>
#include <stdint.h>

enum { DEV_IQ_SAMPLES = 128 };
typedef struct {
    int16_t sample[DEV_IQ_SAMPLES][2];
    int16_t mean[2];
    uint16_t span[2];
} DevIQTrace;

void DevIQ_Snapshot(DevIQTrace *trace, const int32_t sums[][2]);
void DevIQ_Draw(const DevIQTrace *live);
void DevPower_Format(char *text, size_t size, uint32_t sample, uint32_t reference);
#endif
