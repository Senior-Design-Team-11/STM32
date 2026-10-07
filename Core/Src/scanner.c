#include "scanner.h"
#include "ili9341.h"
#include "ft6206.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_NAME_LEN  16

typedef struct
{
    char        name[MAX_NAME_LEN + 1];
    uint16_t    objId;
    uint16_t    tagId;
    const char *category;
    const char *dateAdded;
    uint16_t    timesLocated;
    uint16_t    accessCount;
} TrackedItem;

static TrackedItem items[] =
{
    { "KEYS",    1, 101, "PERSONAL",    "2026-09-01", 0, 0 },
    { "WALLET",  2, 102, "PERSONAL",    "2026-09-03", 0, 0 },
    { "REMOTE",  3, 103, "HOME",        "2026-09-10", 0, 0 },
    { "PHONE",   4, 104, "ELECTRONICS", "2026-09-15", 0, 0 },
    { "GLASSES", 5, 105, "PERSONAL",    "2026-09-20", 0, 0 },
};

#define ITEM_COUNT  ((int16_t)(sizeof(items) / sizeof(items[0])))

typedef enum
{
    SCREEN_HOME,
    SCREEN_KEYBOARD,
    SCREEN_FINDING,
    SCREEN_LIST,
    SCREEN_DETAILS
} Screen;

typedef enum
{
    KB_SEARCH,
    KB_FILTER,
    KB_RENAME
} KeyboardMode;

static Screen       currentScreen = SCREEN_HOME;
static KeyboardMode keyboardMode  = KB_SEARCH;

static uint8_t editMode = 0;

static int16_t selectedItem = 0;

static char inputText[MAX_NAME_LEN + 1];

static char filterText[MAX_NAME_LEN + 1];

static uint8_t keyboardNumbers = 0;

static int16_t  findAngle    = 45;
static uint16_t findDistance = 23;
static uint8_t  findSignal   = 80;

static uint8_t wasTouched = 0;

static const UI_Button btnSearch = {  60,  70, 200, 45, "SEARCH", ILI9341_BLUE };
static const UI_Button btnEdit   = {  60, 125, 200, 45, "EDIT",   ILI9341_BLUE };
static const UI_Button btnView   = {  60, 180, 200, 45, "VIEW",   ILI9341_BLUE };

static const UI_Button fieldSearch = {   4,  6, 260, 32, "", ILI9341_WHITE };
static const UI_Button btnGoSearch = { 268,  6,  48, 32, "GO", ILI9341_DARKGREEN };
static const UI_Button fieldRename = {  56, 40, 208, 32, "", ILI9341_WHITE };
static const UI_Button btnGoRename = { 268, 40,  48, 32, "OK", ILI9341_DARKGREEN };

#define MAX_SUGGESTIONS  2
static const UI_Button suggestionSlots[MAX_SUGGESTIONS] =
{
    {   4, 46, 154, 30, "", ILI9341_DARKGRAY },
    { 162, 46, 154, 30, "", ILI9341_DARKGRAY },
};

#define KEY_W        32 
#define KEY_H        36
#define KEYBOARD_Y   96

