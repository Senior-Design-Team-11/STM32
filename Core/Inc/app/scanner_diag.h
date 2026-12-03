#ifndef SCANNER_DIAG_H
#define SCANNER_DIAG_H
#include <stdbool.h>
#include <stdint.h>

void Bench_Enter(void);
void Bench_Leave(void);
void Bench_Stop(void);
bool Bench_Press(int16_t x, int16_t y); /* true requests Home */
void Bench_Update(void);
bool Bench_TakeNavigation(bool on_home, bool in_dev);
bool Scanner_InDeveloperMenu(void);
#endif
