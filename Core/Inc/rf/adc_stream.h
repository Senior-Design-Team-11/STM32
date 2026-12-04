#ifndef ADC_STREAM_H
#define ADC_STREAM_H
#include <stdint.h>
#include <stdbool.h>

/* Shared foreground-only RF scratch. Streaming owns it until stopped. */
enum { RF_SCRATCH_PAIRS=5000, STREAM_HALF_PAIRS=2048 };
extern int16_t rf_scratch[2*RF_SCRATCH_PAIRS];
bool AdStream_Start(void);
void AdStream_Stop(void);
bool AdStream_Active(void);
bool AdStream_Fault(void);
uint32_t AdStream_Sequence(void);
const int16_t *AdStream_Half(uint32_t sequence);
bool AdStream_Stable(uint32_t sequence);
#endif
