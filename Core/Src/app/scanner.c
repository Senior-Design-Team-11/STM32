#include "scanner.h"
#include "scanner_diag.h"
#include "ili9341.h"
#include "ft6206.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_NAME_LEN    16
#define MAX_TAG_ID_LEN  5   /* tag IDs are uint16_t: 1 - 65535 */

//data that is stored for each tag
typedef struct
{
    char        name[MAX_NAME_LEN + 1];
    uint16_t    objId;
    uint16_t    tagId;
    char        category[MAX_NAME_LEN + 1];
    const char *dateAdded;
    uint16_t    timesLocated;
    uint16_t    accessCount;
} TrackedItem;

//test data need to fix so that this can be added on user end 
//TODO: need to find a better way to store this information so that changes survive reboots 
static TrackedItem items[] =
{
    { "KEYS",    1, 101, "PERSONAL",    "2026-09-01", 0, 0 },
    { "WALLET",  2, 102, "PERSONAL",    "2026-09-03", 0, 0 },
    { "REMOTE",  3, 103, "HOME",        "2026-09-10", 0, 0 },
    { "PHONE",   4, 104, "ELECTRONICS", "2026-09-15", 0, 0 },
    { "GLASSES", 5, 105, "PERSONAL",    "2026-09-20", 0, 0 },
};

#define ITEM_COUNT  ((int16_t)(sizeof(items) / sizeof(items[0])))


/* ===========================================================
 * Screen state
 * ===========================================================
 */

typedef enum
{
    SCREEN_HOME,
    SCREEN_KEYBOARD,
    SCREEN_FINDING, //arrow screen
    SCREEN_LIST,
    SCREEN_DETAILS,
    SCREEN_DEV
} Screen;

//keyboard uses
typedef enum
{
    KB_SEARCH,      /* Search: type a name, then find it */
    KB_FILTER,      /* View/Edit: filter the item list */
    KB_EDIT         /* Edit: type a new value for one field of an item */
} KeyboardMode;

//which field of the item the KB_EDIT keyboard is changing
typedef enum
{
    FIELD_NAME,
    FIELD_TAG_ID,
    FIELD_CATEGORY
} EditField;

//defualts to homescreen and defualts to using kB to search 
static Screen       currentScreen = SCREEN_HOME;
static KeyboardMode keyboardMode  = KB_SEARCH;
static EditField    editField     = FIELD_NAME;

//message shown under the edit field when the typed value is rejected (NULL = none)
static const char *editError = NULL;

//bool flag is edit mode on 
static uint8_t editMode = 0;

//bool flag 
static int16_t selectedItem = 0;

// whatever is being typed on teh keybaord
static char inputText[MAX_NAME_LEN + 1];

//filter text for matches
static char filterText[MAX_NAME_LEN + 1];

//bool value is the numbers keyboard showing 
static uint8_t keyboardNumbers = 0;

//finding screen starting data 
static int16_t  findAngle    = 45;
static uint16_t findDistance = 23; //TODO: not working as of yet
static uint8_t  findSignal   = 80; //TODO: maybe get rid of this? 

//bool so a touch only counts once 
static uint8_t wasTouched = 0;


//320 x 240 
/* Home screen */
static const UI_Button btnDev = {268, 4, 48, 34, "DEV", ILI9341_NAVY};
static const UI_Button btnSearch = {  60,  70, 200, 45, "SEARCH", ILI9341_BLUE };
static const UI_Button btnEdit   = {  60, 125, 200, 45, "EDIT",   ILI9341_BLUE };
static const UI_Button btnView   = {  60, 180, 200, 45, "VIEW",   ILI9341_BLUE };

/* Keyboard screen: text field + enter button */
static const UI_Button fieldSearch = {   4,  6, 260, 32, "", ILI9341_WHITE };
static const UI_Button btnGoSearch = { 268,  6,  48, 32, "GO", ILI9341_DARKGREEN };
static const UI_Button fieldRename = {  56, 40, 208, 32, "", ILI9341_WHITE };
static const UI_Button btnGoRename = { 268, 40,  48, 32, "OK", ILI9341_DARKGREEN };

/* Keyboard screen: suggestions */
#define MAX_SUGGESTIONS  2 //TODO: Maybe chnage this later? 
static const UI_Button suggestionSlots[MAX_SUGGESTIONS] = //update this with more if needed 
{
    {   4, 46, 154, 30, "", ILI9341_DARKGRAY },
    { 162, 46, 154, 30, "", ILI9341_DARKGRAY },
};

