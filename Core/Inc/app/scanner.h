#ifndef SCANNER_H
#define SCANNER_H

#include "main.h"

/* Name shown at the top of the home screen */
#define SCANNER_PROJECT_NAME  "CTRL+RF"

/* A rectangular on-screen button */
typedef struct
{
    int16_t     x;          /* top-left corner */
    int16_t     y;
    int16_t     w;          /* size */
    int16_t     h;
    const char *label;
    uint16_t    color;      /* RGB565 fill color */
} UI_Button;

/*
 * Set up the touchscreen and draw the home screen.
 * Call once after ILI9341_Init().
 * Returns HAL_OK if the touch controller was found.
 */
HAL_StatusTypeDef Scanner_Init(void);

/*
 * Check for touches and respond to them.
 * Call this over and over from the main loop.
 */
void Scanner_Update(void);
const char *Scanner_TagName(uint16_t id);
void Scanner_DrawArrow(int16_t angle, int16_t center_x, int16_t center_y);

/*
 * Update the "Finding" screen with live tracking data.
 *
 * angle_deg       : arrow direction, 0 = up, 90 = right
 * distance_tenths : distance in tenths of a foot (23 = 2.3 ft)
 * signal_pct      : signal / confidence level, 0 - 100
 */
void Scanner_SetFindingInfo(int16_t angle_deg, uint16_t distance_tenths,
                            uint8_t signal_pct);

/* Draw a button on the screen */
void UI_DrawButton(const UI_Button *button);

/* Returns 1 if the point (x, y) is inside the button */
uint8_t UI_ButtonContains(const UI_Button *button, int16_t x, int16_t y);

#endif
