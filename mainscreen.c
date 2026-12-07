/* Main screen layout (128 x 64 pixels)
 *
 *  y 0  [A] CH012       RX | B  VFO
 *  y 9   DB0SAG  (big)     |  DB0DTR (small)
 *  y24   439.175 -7.6      |  439.375 -7.6
 *  y31   TX HIGH 25K       |  TX HIGH 25K
 *  y38  ===============================
 *  y41   1  2  3  4  5  6  7  8  9 +20 +40
 *  y47   == == == __ __ __ __ __ __ ___ ___
 *  y52   -87 dBm    S3           7.92V
 *  y58   SQ 3  TX 431.575  T 67.0  REV
 */
#include <string.h>

#include "external/printf/printf.h"
#include "gfx.h"
#include "mainscreen.h"
#include "modem.h"
#include "radio.h"
#include "settings.h"

#define HALF_W 62

void MAIN_FormatFreq(char *out, uint32_t f)
{
    if (f % 100)   // not a full kHz (6.25 kHz steps): 5 decimals
        sprintf(out, "%lu.%05lu", f / 100000, f % 100000);
    else
        sprintf(out, "%lu.%03lu", f / 100000, (f / 100) % 1000);
}

// 760000 -> "7.6", 60000 -> "0.6", 925000 -> "9.25"
static void FormatOffset(char *out, uint32_t off)
{
    sprintf(out, "%lu.%03lu", off / 100000, (off / 100) % 1000);
    char *end = out + strlen(out) - 1;
    while (*end == '0' && end[-1] != '.')
        *end-- = 0;
}

static void Centered(int x, int w, int y, const char *s, bool big)
{
    if (big && GFX_BigWidth(s) <= w)
        GFX_Big(x + (w - GFX_BigWidth(s)) / 2, y, s);
    else if (GFX_SmallWidth(s) <= w)
        GFX_Small(x + (w - GFX_SmallWidth(s)) / 2, y + 3, s);
    else
        GFX_Tiny(x + (w - GFX_TinyWidth(s)) / 2, y + 4, s);   // long names
}

static void DrawVfo(int slot, int idx, const MainView_t *mv)   // left / right half
{
    const Vfo_t *v      = SETTINGS_Vfo(idx);
    const bool   active = idx == mv->home;
    const int    x0     = slot ? GFX_W - HALF_W : 0;
    char text[24], freq[16];

    // --- top line: letter, channel / VFO, RX/TX
    const char letter[2] = { (char)('A' + idx), 0 };
    GFX_Tiny(x0 + 2, 1, letter);
    if (active)
        GFX_Invert(x0, 0, 7, 7);

    if (v->isChannel) sprintf(text, "CH%03u", v->channel + 1);
    else              strcpy(text, "VFO");
    GFX_Tiny(x0 + 10, 1, text);

    if (idx == gSettings.active && (mv->txOn || mv->rxOpen)) {   // where the receiver really is
        GFX_Tiny(x0 + HALF_W - 9, 1, mv->txOn ? "TX" : "RX");
        GFX_Invert(x0 + HALF_W - 11, 0, 11, 7);
    }

    // --- big line: name, or frequency in VFO mode, or what is being typed
    MAIN_FormatFreq(freq, RADIO_RxFreq(v));
    const bool showName = v->name[0] != 0;
    const char *big = showName ? v->name : freq;
    if (active && mv->entry)
        big = mv->entry;
    Centered(x0, HALF_W, 9, big, active);

    // --- frequency and shift
    char *p = text;
    if (showName)
        p += sprintf(p, "%s ", freq);
    if (v->dir != OFFSET_OFF) {
        *p++ = v->dir == OFFSET_PLUS ? '+' : '-';
        FormatOffset(p, v->offset);
    } else {
        strcpy(p, showName ? "" : "SIMPLEX");
    }
    if (v->reverse)
        strcat(text, " R");
    GFX_Tiny(x0 + 2, 24, text);

    // --- TX power and bandwidth
    static const char *const POWER[] = { "LOW", "MID", "HIGH" };
    if (v->mod == MOD_AM)
        sprintf(text, "RX ONLY AM");
    else if (!RADIO_TxAllowed(v))
        sprintf(text, "RX ONLY %s", v->bw ? "12.5K" : "25K");
    else
        sprintf(text, "TX %s %s", POWER[v->power], v->bw ? "12.5K" : "25K");
    GFX_Tiny(x0 + 2, 31, text);
}