//each key is 32x26 pixels wide 
#define KEY_W        32 
#define KEY_H        36
#define KEYBOARD_Y   96 //board is 96 pixels down from the top of the screen 

static const char *lettersRows[3] = { "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM" }; //keyboard rows 
static const char *numbersRows[3] = { "1234567890", "-./:%!",    ""        }; //number rows 

//keyboard buttons 
static const UI_Button keyDelete  = { 240, KEYBOARD_Y + 2 * KEY_H,  80, KEY_H, "DEL",   ILI9341_ORANGE };
static const UI_Button keyBack    = {   0, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "BACK",  ILI9341_RED };
static const UI_Button keySpace   = {  80, KEYBOARD_Y + 3 * KEY_H, 160, KEY_H, "SPACE", ILI9341_DARKGRAY };
static const UI_Button keyNumbers = { 240, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "123",   ILI9341_NAVY };
static const UI_Button keyLetters = { 240, KEYBOARD_Y + 3 * KEY_H,  80, KEY_H, "ABC",   ILI9341_NAVY };

/* Finding screen */
#define ARROW_CX      160
#define ARROW_CY      90
#define ARROW_LEN     40

/*
 The arrow is drawn into this square buffer in RAM first, then
 sent to the screen in one go, so the old arrow never gets
 erased to black on screen (no flicker).
 ARROW_HALF leaves room for the line thickness.
 */
#define ARROW_HALF    (ARROW_LEN + 4)
#define ARROW_BOX     (2 * ARROW_HALF + 1)
static uint16_t arrowPixels[ARROW_BOX * ARROW_BOX];

static const UI_Button btnCancel = { 100, 196, 120, 40, "CANCEL", ILI9341_RED };

/* List screen */
#define LIST_ROWS     5
//search bar
static const UI_Button btnFilter   = {   4,  4, 232, 32, "", ILI9341_WHITE };
//back bttn 
static const UI_Button btnListBack = { 240,  4,  76, 32, "BACK", ILI9341_RED };

/* Details screen */
static const UI_Button btnDetailsBack = {   4, 196, 150, 40, "BACK",      ILI9341_RED }; //bck bttn 

//y position of each line on the details screen
#define DETAIL_Y_NAME      8
#define DETAIL_Y_OBJ_ID    34
#define DETAIL_Y_TAG_ID    56
#define DETAIL_Y_CATEGORY  78
#define DETAIL_Y_ADDED     100
#define DETAIL_Y_LOCATED   122
#define DETAIL_Y_ACCESS    144

//in edit mode, tapping one of these lines opens the keyboard to change it
static const UI_Button rowEditName     = { 0, DETAIL_Y_NAME     - 4, ILI9341_WIDTH, 22, "", ILI9341_BLACK };
static const UI_Button rowEditTagId    = { 0, DETAIL_Y_TAG_ID   - 4, ILI9341_WIDTH, 22, "", ILI9341_BLACK };
static const UI_Button rowEditCategory = { 0, DETAIL_Y_CATEGORY - 4, ILI9341_WIDTH, 22, "", ILI9341_BLACK };

// how many pixels wide some text is at a given size (each char is 6px times the scale)
static int16_t TextWidth(const char *text, uint8_t scale)
{
    int16_t len = (int16_t)strlen(text);

    return (len > 0) ? (len * 6 * scale - scale) : 0;
}


// draws text centered left to right on the screen at height y
static void DrawCenteredText(int16_t y, const char *text, uint16_t color, uint8_t scale)
{
    ILI9341_DrawString((ILI9341_WIDTH - TextWidth(text, scale)) / 2, y, text, color, scale);
}


// checks if an items name has the search text anywhere in it
static uint8_t ItemMatches(int16_t index, const char *text)
{
    return strstr(items[index].name, text) != NULL;
}


// finds the nth item that matches the search text returns -1 if there arent that many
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


// draws the white search bar box with whatever you typed plus a little _ cursor
static void DrawTextField(const UI_Button *field, const char *text)
{
    char shown[MAX_NAME_LEN + 2];

    snprintf(shown, sizeof(shown), "%s_", text);

    ILI9341_FillRect(field->x, field->y, field->w, field->h, ILI9341_WHITE);
    ILI9341_DrawString(field->x + 6, field->y + 9, shown, ILI9341_BLACK, 2);
}


