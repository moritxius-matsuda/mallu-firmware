/* Frequency catch. The BK4819 measures the frequency of a strong carrier by itself
 * (REG_32 frequency scan); three results within 1 kHz = found. Then it looks for a
 * CTCSS tone on that frequency. Order and timing from the open firmware (app/scanner.c).
 */
#include <string.h>

#include "driver/bk4819.h"
#include "external/printf/printf.h"
#include "fc.h"
#include "gfx.h"
#include "mainscreen.h"
#include "modem.h"

enum { ST_SEARCH, ST_TONE, ST_DONE };

static uint8_t  state, hits;
static uint32_t freq, nextAt, toneUntil;
static uint16_t tone;        // 0.1 Hz, 0 = none found

static void StartSearch(uint32_t now)
{
    state = ST_SEARCH;
    hits  = 0;
    freq  = 0xFFFFFFFF;
    tone  = 0;
    BK4819_StopScan();
    BK4819_RX_TurnOn();
    BK4819_PickRXFilterPathBasedOnFrequency(0xFFFFFFFF);
    BK4819_EnableFrequencyScan();
    nextAt = now + 21;
}

void FC_Open(uint32_t now)
{
    MODEM_Stop();   // no packet receive meanwhile
    StartSearch(now);
}

void FC_Close(void)
{
    BK4819_StopScan();
}

void FC_Tick(uint32_t now)
{
    if ((int32_t)(now - nextAt) < 0 || state == ST_DONE)
        return;
    nextAt = now + 21;

    if (state == ST_SEARCH) {
        uint32_t r;
        if (!BK4819_GetFrequencyScanResult(&r))
            return;
        const int32_t d = (int32_t)(r - freq);
        hits = (d > -100 && d < 100) ? hits + 1 : 0;   // within 1 kHz of the last one
        freq = r;
        BK4819_DisableFrequencyScan();
        if (hits < 3) {
            BK4819_EnableFrequencyScan();
        } else {   // found: now the tone
            BK4819_SetScanFrequency(freq);
            state = ST_TONE;
            toneUntil = now + 300;
        }
        return;
    }

    uint32_t cdcss;
    uint16_t ctcss;
    if (BK4819_GetCxCSSScanResult(&cdcss, &ctcss) == BK4819_CSS_RESULT_CTCSS) {
        tone  = ctcss;
        state = ST_DONE;
    } else if ((int32_t)(now - toneUntil) >= 0) {
        state = ST_DONE;   // no tone
    }
    if (state == ST_DONE)
        BK4819_StopScan();
}

static int ToneIndex(void)   // nearest CTCSS tone, 0 = none
{
    if (!tone) return 0;
    int best = 0, bestD = 1000;
    for (int i = 0; i < 50; i++) {
        int d = (int)CTCSS_TONES[i] - tone;
        if (d < 0) d = -d;
        if (d < bestD) { bestD = d; best = i + 1; }
    }
    return bestD <= 15 ? best : 0;   // within 1.5 Hz
}

void FC_Result(Vfo_t *v)
{
    const uint32_t step = STEPS[v->step];
    v->freq      = (freq + step / 2) / step * step;
    v->ctcss     = ToneIndex();
    v->isChannel = 0;
    v->name[0]   = 0;
    v->reverse   = 0;
}

uint8_t FC_Key(KEY_Code_t key, uint32_t now)
{
    switch (key) {
    case KEY_MENU: return state != ST_SEARCH ? FC_TAKE : FC_STAY;
    case KEY_STAR: StartSearch(now); return FC_STAY;
    case KEY_EXIT: return FC_CLOSE;
    default:       return FC_STAY;
    }
}

void FC_Draw(uint32_t now)
{
    char text[24], f[16];
    GFX_Header("FREQ CATCH", NULL, NULL);

    if (state == ST_SEARCH) {
        static const char *const DOTS[4] = { "", ".", "..", "..." };
        sprintf(text, "SEARCHING%s", DOTS[(now / 40) % 4]);
        GFX_Small(10, 18, text);
        GFX_Tiny(4, 33, "SEND WITH THE OTHER RADIO");
        GFX_Tiny(4, 40, "CLOSE BY (UNDER 1 M)");
    } else {
        MAIN_FormatFreq(f, freq);
        GFX_Big((GFX_W - GFX_BigWidth(f)) / 2, 16, f);
        const int t = ToneIndex();
        if (state == ST_TONE)  strcpy(text, "LOOKING FOR TONE...");
        else if (t)            sprintf(text, "CTCSS %u.%u HZ", CTCSS_TONES[t - 1] / 10, CTCSS_TONES[t - 1] % 10);
        else                   strcpy(text, "NO CTCSS TONE");
        GFX_Tiny((GFX_W - GFX_TinyWidth(text)) / 2, 36, text);
    }
    GFX_Fill(0, 56, GFX_W, 1, true);
    GFX_Tiny(1, 58, state == ST_SEARCH ? "EXIT = BACK" : "MENU TAKE  * AGAIN  EXIT");
}
