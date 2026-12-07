/* FM broadcast radio with the BK1080 chip.
 * UP/DOWN = 0.1 MHz (hold = fast), * = search the next station up,
 * digits = frequency (e.g. 9 9 5 or 1 0 2 7), EXIT = back.
 */
#include <string.h>

#include "board.h"
#include "driver/bk1080.h"
#include "driver/bk4819.h"
#include "external/printf/printf.h"
#include "fmradio.h"
#include "gfx.h"
#include "settings.h"

static bool     on, paused;
static char     entry[5];
static uint8_t  entryLen;
static int8_t   seekDir;          // searching for a station: +1 / -1
static uint32_t seekAt;
static uint16_t seekStart;

void FM_Seek(int dir, uint32_t now);

static uint8_t Volume(void)
{
    return gSettings.volume * 3 / 2;   // 1..10 -> 1..15
}

static uint16_t Freq(void)
{
    uint16_t f = gSettings.fmFreq;
    if (f < BK1080_FREQ_MIN || f > BK1080_FREQ_MAX) f = 1000;
    return f;
}

static void Tune(uint16_t f)
{
    if (f < BK1080_FREQ_MIN) f = BK1080_FREQ_MAX;
    if (f > BK1080_FREQ_MAX) f = BK1080_FREQ_MIN;
    gSettings.fmFreq = f;
    BK1080_SetFrequency(f);
}

void FM_Refresh(void)
{
    if (!on || paused) return;
    BK4819_SetAF(BK4819_AF_MUTE);   // the amateur receiver stays quiet, the FM chip plays
    BOARD_Speaker(true);
}

void FM_Open(void)
{
    on = true;
    paused = false;
    entryLen = 0;
    seekDir = 0;
    BK1080_Start(Freq(), Volume());
    FM_Refresh();
}

void FM_Close(void)
{
    if (!on) return;
    on = false;
    BK1080_Off();
    BOARD_Speaker(false);
    BK4819_SetAF(BK4819_AF_FM);
}

bool FM_On(void)
{
    return on;
}

void FM_Squelch(bool open)
{
    if (!on || open == paused) return;
    paused = open;
    if (open) {               // amateur signal: listen to it
        BK1080_Mute(true);
        BK4819_SetAF(BK4819_AF_FM);
        BOARD_Speaker(true);
    } else {
        BK1080_Mute(false);
        FM_Refresh();
    }
}

static void EntryDone(void)
{
    uint16_t f = 0;
    for (int i = 0; i < entryLen; i++) f = f * 10 + (entry[i] - '0');
    entryLen = 0;
    if (f >= BK1080_FREQ_MIN && f <= BK1080_FREQ_MAX) Tune(f);
}

bool FM_Key(KEY_Code_t key, uint32_t now)
{
    seekDir = 0;
    if (key <= KEY_9) {
        entry[entryLen++] = '0' + key;
        // 87.5 .. 99.9 = 3 digits, 100.0 .. 108.0 = 4 digits
        if (entryLen == 4 || (entryLen == 3 && entry[0] != '1')) EntryDone();
        return true;
    }
    switch (key) {
    case KEY_UP:   entryLen = 0; Tune(Freq() + 1); break;
    case KEY_DOWN: entryLen = 0; Tune(Freq() - 1); break;
    case KEY_MENU: if (entryLen) EntryDone(); break;
    case KEY_STAR: entryLen = 0; FM_Seek(1, now); break;
    case KEY_EXIT:
        if (entryLen) { entryLen = 0; break; }
        FM_Close();
        return false;
    default: break;
    }
    return true;
}

// * : step until a strong station (FM_Tick goes on from the main loop)
void FM_Seek(int dir, uint32_t now)
{
    seekDir = dir;
    seekStart = Freq();
    seekAt = now + 5;
    Tune(Freq() + dir);
}

void FM_Tick(uint32_t now)
{
    if (!on || !seekDir || (int32_t)(now - seekAt) < 0) return;
    if (BK1080_Rssi() >= 30) { seekDir = 0; return; }   // found one
    if (Freq() == seekStart) { seekDir = 0; return; }   // went round once
    Tune(Freq() + seekDir);
    seekAt = now + 5;
}

void FM_Draw(uint32_t now)
{
    char text[24];
    const uint16_t f = Freq();
    GFX_Header("FM RADIO", NULL, seekDir ? "SEARCH" : NULL);

    if (entryLen) {
        memcpy(text, entry, entryLen);
        text[entryLen] = 0;
        strcat(text, "_");
    } else {
        sprintf(text, "%u.%u", f / 10, f % 10);
    }
    GFX_Big((GFX_W - GFX_BigWidth(text) - 22) / 2, 20, text);
    GFX_Small((GFX_W + GFX_BigWidth(text) - 22) / 2 + 4, 25, "MHz");

    // signal bar
    const uint8_t r = BK1080_Rssi();
    const int w = r > 60 ? 100 : r * 100u / 60;
    GFX_Frame(13, 39, 102, 5);
    GFX_Fill(14, 40, w, 3, true);

    if (paused) GFX_Tiny((GFX_W - GFX_TinyWidth("PAUSED - SIGNAL ON CHANNEL")) / 2, 47, "PAUSED - SIGNAL ON CHANNEL");
    GFX_Fill(0, 56, GFX_W, 1, true);
    GFX_Tiny(1, 58, "UP/DN TUNE   * SEARCH   EXIT");
    (void)now;
}
