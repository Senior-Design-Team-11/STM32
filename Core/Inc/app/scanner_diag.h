#ifndef SCANNER_DIAG_H
#define SCANNER_DIAG_H
#include <stdbool.h>
#include <stdint.h>

void Scanner_ServiceReceiver(void);
void Bench_Enter(void);
void Bench_Leave(void);
void Bench_Stop(void);
bool Bench_Press(int16_t x, int16_t y); /* true requests Home */
void Bench_Update(void);
bool Bench_TakeNavigation(bool on_home, bool in_dev);
bool Scanner_InDeveloperMenu(void);
typedef struct {
    bool running, detected, lost, level_ready;
    uint8_t id_bits;
    int level_dbfs;
    int estimated_cm;  /* Zero until a recent pilot-power window qualifies. */
    bool reference_ready;
    int reference_dbfs;
    float bearing;  /* negative while awaiting a measured bearing */
} TargetStatus;
bool Target_Start(uint16_t id, bool locate);
TargetStatus Target_Poll(void);
float Target_Bearing(void);
void Target_Stop(void);
bool Scanner_TargetActive(void);
#endif