static const char *lettersRows[3] = { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" };
static const char *numbersRows[3] = { "1234567890", "-./:%!",    ""        };

static const UI_Button keyDelete  = { 240, KEYBOARD_Y + 2 * KEY_H,  80, KEY_H, "DEL",   ILI9341_ORANGE };
static const UI_Button keyBack    = {   0, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "BACK",  ILI9341_RED };
static const UI_Button keySpace   = {  80, KEYBOARD_Y + 3 * KEY_H, 160, KEY_H, "SPACE", ILI9341_DARKGRAY };
static const UI_Button keyNumbers = { 240, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "123",   ILI9341_NAVY };
static const UI_Button keyLetters = { 240, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "ABC",   ILI9341_NAVY };

#define ARROW_CX      160
#define ARROW_CY      90
#define ARROW_LEN     40

#define ARROW_HALF    (ARROW_LEN + 4)
#define ARROW_BOX     (2 * ARROW_HALF + 1)
static uint16_t arrowPixels[ARROW_BOX * ARROW_BOX];

static const UI_Button btnCancel = { 100, 196, 120, 40, "CANCEL", ILI9341_RED };

#define LIST_ROWS     5
static const UI_Button btnFilter   = {   4,  4, 232, 32, "", ILI9341_WHITE };
static const UI_Button btnListBack = { 240,  4,  76, 32, "BACK", ILI9341_RED };

static const UI_Button btnDetailsBack = {   4, 196, 150, 40, "BACK",      ILI9341_RED };
static const UI_Button btnEditName    = { 166, 196, 150, 40, "EDIT NAME", ILI9341_BLUE };

static int16_t TextWidth(const char *text, uint8_t scale)
{
    int16_t len = (int16_t)strlen(text);

    return (len > 0) ? (len * 6 * scale - scale) : 0;
}

static void DrawCenteredText(int16_t y, const char *text, uint16_t color, uint8_t scale)
{
    ILI9341_DrawString((ILI9341_WIDTH - TextWidth(text, scale)) / 2, y, text, color, scale);
}

static uint8_t ItemMatches(int16_t index, const char *text)
{
    return strstr(items[index].name, text) != NULL;
}

static int16_t FindMatch(const char *text, int16_t n)
{
    for (int16_t i = 0; i < ITEM_COUNT; i++)
    {
        if (ItemMatches(i, text))
        {
            if (n == 0)
            {
                return i;
            }

            n--;
        }
    }

    return -1;
}

static void DrawTextField(const UI_Button *field, const char *text)
{
    char shown[MAX_NAME_LEN + 2];

    snprintf(shown, sizeof(shown), "%s_", text);

    ILI9341_FillRect(field->x, field->y, field->w, field->h, ILI9341_WHITE);
    ILI9341_DrawString(field->x + 6, field->y + 9, shown, ILI9341_BLACK, 2);
}

static void DrawHome(void)
{
    ILI9341_FillScreen(ILI9341_BLACK);

    DrawCenteredText(20, SCANNER_PROJECT_NAME, ILI9341_WHITE, 3);

    UI_DrawButton(&btnSearch);
    UI_DrawButton(&btnEdit);
    UI_DrawButton(&btnView);
}

static int16_t KeyRowX(int16_t row, const char *keys)
{
    int16_t count = (int16_t)strlen(keys);

    if (row == 2)
    {
        return (240 - count * KEY_W) / 2;
    }

    return (ILI9341_WIDTH - count * KEY_W) / 2;
}

static void DrawKeyboard(void)
{
    const char **rows = keyboardNumbers ? numbersRows : lettersRows;

    ILI9341_FillRect(0, KEYBOARD_Y, ILI9341_WIDTH, ILI9341_HEIGHT - KEYBOARD_Y, ILI9341_BLACK);

    for (int16_t row = 0; row < 3; row++)
    {
        int16_t x = KeyRowX(row, rows[row]);
        int16_t y = KEYBOARD_Y + row * KEY_H;

        for (int16_t i = 0; rows[row][i] != '\0'; i++)
        {
            char label[2] = { rows[row][i], '\0' };

            UI_Button key = { x + i * KEY_W + 1, y + 1, KEY_W - 2, KEY_H - 2,
                              label, ILI9341_DARKGRAY };
            UI_DrawButton(&key);
        }
    }

    UI_DrawButton(&keyDelete);
    UI_DrawButton(&keyBack);
    UI_DrawButton(&keySpace);
    UI_DrawButton(keyboardNumbers ? &keyLetters : &keyNumbers);
}

static char KeyAt(int16_t x, int16_t y)
{
    const char **rows = keyboardNumbers ? numbersRows : lettersRows;

    if (y < KEYBOARD_Y)
    {
        return 0;
    }

    int16_t row = (y - KEYBOARD_Y) / KEY_H;

    if (row > 2)
    {
        return 0;
    }

    int16_t left  = KeyRowX(row, rows[row]);
    int16_t count = (int16_t)strlen(rows[row]);

    if (x < left || x >= left + count * KEY_W)
    {
        return 0;
    }

    return rows[row][(x - left) / KEY_W];
}

static void DrawSuggestions(void)
{
    ILI9341_FillRect(0, 42, ILI9341_WIDTH, 50, ILI9341_BLACK);

    if (inputText[0] == '\0')
    {
        return;
    }

    if (FindMatch(inputText, 0) < 0)
    {
        ILI9341_DrawString(8, 55, "NO MATCH", ILI9341_LIGHTGRAY, 2);
        return;
    }

    for (int16_t n = 0; n < MAX_SUGGESTIONS; n++)
    {
        int16_t index = FindMatch(inputText, n);

        if (index < 0)
        {
            break;
        }

        UI_Button slot = suggestionSlots[n];
        slot.label = items[index].name;
        UI_DrawButton(&slot);
    }
}

static void DrawKeyboardHeader(void)
{
    if (keyboardMode == KB_RENAME)
    {
        char line[40];

        ILI9341_FillRect(0, 0, ILI9341_WIDTH, KEYBOARD_Y, ILI9341_BLACK);

        snprintf(line, sizeof(line), "CURRENT: %s", items[selectedItem].name);
        ILI9341_DrawString(6, 12, line, ILI9341_WHITE, 2);

        ILI9341_DrawString(6, 49, "NEW:", ILI9341_WHITE, 2);
        DrawTextField(&fieldRename, inputText);
        UI_DrawButton(&btnGoRename);
    }
    else
    {
        DrawTextField(&fieldSearch, inputText);
        UI_DrawButton(&btnGoSearch);
        DrawSuggestions();
    }
}

static void DrawKeyboardScreen(void)
{
    ILI9341_FillScreen(ILI9341_BLACK);
    DrawKeyboardHeader();
    DrawKeyboard();
}

#define SWAP_BYTES(c)  ((uint16_t)(((c) << 8) | ((c) >> 8)))

static void ArrowStamp(int16_t cx, int16_t cy, int16_t r, uint16_t color)
{
    for (int16_t y = cy - r; y <= cy + r; y++)
    {
        for (int16_t x = cx - r; x <= cx + r; x++)
        {
            int16_t dx = x - cx;
            int16_t dy = y - cy;

            if (x >= 0 && x < ARROW_BOX && y >= 0 && y < ARROW_BOX &&
                dx * dx + dy * dy <= r * r)
            {
                arrowPixels[y * ARROW_BOX + x] = color;
            }
        }
    }
}

static void ArrowLine(int16_t x0, int16_t y0, int16_t x1, int16_t y1,
                      int16_t r, uint16_t color)
{
    int16_t dx = (x1 > x0) ? (x1 - x0) : (x0 - x1);
    int16_t dy = (y1 > y0) ? (y0 - y1) : (y1 - y0);
    int16_t sx = (x0 < x1) ? 1 : -1;
    int16_t sy = (y0 < y1) ? 1 : -1;
    int16_t err = dx + dy;

    while (1)
    {
        ArrowStamp(x0, y0, r, color);

        if (x0 == x1 && y0 == y1)
        {
            break;
        }

        int16_t e2 = 2 * err;

        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void DrawFindingArrow(void)
{
    uint16_t color = SWAP_BYTES(ILI9341_CYAN);

    memset(arrowPixels, 0, sizeof(arrowPixels));

    float a  = findAngle * 3.14159265f / 180.0f;
    float dx = sinf(a);
    float dy = -cosf(a);

    int16_t tipX  = ARROW_HALF + (int16_t)roundf(dx * ARROW_LEN);
    int16_t tipY  = ARROW_HALF + (int16_t)roundf(dy * ARROW_LEN);
    int16_t tailX = ARROW_HALF - (int16_t)roundf(dx * ARROW_LEN);
    int16_t tailY = ARROW_HALF - (int16_t)roundf(dy * ARROW_LEN);

    ArrowLine(tailX, tailY, tipX, tipY, 2, color);

    for (int16_t side = -1; side <= 1; side += 2)
    {
        float h = a + 3.14159265f + side * 0.5f;

        ArrowLine(tipX, tipY,
                  tipX + (int16_t)roundf(sinf(h) * 18),
                  tipY - (int16_t)roundf(cosf(h) * 18),
                  2, color);
    }

    ILI9341_DrawImage(ARROW_CX - ARROW_HALF, ARROW_CY - ARROW_HALF,
                      ARROW_BOX, ARROW_BOX, arrowPixels);
}

static void DrawFindingText(void)
{
    char line[24];

    ILI9341_FillRect(0, 140, ILI9341_WIDTH, 22, ILI9341_BLACK);
    snprintf(line, sizeof(line), "%u.%u FT", findDistance / 10, findDistance % 10);
    DrawCenteredText(140, line, ILI9341_WHITE, 3);

}

static void DrawFindingInfo(void)
{
    DrawFindingArrow();
    DrawFindingText();
}

static void DrawFinding(void)
{
    char line[32];

    ILI9341_FillScreen(ILI9341_BLACK);

    snprintf(line, sizeof(line), "FINDING: %s", items[selectedItem].name);
    DrawCenteredText(8, line, ILI9341_WHITE, 2);

    DrawFindingInfo();

    UI_DrawButton(&btnCancel);
}

static UI_Button ListRow(int16_t n)
{
    UI_Button row = { 4, 44 + n * 38, 312, 34, "", ILI9341_DARKGRAY };

    return row;
}

static void DrawList(void)
{
    char filterLabel[32];

    ILI9341_FillScreen(ILI9341_BLACK);

    if (filterText[0] == '\0')
    {
        snprintf(filterLabel, sizeof(filterLabel), "SEARCH...");
    }
    else
    {
        snprintf(filterLabel, sizeof(filterLabel), "%s", filterText);
    }

    ILI9341_FillRect(btnFilter.x, btnFilter.y, btnFilter.w, btnFilter.h, ILI9341_WHITE);
    ILI9341_DrawString(btnFilter.x + 6, btnFilter.y + 9, filterLabel,
                       (filterText[0] == '\0') ? ILI9341_DARKGRAY : ILI9341_BLACK, 2);

    UI_DrawButton(&btnListBack);

    if (FindMatch(filterText, 0) < 0)
    {
        DrawCenteredText(110, "NO MATCH", ILI9341_LIGHTGRAY, 2);
        return;
    }

    for (int16_t n = 0; n < LIST_ROWS; n++)
    {
        int16_t index = FindMatch(filterText, n);

        if (index < 0)
        {
            break;
        }

        UI_Button row = ListRow(n);
        row.label = items[index].name;
        UI_DrawButton(&row);
    }
}

static void DrawDetails(void)
{
    const TrackedItem *item = &items[selectedItem];
    char line[40];
    int16_t y = 8;

    ILI9341_FillScreen(ILI9341_BLACK);

    snprintf(line, sizeof(line), "NAME: %s", item->name);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 26;

    snprintf(line, sizeof(line), "OBJ ID: %u", item->objId);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 22;

    snprintf(line, sizeof(line), "TAG ID: %u", item->tagId);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 22;

    snprintf(line, sizeof(line), "CATEGORY: %s", item->category);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 22;

    snprintf(line, sizeof(line), "ADDED: %s", item->dateAdded);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 22;

    snprintf(line, sizeof(line), "TIMES LOCATED: %u", item->timesLocated);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);
    y += 22;

    snprintf(line, sizeof(line), "ACCESS COUNT: %u", item->accessCount);
    ILI9341_DrawString(8, y, line, ILI9341_WHITE, 2);

    UI_DrawButton(&btnDetailsBack);

    if (editMode)
    {
        UI_DrawButton(&btnEditName);
    }
}

static void ShowScreen(Screen screen)
{
    currentScreen = screen;

    switch (screen)
    {
        case SCREEN_HOME:     DrawHome();           break;
        case SCREEN_KEYBOARD: DrawKeyboardScreen(); break;
        case SCREEN_FINDING:  DrawFinding();        break;
        case SCREEN_LIST:     DrawList();           break;
        case SCREEN_DETAILS:  DrawDetails();        break;
    }
}

static void OpenKeyboard(KeyboardMode mode)
{
    keyboardMode    = mode;
    keyboardNumbers = 0;
    inputText[0]    = '\0';

    ShowScreen(SCREEN_KEYBOARD);
}

static void OpenFinding(int16_t index)
{
    selectedItem = index;
    items[index].timesLocated++;

    ShowScreen(SCREEN_FINDING);
}

static void OpenDetails(int16_t index)
{
    selectedItem = index;
    items[index].accessCount++;

    ShowScreen(SCREEN_DETAILS);
}

static void OnPressHome(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnSearch, x, y))
    {
        OpenKeyboard(KB_SEARCH);
    }
    else if (UI_ButtonContains(&btnEdit, x, y))
    {
        editMode = 1;
        filterText[0] = '\0';
        ShowScreen(SCREEN_LIST);
    }
    else if (UI_ButtonContains(&btnView, x, y))
    {
        editMode = 0;
        filterText[0] = '\0';
        ShowScreen(SCREEN_LIST);
    }
}