static void DrawSMeter(const MainView_t *mv)
{
    // S1 = -141 dBm ... S9 = -93 dBm, 6 dB per S unit
    const int  level = mv->txOn ? 0 : mv->rssi > -147 ? (mv->rssi + 147u) / 6 : 0;
    char digit[2] = "0";

    for (int i = 0; i < 9; i++) {
        const int x = 2 + i * 10;
        digit[0] = '1' + i;
        GFX_Tiny(x + 3, 41, digit);
        if (level >= i + 1) GFX_Fill(x, 47, 8, 3, true);
        else                GFX_Fill(x, 49, 8, 1, true);
    }

    static const char *const PLUS[] = { "+20", "+40" };
    for (int i = 0; i < 2; i++) {
        const int x = 93 + i * 18;
        GFX_Tiny(x + 1, 41, PLUS[i]);
        if (!mv->txOn && mv->rssi >= -73 + i * 20) GFX_Fill(x, 47, 14, 3, true);
        else                                       GFX_Fill(x, 49, 14, 1, true);
    }
}

static void DrawInfo(const MainView_t *mv)
{
    const Vfo_t *v = SETTINGS_Vfo(mv->home);
    char text[32], freq[16];

    // line 1: signal or TX frequency, battery on the right
    if (mv->txOn) {
        MAIN_FormatFreq(freq, RADIO_TxFreq(ACTIVE_VFO()));
        sprintf(text, "TX %s  %u S", freq, mv->txSeconds);
    } else {
        const int s = mv->rssi > -147 ? (mv->rssi + 147u) / 6 : 0;
        if (s > 9)       sprintf(text, "%d dBm  S9+%d", mv->rssi, mv->rssi + 93);
        else if (s >= 1) sprintf(text, "%d dBm  S%d", mv->rssi, s);
        else             sprintf(text, "%d dBm", mv->rssi);
    }
    GFX_Tiny(1, 52, text);

    if (gSettings.batPercent) sprintf(text, "%u%%", RADIO_BatteryPercent(mv->battery));
    else                      sprintf(text, "%u.%02uV", mv->battery / 100, mv->battery % 100);
    const int batX = GFX_W - GFX_TinyWidth(text) - 1;
    GFX_Tiny(batX, 52, text);

    // symbols left of the battery: new SMS (envelope + number), key lock
    int x = batX - 3;
    if (mv->locked) {
        x -= 5;
        GFX_Frame(x, 54, 5, 4);            // lock body
        GFX_Pixel(x + 1, 53, true);        // bow
        GFX_Fill(x + 1, 52, 3, 1, true);
        GFX_Pixel(x + 3, 53, true);
        x -= 3;
    }
    if (mv->dw) {
        x -= 7;
        GFX_Tiny(x, 52, "DW");
        x -= 3;
    }
    if (mv->vox) {
        x -= 11;
        GFX_Tiny(x, 52, "VOX");
        x -= 3;
    }
    if (MODEM_Mode() != MODEM_FSK) {   // data mode of this channel: pager receive / DTMF data
        const char *m = MODEM_Mode() == MODEM_POCSAG ? "POC" : MODEM_Mode() == MODEM_DTMF ? "DTMF"
                      : MODEM_Mode() == MODEM_MFSK ? "FSK2" : "AX25";
        x -= GFX_TinyWidth(m);
        GFX_Tiny(x, 52, m);
        x -= 3;
    }
    if (mv->pcLink) {
        x -= 8;
        GFX_Tiny(x, 52, "PC");
        if (mv->pcOnly) GFX_Invert(x - 1, 51, 10, 7);
        x -= 3;
    }
    if (mv->unread || mv->smsBusy) {
        if (mv->unread) {
            sprintf(text, "%u", mv->unread);
            x -= GFX_TinyWidth(text);
            GFX_Tiny(x, 52, text);
            x -= 2;
        }
        x -= 7;
        GFX_Frame(x, 52, 7, 5);            // envelope
        GFX_Pixel(x + 1, 53, true);
        GFX_Pixel(x + 2, 54, true);
        GFX_Pixel(x + 3, 55, true);
        GFX_Pixel(x + 4, 54, true);
        GFX_Pixel(x + 5, 53, true);
        if (mv->smsBusy && !mv->unread)
            GFX_Invert(x - 1, 51, 9, 7);
    }

    // line 2: message, or squelch / tone / reverse
    if (mv->message) {
        GFX_Tiny(1, 58, mv->message);
    } else if (mv->fn) {
        GFX_Tiny(1, 58, "F  - PRESS A KEY (EXIT = NO)");
        GFX_Invert(0, 57, 6, 7);
    } else if (mv->saveCh >= 0) {
        GFX_Tiny(1, 58, mv->saveName ? "M = SAVE   EXIT = NO NAME" : "UP/DN = CH  M = OK  EXIT = NO");
    } else if (mv->quad) {
        GFX_Tiny(1, 58, "QUAD A-D  UP/DN = STAY  * = STOP");
    } else if (mv->scanning) {
        GFX_Tiny(1, 58, "SCAN  UP/DN = DIRECTION  * = STOP");
    } else if (mv->pcOnly) {
        GFX_Tiny(1, 58, "PC LINK MODE   # = TX POWER");
    } else if (mv->tx1750) {
        GFX_Tiny(1, 58, "1750 HZ TONE");
    } else {
        char *p = text;
        if (gSettings.squelch) p += sprintf(p, "SQ %u", gSettings.squelch);
        else                   p += sprintf(p, "SQ OPEN");
        if (v->dir != OFFSET_OFF || v->reverse) {
            MAIN_FormatFreq(freq, RADIO_TxFreq(v));
            p += sprintf(p, "  TX %s", freq);
        }
        if (v->ctcss)
            p += sprintf(p, CTCSS_RX(v->ctcss) ? "  TR %u.%u" : "  T %u.%u", CTCSS_TONE(v->ctcss) / 10u, CTCSS_TONE(v->ctcss) % 10u);
        if (v->reverse)
            p += sprintf(p, "  REV");
        GFX_Tiny(1, 58, text);
    }
}