// draws the home screen with the title and the dev search edit and view buttons
static void DrawHome(void)
{
    ILI9341_FillScreen(ILI9341_BLACK);

    DrawCenteredText(20, SCANNER_PROJECT_NAME, ILI9341_WHITE, 3);

    UI_DrawButton(&btnDev);
    UI_DrawButton(&btnSearch);
    UI_DrawButton(&btnEdit);
    UI_DrawButton(&btnView);
}

 //Screen: Keyboard (Search, View/Edit filter, Edit field)

// math for where each keyboard row starts so its centered the bottom row shifts over to make room for DEL
static int16_t KeyRowX(int16_t row, const char *keys)
{
    int16_t count = (int16_t)strlen(keys);

    if (row == 2)
    {
        /* Bottom letter row shares space with the DEL key */
        return (240 - count * KEY_W) / 2;
    }

    return (ILI9341_WIDTH - count * KEY_W) / 2;
}


// draws all the keys (letters or numbers depending on mode) plus del back space and the abc 123 toggle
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

            /* 1-pixel gap around each key */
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


// figures out which key got tapped from the xy of the touch returns 0 if it wasnt a letter or number key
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


// shows the items that match what youve typed so far under the search bar or NO MATCH if nothing does
static void DrawSuggestions(void)
{
    /* Clear the suggestion area */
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


// redraws the part above the keys in edit mode its the field and its old value otherwise its the search bar and suggestions
static void DrawKeyboardHeader(void)
{
    if (keyboardMode == KB_EDIT)
    {
        const TrackedItem *item = &items[selectedItem];
        char line[40];

        ILI9341_FillRect(0, 0, ILI9341_WIDTH, KEYBOARD_Y, ILI9341_BLACK);

        //show the field being changed and its current value
        switch (editField)
        {
            case FIELD_NAME:     snprintf(line, sizeof(line), "NAME: %s", item->name);         break;
            case FIELD_TAG_ID:   snprintf(line, sizeof(line), "TAG ID: %u", item->tagId);      break;
            case FIELD_CATEGORY: snprintf(line, sizeof(line), "CATEGORY: %s", item->category); break;
        }
        ILI9341_DrawString(6, 12, line, ILI9341_WHITE, 2);

        ILI9341_DrawString(6, 49, "NEW:", ILI9341_WHITE, 2);
        DrawTextField(&fieldRename, inputText);
        UI_DrawButton(&btnGoRename);

        if (editError != NULL)
        {
            ILI9341_DrawString(56, 78, editError, ILI9341_RED, 2);
        }
    }
    else
    {
        DrawTextField(&fieldSearch, inputText);
        UI_DrawButton(&btnGoSearch);
        DrawSuggestions();
    }
}


// draws the whole keyboard screen from scratch
static void DrawKeyboardScreen(void)
{
    ILI9341_FillScreen(ILI9341_BLACK);
    DrawKeyboardHeader();
    DrawKeyboard();
}


/* ===========================================================
 * Screen: Finding
 * ===========================================================
 */

/* Color in the byte order the display expects (high byte first) */
#define SWAP_BYTES(c)  ((uint16_t)(((c) << 8) | ((c) >> 8)))


// paints a filled circle into the arrow pixel buffer basically a round brush for drawing thick lines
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


// draws a thick line into the arrow buffer by stamping circles all along it (bresenham line algorithm)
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


// draws the arrow pointing at findAngle into a buffer first then sends the whole thing to the screen at once so it doesnt flicker
static void DrawFindingArrow(void)
{
    uint16_t color = SWAP_BYTES(ILI9341_CYAN);

    //start from a black square (black is 0x0000, so zero the buffer)
    memset(arrowPixels, 0, sizeof(arrowPixels));

    //convert angle into arrow direction
    float a  = findAngle * 3.14159265f / 180.0f;
    float dx = sinf(a);
    float dy = -cosf(a);

    //xy values for both ends of the arrow, inside the buffer
    //(ARROW_HALF, ARROW_HALF) is the center of the arrow
    int16_t tipX  = ARROW_HALF + (int16_t)roundf(dx * ARROW_LEN);
    int16_t tipY  = ARROW_HALF + (int16_t)roundf(dy * ARROW_LEN);
    int16_t tailX = ARROW_HALF - (int16_t)roundf(dx * ARROW_LEN);
    int16_t tailY = ARROW_HALF - (int16_t)roundf(dy * ARROW_LEN);

    ArrowLine(tailX, tailY, tipX, tipY, 2, color);

    //draw both sides of the arrow head
    for (int16_t side = -1; side <= 1; side += 2)
    {
        float h = a + 3.14159265f + side * 0.5f;

        ArrowLine(tipX, tipY,
                  tipX + (int16_t)roundf(sinf(h) * 18),
                  tipY - (int16_t)roundf(cosf(h) * 18),
                  2, color);
    }

    //send the finished arrow to the screen in one transfer
    ILI9341_DrawImage(ARROW_CX - ARROW_HALF, ARROW_CY - ARROW_HALF,
                      ARROW_BOX, ARROW_BOX, arrowPixels);
}


// draws the distance text under the arrow (the signal % part is commented out for now)
static void DrawFindingText(void)
{
    char line[24];

    /* Distance */
    ILI9341_FillRect(0, 140, ILI9341_WIDTH, 22, ILI9341_BLACK);
    snprintf(line, sizeof(line), "%u.%u FT", findDistance / 10, findDistance % 10);
    DrawCenteredText(140, line, ILI9341_WHITE, 3);

    //TODO: clean this up
    /* Signal / confidence level */
    //ILI9341_FillRect(0, 170, ILI9341_WIDTH, 16, ILI9341_BLACK);
    //snprintf(line, sizeof(line), "SIGNAL: %u%%", findSignal);
    //DrawCenteredText(170, line, ILI9341_LIGHTGRAY, 2);
}


 //TODO: center the arrow and the distance
// redraws both the arrow and the distance text
static void DrawFindingInfo(void)
{
    DrawFindingArrow();
    DrawFindingText();
}


// draws the whole finding screen from scratch item name at the top then the arrow and the cancel button
static void DrawFinding(void)
{
    char line[32];

    ILI9341_FillScreen(ILI9341_BLACK);

    snprintf(line, sizeof(line), "FINDING: %s", items[selectedItem].name);
    DrawCenteredText(8, line, ILI9341_WHITE, 2);

    DrawFindingInfo();

    UI_DrawButton(&btnCancel);
}


//screen view and edit 
// gives the button box for row n in the list so drawing and tapping always use the same spot
static UI_Button ListRow(int16_t n)
{
    UI_Button row = { 4, 44 + n * 38, 312, 34, "", ILI9341_DARKGRAY };

    return row;
}


// draws the view/edit list screen filter box at the top then every item that matches the filter
static void DrawList(void)
{
    char filterLabel[32];

    ILI9341_FillScreen(ILI9341_BLACK);

    /* Filter box at the top; tap it to type */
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

    /* Matching items */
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


//screen funcs 

// draws the details page for the selected item in edit mode the lines you can change show up yellow
static void DrawDetails(void)
{
    const TrackedItem *item = &items[selectedItem];
    char line[40];

    //in edit mode the lines you can change are yellow
    uint16_t editable = editMode ? ILI9341_YELLOW : ILI9341_WHITE;

    ILI9341_FillScreen(ILI9341_BLACK);

    snprintf(line, sizeof(line), "NAME: %s", item->name);
    ILI9341_DrawString(8, DETAIL_Y_NAME, line, editable, 2);

    snprintf(line, sizeof(line), "OBJ ID: %u", item->objId);
    ILI9341_DrawString(8, DETAIL_Y_OBJ_ID, line, ILI9341_WHITE, 2);

    snprintf(line, sizeof(line), "TAG ID: %u", item->tagId);
    ILI9341_DrawString(8, DETAIL_Y_TAG_ID, line, editable, 2);

    snprintf(line, sizeof(line), "CATEGORY: %s", item->category);
    ILI9341_DrawString(8, DETAIL_Y_CATEGORY, line, editable, 2);

    snprintf(line, sizeof(line), "ADDED: %s", item->dateAdded);
    ILI9341_DrawString(8, DETAIL_Y_ADDED, line, ILI9341_WHITE, 2);

    snprintf(line, sizeof(line), "TIMES LOCATED: %u", item->timesLocated);
    ILI9341_DrawString(8, DETAIL_Y_LOCATED, line, ILI9341_WHITE, 2);

    snprintf(line, sizeof(line), "ACCESS COUNT: %u", item->accessCount);
    ILI9341_DrawString(8, DETAIL_Y_ACCESS, line, ILI9341_WHITE, 2);

    UI_DrawButton(&btnDetailsBack);

    if (editMode)
    {
        ILI9341_DrawString(172, 202, "TAP YELLOW", ILI9341_LIGHTGRAY, 2);
        ILI9341_DrawString(172, 220, "TO EDIT",    ILI9341_LIGHTGRAY, 2);
    }
}

//navigation 
// switches to a new screen and draws it this is how all the navigation happens
static void ShowScreen(Screen screen)
{
    currentScreen = screen;

    switch (screen)
    {
        case SCREEN_DEV:      Bench_Enter();        break;
        case SCREEN_HOME:     DrawHome();           break;
        case SCREEN_KEYBOARD: DrawKeyboardScreen(); break;
        case SCREEN_FINDING:  DrawFinding();        break;
        case SCREEN_LIST:     DrawList();           break;
        case SCREEN_DETAILS:  DrawDetails();        break;
    }
}


// opens the keyboard for searching or filtering and clears out any old text
static void OpenKeyboard(KeyboardMode mode)
{
    keyboardMode    = mode;
    keyboardNumbers = 0;
    inputText[0]    = '\0';
    editError       = NULL;

    ShowScreen(SCREEN_KEYBOARD);
}


// opens the keyboard to edit one field of the item tag id starts on the number keys since its digits only
static void OpenEditField(EditField field)
{
    editField       = field;
    keyboardMode    = KB_EDIT;
    inputText[0]    = '\0';
    editError       = NULL;

    //tag IDs are numbers, so start on the number keys
    keyboardNumbers = (field == FIELD_TAG_ID);

    ShowScreen(SCREEN_KEYBOARD);
}


// checks what you typed and saves it into the field being edited returns 1 if it saved
// returns 0 and sets editError if its not allowed like empty or a tag id thats already taken
static uint8_t SaveEditField(void)
{
    TrackedItem *item = &items[selectedItem];

    if (inputText[0] == '\0')
    {
        editError = "EMPTY";
        return 0;
    }

    switch (editField)
    {
        case FIELD_NAME:
            strcpy(item->name, inputText);
            break;

        case FIELD_CATEGORY:
            strcpy(item->category, inputText);
            break;

        case FIELD_TAG_ID:
        {
            //digits only, 1 - 65535
            for (size_t i = 0; inputText[i] != '\0'; i++)
            {
                if (inputText[i] < '0' || inputText[i] > '9')
                {
                    editError = "DIGITS ONLY";
                    return 0;
                }
            }

            unsigned long id = strtoul(inputText, NULL, 10);

            if (id == 0 || id > 65535UL)
            {
                editError = "1 - 65535";
                return 0;
            }

            //two items can't share a tag
            for (int16_t i = 0; i < ITEM_COUNT; i++)
            {
                if (i != selectedItem && items[i].tagId == id)
                {
                    editError = "ID IN USE";
                    return 0;
                }
            }

            item->tagId = (uint16_t)id;
            break;
        }
    }

    return 1;
}


// picks the item bumps its times located count and goes to the finding screen
static void OpenFinding(int16_t index)
{
    selectedItem = index;
    items[index].timesLocated++;

    ShowScreen(SCREEN_FINDING);
}


// picks the item bumps its access count and goes to the details screen
static void OpenDetails(int16_t index)
{
    selectedItem = index;
    items[index].accessCount++;

    ShowScreen(SCREEN_DETAILS);
}


// handles taps on home dev search edit or view (edit and view both open the list just with edit mode on or off)
static void OnPressHome(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnDev, x, y))
    {
        ShowScreen(SCREEN_DEV);
    }
    else if (UI_ButtonContains(&btnSearch, x, y))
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


// what GO does depends on the mode search jumps to finding filter goes back to the list and edit tries to save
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

        case KB_EDIT:
            if (SaveEditField())
            {
                ShowScreen(SCREEN_DETAILS);
            }
            else
            {
                DrawKeyboardHeader();   //show why it was rejected
            }
            break;
    }
}