static void OnKeyboardEnter(void)
{
    switch (keyboardMode)
    {
        case KB_SEARCH:
        {
            int16_t index = FindMatch(inputText, 0);

            if (inputText[0] != '\0' && index >= 0)
            {
                OpenFinding(index);
            }
            break;
        }

        case KB_FILTER:
            strcpy(filterText, inputText);
            ShowScreen(SCREEN_LIST);
            break;

        case KB_RENAME:
            if (inputText[0] != '\0')
            {
                strcpy(items[selectedItem].name, inputText);
            }
            ShowScreen(SCREEN_DETAILS);
            break;
    }
}

static void OnKeyboardBack(void)
{
    switch (keyboardMode)
    {
        case KB_SEARCH: ShowScreen(SCREEN_HOME);    break;
        case KB_FILTER: ShowScreen(SCREEN_LIST);    break;
        case KB_RENAME: ShowScreen(SCREEN_DETAILS); break;
    }
}

static void OnPressKeyboard(int16_t x, int16_t y)
{
    size_t len = strlen(inputText);
    char key = KeyAt(x, y);

    if (key != 0 || UI_ButtonContains(&keySpace, x, y))
    {
        if (len < MAX_NAME_LEN)
        {
            inputText[len]     = (key != 0) ? key : ' ';
            inputText[len + 1] = '\0';
            DrawKeyboardHeader();
        }
    }
    else if (UI_ButtonContains(&keyDelete, x, y))
    {
        if (len > 0)
        {
            inputText[len - 1] = '\0';
            DrawKeyboardHeader();
        }
    }
    else if (UI_ButtonContains(&keyBack, x, y))
    {
        OnKeyboardBack();
    }
    else if (UI_ButtonContains(&keyNumbers, x, y))
    {
        keyboardNumbers = !keyboardNumbers;
        DrawKeyboard();
    }
    else if (UI_ButtonContains((keyboardMode == KB_RENAME) ? &btnGoRename : &btnGoSearch, x, y))
    {
        OnKeyboardEnter();
    }
    else if (keyboardMode != KB_RENAME && inputText[0] != '\0')
    {
        for (int16_t n = 0; n < MAX_SUGGESTIONS; n++)
        {
            int16_t index = FindMatch(inputText, n);

            if (index >= 0 && UI_ButtonContains(&suggestionSlots[n], x, y))
            {
                if (keyboardMode == KB_SEARCH)
                {
                    OpenFinding(index);
                }
                else
                {
                    OpenDetails(index);
                }
                break;
            }
        }
    }
}