void MAIN_DrawBoot(const char *call, const char *version)
{
    char text[24];
    GFX_Clear();
    GFX_Frame(0, 0, GFX_W, GFX_H);
    GFX_Big((GFX_W - GFX_BigWidth(call)) / 2, 18, call);
    sprintf(text, "MALLU FIRMWARE %s", version);
    GFX_Tiny((GFX_W - GFX_TinyWidth(text)) / 2, 41, text);
    GFX_Tiny((GFX_W - GFX_TinyWidth("DF5LC  OK8LC")) / 2, 51, "DF5LC  OK8LC");
    GFX_Flush();
}

// right half while saving: target channel, then the name
static void DrawSave(const MainView_t *mv)
{
    const int x0 = GFX_W - HALF_W;
    char text[16], freq[16];
    Vfo_t c;
    const bool used = RADIO_LoadChannel(mv->saveCh, &c);

    GFX_Tiny(x0 + 2, 1, mv->saveName ? "NAME" : "SAVE TO");
    GFX_Invert(x0, 0, HALF_W, 7);
    sprintf(text, "CH%03u", mv->saveCh + 1);
    if (mv->saveName) {
        sprintf(freq, "%s_", mv->saveName);
        Centered(x0, HALF_W, 9, freq, true);
        GFX_Tiny(x0 + 2, 24, text);
    } else {
        Centered(x0, HALF_W, 9, text, true);
        MAIN_FormatFreq(freq, c.freq);
        GFX_Tiny(x0 + 2, 24, !used ? "FREE" : c.name[0] ? c.name : freq);
        if (used) GFX_Tiny(x0 + 2, 31, "OVERWRITE");
    }
}

// quad scan: all four VFOs, the arrow shows the one listening now
static void DrawQuad(const MainView_t *mv)
{
    char text[16];
    for (int i = 0; i < 4; i++) {
        const Vfo_t *v = SETTINGS_Vfo(i);
        const int y = 1 + i * 9;
        text[0] = 'A' + i;
        text[1] = ' ';
        MAIN_FormatFreq(text + 2, RADIO_RxFreq(v));
        GFX_Tiny(GFX_Small(9, y, text) + 3, y + 2, v->name);
        if (i == gSettings.active) {
            GFX_Small(1, y, ">");
            if (mv->rxOpen) GFX_Invert(8, y - 1, 8, 9);
        }
    }
}

void MAIN_Draw(const MainView_t *mv)
{
    GFX_Clear();
    if (mv->quad) {
        DrawQuad(mv);
    } else {
        if (mv->saveCh >= 0) {
            DrawVfo(0, gSettings.active, mv);
            DrawSave(mv);
        } else {
            DrawVfo(0, (mv->home & 2) | 0, mv);
            DrawVfo(1, (mv->home & 2) | 1, mv);
        }
        GFX_Fill(63, 0, 2, 38, true);      // line between A and B
    }
    GFX_Fill(0, 38, GFX_W, 2, true);       // line above the info part
    DrawSMeter(mv);
    DrawInfo(mv);
    GFX_Flush();
}
