#include "external/printf/printf.h"
#include "gfx.h"
#include "launcher.h"

static int sel = 1;   // Settings first, it is used most

static const uint32_t ICON_SMS[14] = {   // bit i = pixel i from the left
    0x3FFFF, 0x30003, 0x28005, 0x24009, 0x22011,
    0x21021, 0x20841, 0x20481, 0x20301, 0x20001,
    0x20001, 0x20001, 0x20001, 0x3FFFF,
};
static const uint32_t ICON_SETTINGS[14] = {   // bit i = pixel i from the left
    0x000C0, 0x000C0, 0xFFFFF, 0x000C0, 0x000C0,
    0x03000, 0x03000, 0xFFFFF, 0x03000, 0x03000,
    0x00018, 0x00018, 0xFFFFF, 0x00018,
};
static const uint32_t ICON_NET[14] = {   // bit i = pixel i from the left
    0x007C0, 0x01930, 0x02288, 0x04444, 0x07FFC,
    0x08442, 0x08442, 0x08442, 0x07FFC, 0x04444,
    0x02288, 0x01930, 0x007C0, 0x00000,
};

#define APPS 3
#define SHOWN 3
static const char *const NAMES[APPS] = { "SMS", "SETTINGS", "INTERNET" };
static const int APP_OF[APPS] = { APP_SMS, APP_SETTINGS, APP_NET };

int LAUNCHER_Key(KEY_Code_t key)
{
    switch (key) {
    case KEY_UP:   sel = (sel + APPS - 1u) % APPS; break;
    case KEY_DOWN: sel = (sel + 1u) % APPS; break;
    case KEY_1: case KEY_2: case KEY_3:
        sel = key - KEY_1;
        return APP_OF[sel];
    case KEY_MENU: return APP_OF[sel];
    case KEY_EXIT: return APP_BACK;
    default: break;
    }
    return APP_NONE;
}

void LAUNCHER_Draw(int unread)
{
    char text[12];
    GFX_Clear();

    // all 3 tiles are visible
    const int first = sel == 0 ? 0 : sel == APPS - 1 ? APPS - SHOWN : sel - 1;
    GFX_Header("MENU", first > 0 ? "<" : NULL, first + SHOWN < APPS ? ">" : NULL);

    static const uint32_t *const ICONS[APPS] = { ICON_SMS, ICON_SETTINGS, ICON_NET };
    for (int k = 0; k < SHOWN; k++) {
        const int i = first + k;
        const int x = 2 + k * 42;
        GFX_Frame(x, 14, 40, 40);
        GFX_Art(x + 10, 20, ICONS[i], 14);
        GFX_Tiny(x + (40 - GFX_TinyWidth(NAMES[i])) / 2, 40, NAMES[i]);
        sprintf(text, "%d", i + 1);
        GFX_Tiny(x + 2, 16, text);
        if (i == 0 && unread) {   // number of new messages, white on black
            sprintf(text, "%d", unread);
            const int w = GFX_TinyWidth(text);
            GFX_Tiny(x + 37 - w, 16, text);
            GFX_Invert(x + 36 - w, 15, w + 2, 7);
        }
        if (i == sel)
            GFX_Invert(x + 1, 15, 38, 38);
    }
    GFX_Tiny(64 - GFX_TinyWidth("UP/DOWN  MENU = OPEN") / 2, 58, "UP/DOWN  MENU = OPEN");
    GFX_Flush();
}