// back on the keyboard just goes back to wherever you came from
static void OnKeyboardBack(void)
{
    switch (keyboardMode)
    {
        case KB_SEARCH: ShowScreen(SCREEN_HOME);    break;
        case KB_FILTER: ShowScreen(SCREEN_LIST);    break;
        case KB_EDIT:   ShowScreen(SCREEN_DETAILS); break;
    }
}


// handles every tap on the keyboard screen typing deleting back toggling numbers GO or tapping a suggestion
static void OnPressKeyboard(int16_t x, int16_t y)
{
    size_t len = strlen(inputText);
    char key = KeyAt(x, y);
    size_t maxLen = (keyboardMode == KB_EDIT && editField == FIELD_TAG_ID)
                    ? MAX_TAG_ID_LEN : MAX_NAME_LEN;

    if (key != 0 || UI_ButtonContains(&keySpace, x, y))
    {
        if (len < maxLen)
        {
            inputText[len]     = (key != 0) ? key : ' ';
            inputText[len + 1] = '\0';
            editError = NULL;
            DrawKeyboardHeader();
        }
    }
    else if (UI_ButtonContains(&keyDelete, x, y))
    {
        if (len > 0)
        {
            inputText[len - 1] = '\0';
            editError = NULL;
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
    else if (UI_ButtonContains((keyboardMode == KB_EDIT) ? &btnGoRename : &btnGoSearch, x, y))
    {
        OnKeyboardEnter();
    }
    else if (keyboardMode != KB_EDIT && inputText[0] != '\0')
    {
        /* Tapping a suggestion */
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


// only button on the finding screen is cancel which goes back home
static void OnPressFinding(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnCancel, x, y))
    {
        ShowScreen(SCREEN_HOME);
    }
}


// handles taps on the list back the filter box or tapping an item to open its details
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


// handles taps on details back or in edit mode tapping a yellow line to change it
static void OnPressDetails(int16_t x, int16_t y)
{
    if (UI_ButtonContains(&btnDetailsBack, x, y))
    {
        ShowScreen(SCREEN_LIST);
    }
    else if (editMode && UI_ButtonContains(&rowEditName, x, y))
    {
        OpenEditField(FIELD_NAME);
    }
    else if (editMode && UI_ButtonContains(&rowEditTagId, x, y))
    {
        OpenEditField(FIELD_TAG_ID);
    }
    else if (editMode && UI_ButtonContains(&rowEditCategory, x, y))
    {
        OpenEditField(FIELD_CATEGORY);
    }
}

// runs once at startup checks the touch chip is there then shows home
// if touch is missing it puts an error on screen since the ui is useless without it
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


// tells other code if were in the dev menu rf_test uses this so it doesnt fight the dev menu over the radio
bool Scanner_InDeveloperMenu(void)
{
    return currentScreen == SCREEN_DEV;
}

// leaves the dev menu shuts rf off and goes back home
static void CloseDeveloperMenu(void)
{
    Bench_Leave();
    ShowScreen(SCREEN_HOME);
}

// runs every pass of the main loop checks for a new tap and sends it to whatever screen is showing
// also handles dev menu open/close requests from the laptop and the 10ms delay at the end sets the loop speed
void Scanner_Update(void)
{
    int16_t x;
    int16_t y;

    if (Bench_TakeNavigation(currentScreen == SCREEN_HOME, currentScreen == SCREEN_DEV))
    {
        if (currentScreen == SCREEN_DEV) CloseDeveloperMenu();
        else ShowScreen(SCREEN_DEV);
    }

    if (FT6206_GetScreenTouch(&x, &y))
    {
        /* Only react when the finger first touches down */
        if (!wasTouched)
        {
            switch (currentScreen)
            {
                case SCREEN_DEV:      if (Bench_Press(x, y)) CloseDeveloperMenu(); break;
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

    if (currentScreen == SCREEN_DEV) Bench_Update();
    HAL_Delay(10);
}


// pointfinder or locate calls this to update the arrow distance and signal
// only redraws the parts that actually changed and only if the finding screen is up
void Scanner_SetFindingInfo(int16_t angle_deg, uint16_t distance_tenths,
                            uint8_t signal_pct)
{
    /* Only redraw the parts that changed */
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

//button helpers fun 

// draws a colored box with the label centered in it
void UI_DrawButton(const UI_Button *button)
{
    const uint8_t scale = 2;

    ILI9341_FillRect(button->x, button->y, button->w, button->h, button->color);

    /* Center the label */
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


// checks if a tap at xy landed inside the button
uint8_t UI_ButtonContains(const UI_Button *button, int16_t x, int16_t y)
{
    return (x >= button->x) && (x < button->x + button->w) &&
           (y >= button->y) && (y < button->y + button->h);
}
