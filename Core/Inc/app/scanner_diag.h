#ifndef SCANNER_DIAG_H
#define SCANNER_DIAG_H
#include <stdbool.h>
#include <stdint.h>

// the dev menu functions scanner.c calls these (code is in scanner_diag.c)

// open the dev menu draw it and make sure rf starts off
void Bench_Enter(void);
// leave the dev menu rf off and stop its clock
void Bench_Leave(void);
// rf off right now (rf_test uses this when the laptop says all off)
void Bench_Stop(void);
// handle a tap returns true if HOME was tapped
bool Bench_Press(int16_t x, int16_t y);
// runs every loop while in the dev menu this is where the tag id loop lives
void Bench_Update(void);
// did the laptop ask over swd to open the dev menu or go home
bool Bench_TakeNavigation(bool on_home, bool in_dev);
// true while the dev menu is showing (code is in scanner.c)
bool Scanner_InDeveloperMenu(void);
#endif