static void OnPressFinding(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnCancel, x, y))
    {
        ShowScreen(SCREEN_HOME);
    }
}

static void OnPressList(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnListBack, x, y))
    {
        ShowScreen(SCREEN_HOME);
        return;
    }

    if (UI_ButtonContains(&btnFilter, x, y))
    {
        OpenKeyboard(KB_FILTER);
        return;
    }

    for (int16_t n = 0; n < LIST_ROWS; n++)
    {
        int16_t index = FindMatch(filterText, n);
        UI_Button row = ListRow(n);

        if (index >= 0 && UI_ButtonContains(&row, x, y))
        {
            OpenDetails(index);
            return;
        }
    }
}

static void OnPressDetails(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnDetailsBack, x, y))
    {
        ShowScreen(SCREEN_LIST);
    }
    else if (editMode && UI_ButtonContains(&btnEditName, x, y))
    {
        OpenKeyboard(KB_RENAME);
    }
}

HAL_StatusTypeDef Scanner_Init(void)
{
    if (FT6206_Init() != HAL_OK)
    {
        ILI9341_FillScreen(ILI9341_BLACK);
        ILI9341_DrawString(10, 10, "TOUCH CONTROLLER NOT FOUND", ILI9341_RED, 2);
        return HAL_ERROR;
    }

    ShowScreen(SCREEN_HOME);

    return HAL_OK;
}

void Scanner_Update(void)
{
    int16_t x;
    int16_t y;

    if (FT6206_GetScreenTouch(&x, &y))
    {
        if (!wasTouched)
        {
            switch (currentScreen)
            {
                case SCREEN_HOME:     OnPressHome(x, y);     break;
                case SCREEN_KEYBOARD: OnPressKeyboard(x, y); break;
                case SCREEN_FINDING:  OnPressFinding(x, y);  break;
                case SCREEN_LIST:     OnPressList(x, y);     break;
                case SCREEN_DETAILS:  OnPressDetails(x, y);  break;
            }
        }

        wasTouched = 1;
    }
    else
    {
        wasTouched = 0;
    }

    HAL_Delay(10);
}

void Scanner_SetFindingInfo(int16_t angle_deg, uint16_t distance_tenths,
                            uint8_t signal_pct)
{
    uint8_t arrowChanged = (angle_deg != findAngle);
    uint8_t textChanged  = (distance_tenths != findDistance || signal_pct != findSignal);

    findAngle    = angle_deg;
    findDistance = distance_tenths;
    findSignal   = signal_pct;

    if (currentScreen == SCREEN_FINDING)
    {
        if (arrowChanged)
        {
            DrawFindingArrow();
        }

        if (textChanged)
        {
            DrawFindingText();
        }
    }
}

void UI_DrawButton(const UI_Button *button)
{
    const uint8_t scale = 2;

    ILI9341_FillRect(button->x, button->y, button->w, button->h, button->color);

    int16_t textWidth  = TextWidth(button->label, scale);
    int16_t textHeight = 7 * scale;

    ILI9341_DrawString(
        button->x + (button->w - textWidth) / 2,
        button->y + (button->h - textHeight) / 2,
        button->label,
        ILI9341_WHITE,
        scale
    );
}

uint8_t UI_ButtonContains(const UI_Button *button, int16_t x, int16_t y)
{
    return (x >= button->x) && (x < button->x + button->w) &&
           (y >= button->y) && (y < button->y + button->h);
}
