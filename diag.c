/* Service mode: hold the upper side key (SIDE 1) while switching on.
 * (PTT while switching on starts the bootloader = flash mode, so PTT cannot be used here.)
 *
 *  1 Info            firmware, call, battery, SMS, squelch calibration
 *  2 RX Signal       live RSSI / noise / glitch
 *  3 Key Test        shows the pressed key
 *  4 Display Test    all on, all off, chess board
 *  5 LED Test        1 green, 2 red, 3 flashlight, UP/DOWN backlight
 *  6 EEPROM View     hex dump, UP/DOWN = 32 bytes, 1/7 = 1 KB
 *  7 Reset Settings  settings to factory defaults
 *  8 Delete SMS      all stored messages
 *  9 Erase FW Data   0x1C00-0x1DFF to 0xFF (settings + SMS): like a new radio
 * 10 Erase Channels  all 200 memory channels and names
 * 11 Restart
 * Dangerous items need MENU twice. The calibration (0x1E00-0x1FFF) is never written.
 */
#include <string.h>

#include "board.h"
#include "clock.h"
#include "diag.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "driver/keyboard.h"
#include "driver/st7565.h"
#include "driver/system.h"
#include "external/printf/printf.h"
#include "gfx.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"

#define VERSION_TEXT "1.8"

enum { D_INFO, D_RX, D_KEYS, D_DISPLAY, D_LED, D_EEPROM, D_SETTINGS, D_SMS, D_FWDATA, D_CHANNELS, D_RESTART, D_COUNT };

static const char *const ITEMS[D_COUNT] = {
    "Info", "RX Signal", "Key Test", "Display Test", "LED Test", "EEPROM View",
    "Reset Settings", "Delete SMS", "Erase FW Data", "Erase Channels", "Restart",
};

static const char *const KEY_NAMES[] = {
    "0", "1", "2", "3", "4", "5", "6", "7", "8", "9",
    "MENU", "UP", "DOWN", "EXIT", "*", "#", "PTT", "SIDE 2", "SIDE 1",
};

static uint8_t  sel, page;          // page: 0 = list, 1 = item open
static uint8_t  armed;              // MENU pressed once on a dangerous item
static const char *done;
static uint16_t addr;
static uint8_t  dispMode, lastKey = KEY_INVALID;
static bool     green, red, torch;
static uint8_t  light = 10;

bool DIAG_Requested(void)
{
    for (int i = 0; i < 5; i++) {
        if (KEYBOARD_Poll() != KEY_SIDE1)
            return false;
        SYSTEM_DelayMs(10);
    }
    return true;
}

static void Restart(void)
{
    *(volatile uint32_t *)0xE000ED0CU = 0x05FA0004U;   // SCB->AIRCR: system reset
    while (true) {}
}

// ------------------------------------------------------------------ erase
static void Progress(const char *what, int done_, int total)
{
    char line[24];
    GFX_Clear();
    GFX_Header(what, NULL, NULL);
    GFX_Small((GFX_W - GFX_SmallWidth("DO NOT SWITCH OFF")) / 2, 18, "DO NOT SWITCH OFF");
    GFX_Frame(10, 34, 108, 8);
    GFX_Fill(12, 36, 104u * done_ / total, 4, true);
    sprintf(line, "%u %%", 100u * done_ / total);
    GFX_Small((GFX_W - GFX_SmallWidth(line)) / 2, 46, line);
    GFX_Flush();
}

static void Erase(const char *what, const uint16_t ranges[][2], int n)
{
    static const uint8_t FF[8] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    int total = 0, count = 0;
    for (int r = 0; r < n; r++)
        total += (ranges[r][1] - ranges[r][0]) / 8;
    for (int r = 0; r < n; r++)
        for (uint16_t a = ranges[r][0]; a < ranges[r][1]; a += 8) {
            if (a >= 0x1E00)   // calibration: never
                continue;
            EEPROM_WriteBuffer(a, FF);
            if (++count % 16 == 0)
                Progress(what, count, total);
        }
}

static void Run(uint8_t item)
{
    switch (item) {
    case D_SETTINGS:
        SETTINGS_Defaults();
        SETTINGS_Save();
        done = "SETTINGS RESET";
        break;
    case D_SMS:
        SMS_DeleteAll();
        done = "ALL SMS DELETED";
        break;
    case D_FWDATA: {
        static const uint16_t R[][2] = { { 0x1C00, 0x1E00 }, { 0x0E40, 0x0E60 }, { 0x0EB0, 0x0EF0 } };
        Erase("ERASE FW DATA", R, 3);
        done = "ERASED - RESTART";
        break;
    }
    case D_CHANNELS: {
        // open firmware layout: channels, attributes, names
        static const uint16_t R[][2] = { { 0x0000, 0x0C80 }, { 0x0D60, 0x0E28 }, { 0x0F50, 0x1BD0 } };
        Erase("ERASE CHANNELS", R, 3);
        done = "CHANNELS ERASED";
        break;
    }
    }
}

static bool Dangerous(uint8_t item)
{
    return item >= D_SETTINGS && item <= D_CHANNELS;
}

// ------------------------------------------------------------------ keys
static void Key(KEY_Code_t key)
{
    if (page == 0) {
        switch (key) {
        case KEY_UP:   sel = (sel + D_COUNT - 1u) % D_COUNT; break;
        case KEY_DOWN: sel = (sel + 1u) % D_COUNT; break;
        case KEY_MENU:
            if (sel == D_RESTART) Restart();
            page = 1; armed = 0; done = NULL; lastKey = KEY_INVALID;
            break;
        case KEY_EXIT:
            Restart();
            break;
        default:
            if (key >= KEY_1 && key <= KEY_9) sel = key - KEY_1;
            break;
        }
        return;
    }

    if (sel == D_KEYS) {            // every key is shown; EXIT twice leaves
        if (key == KEY_EXIT && lastKey == KEY_EXIT) page = 0;
        lastKey = key;
        return;
    }
    if (key == KEY_EXIT) {
        page = 0;
        BOARD_Backlight(1023);
        return;
    }
    switch (sel) {
    case D_DISPLAY:
        dispMode = (dispMode + 1) % 4;
        break;
    case D_LED:
        if (key == KEY_1) { green = !green; RADIO_GreenLed(green); }
        if (key == KEY_2) { red = !red; BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, red); }
        if (key == KEY_3) { torch = !torch; BOARD_Flashlight(torch); }
        if (key == KEY_UP && light < 10)  light++;
        if (key == KEY_DOWN && light > 0) light--;
        BOARD_Backlight(light * 102);
        break;
    case D_EEPROM:
        if (key == KEY_UP)   addr = (addr - 0x20) & 0x1FFF;
        if (key == KEY_DOWN) addr = (addr + 0x20) & 0x1FFF;
        if (key == KEY_1)    addr = (addr - 0x400) & 0x1FFF;
        if (key == KEY_7)    addr = (addr + 0x400) & 0x1FFF;
        break;
    default:
        if (Dangerous(sel) && key == KEY_MENU && !done) {
            if (!armed) armed = 1;
            else        { Run(sel); armed = 0; }
        }
        break;
    }
}

// ------------------------------------------------------------------ drawing
static void Line(int y, const char *s)
{
    GFX_Tiny(2, y, s);
}

static void DrawList(void)
{
    GFX_Header("SERVICE MODE", NULL, VERSION_TEXT);
    const int first = sel > 3 ? sel - 3 : 0;
    char num[4];
    for (int r = 0; r < 4 && first + r < D_COUNT; r++) {
        const int i = first + r, y = 13 + r * 11;
        sprintf(num, "%d", i + 1);
        GFX_Tiny(1, y + 2, num);
        GFX_Small(11, y, ITEMS[i]);
        if (i == sel) GFX_Invert(0, y - 1, GFX_W - 3, 10);
    }
    GFX_Fill(GFX_W - 1, 12, 1, 43, true);
    GFX_Fill(GFX_W - 2, 12 + first * 43u / D_COUNT, 2, 4 * 43 / D_COUNT, true);
    GFX_Fill(0, 56, GFX_W, 1, true);
    GFX_Tiny(2, 58, "MENU OPEN   EXIT RESTART");
}

static void DrawInfo(void)
{
    char s[32];
    const uint16_t mv = RADIO_BatteryVoltage();
    sprintf(s, "FIRMWARE %s  SETTINGS @1D00", VERSION_TEXT);            Line(13, s);
    sprintf(s, "CALL %s  GATEWAY %s", gSettings.call[0] ? gSettings.call : "-",
            gSettings.gateway[0] ? gSettings.gateway : "-");             Line(20, s);
    sprintf(s, "BATTERY %u.%02uV  %u%%", mv / 100, mv % 100, RADIO_BatteryPercent(mv)); Line(27, s);
    sprintf(s, "SMS STORED %d  UNREAD %d", SMS_Count(), SMS_Unread());  Line(34, s);
    uint8_t c[6];
    for (int i = 0; i < 6; i++)   // squelch calibration 2 m, level 3
        EEPROM_ReadBuffer(0x1E60 + i * 0x10 + 3, &c[i], 1);
    sprintf(s, "SQ CAL 2M L3 %02X %02X %02X %02X %02X %02X", c[0], c[1], c[2], c[3], c[4], c[5]); Line(41, s);
    sprintf(s, "PC LINK %s  SQUELCH %u", gSettings.pcLink ? "ON" : "OFF", gSettings.squelch); Line(48, s);
}

static void DrawRx(void)
{
    char s[32];
    RADIO_UpdateSquelch();
    const RadioSignal_t *g = RADIO_Signal();
    sprintf(s, "%d dBm", g->dBm);
    GFX_Small((GFX_W - GFX_SmallWidth(s)) / 2, 14, s);
    sprintf(s, "NOISE %u   GLITCH %u", g->noise, g->glitch);
    Line(27, s);
    sprintf(s, "SQUELCH %s   CHANNEL %s", RADIO_SquelchOpen() ? "OPEN" : "CLOSED",
            RADIO_ChannelBusy() ? "BUSY" : "FREE");
    Line(35, s);
    // RSSI bar -130 .. -50 dBm
    int w = g->dBm > -130 ? (g->dBm + 130u) * 120 / 80 : 0;
    if (w < 0) w = 0;
    if (w > 120) w = 120;
    GFX_Frame(3, 44, 122, 6);
    GFX_Fill(4, 45, w, 4, true);
}

static void DrawEeprom(void)
{
    char s[40];
    for (int r = 0; r < 4; r++) {
        uint8_t b[8];
        const uint16_t a = (addr + r * 8) & 0x1FFF;
        EEPROM_ReadBuffer(a, b, 8);
        sprintf(s, "%04X:%02X%02X%02X%02X%02X%02X%02X%02X", a, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
        Line(13 + r * 7, s);
        for (int i = 0; i < 8; i++)
            s[i] = b[i] >= 32 && b[i] < 127 ? b[i] : '.';
        s[8] = 0;
        GFX_Tiny(GFX_W - 33, 13 + r * 7, s);
    }
    Line(44, "UP/DOWN 32 BYTES  1/7 1 KB");
}

static void DrawItem(uint32_t now)
{
    char s[32];
    GFX_Header(ITEMS[sel], NULL, NULL);
    const char *foot = "EXIT = BACK";

    switch (sel) {
    case D_INFO:   DrawInfo(); break;
    case D_RX:     DrawRx();   break;
    case D_EEPROM: DrawEeprom(); break;
    case D_KEYS: {
        KEY_Code_t k = KEYBOARD_Poll();
        if (BOARD_PttPressed()) k = KEY_PTT;
        const char *n = k < KEY_INVALID ? KEY_NAMES[k] : "-";
        GFX_Small((GFX_W - GFX_SmallWidth(n)) / 2, 24, n);
        foot = "EXIT TWICE = BACK";
        break;
    }
    case D_DISPLAY:
        if (dispMode == 1) { GFX_Fill(0, 0, GFX_W, GFX_H, true); return; }
        if (dispMode == 2) { GFX_Clear(); return; }
        if (dispMode == 3) {
            for (int y = 0; y < GFX_H; y++)
                for (int x = 0; x < GFX_W; x++)
                    GFX_Pixel(x, y, ((x / 4) + (y / 4)) & 1);
            return;
        }
        Line(24, "ANY KEY: ALL ON, ALL OFF,");
        Line(31, "CHESS BOARD, BACK HERE");
        break;
    case D_LED:
        sprintf(s, "1 GREEN %s   2 RED %s", green ? "ON" : "OFF", red ? "ON" : "OFF"); Line(18, s);
        sprintf(s, "3 FLASHLIGHT %s", torch ? "ON" : "OFF");                          Line(26, s);
        sprintf(s, "UP/DOWN BACKLIGHT %u", light);                                    Line(34, s);
        break;
    default:   // dangerous items
        if (done) {
            GFX_Small((GFX_W - GFX_SmallWidth(done)) / 2, 26, done);
            break;
        }
        if (sel == D_SETTINGS) { Line(15, "ALL SETTINGS BACK TO DEFAULT."); Line(22, "CHANNELS AND SMS STAY."); }
        if (sel == D_SMS)      { Line(15, "DELETES ALL STORED SMS."); }
        if (sel == D_FWDATA)   { Line(15, "EEPROM 1C00-1DFF TO FF:"); Line(22, "SETTINGS AND SMS."); Line(29, "CHANNELS + CALIBRATION STAY."); }
        if (sel == D_CHANNELS) { Line(15, "ALL 200 CHANNELS + NAMES"); Line(22, "ARE ERASED. NO UNDO!"); Line(29, "CALIBRATION STAYS."); }
        if (armed && (now / 25) & 1)
            GFX_Small((GFX_W - GFX_SmallWidth("SURE? MENU AGAIN")) / 2, 40, "SURE? MENU AGAIN");
        else if (!armed)
            Line(42, "MENU = DO IT");
        break;
    }
    GFX_Fill(0, 56, GFX_W, 1, true);
    GFX_Tiny((GFX_W - GFX_TinyWidth(foot)) / 2, 58, foot);
}

void DIAG_Run(void)
{
    BOARD_Backlight(1023);
    RADIO_SetupRx(ACTIVE_VFO());

    // wait until SIDE 1 is let go
    while (KEYBOARD_Poll() != KEY_INVALID)
        SYSTEM_DelayMs(10);

    KEY_Code_t last = KEY_INVALID;
    uint32_t   downAt = 0;
    while (true) {
        const uint32_t now = CLOCK_Ticks();
        KEY_Code_t k = KEYBOARD_Poll();
        if (k != last) {
            if (k != KEY_INVALID) { Key(k); downAt = now; }
            last = k;
        } else if ((k == KEY_UP || k == KEY_DOWN) && now - downAt > 50) {
            Key(k);   // hold = repeat
            downAt = now - 42;
        }

        GFX_Clear();
        if (page == 0) DrawList();
        else           DrawItem(now);
        GFX_Flush();
        SYSTEM_DelayMs(20);
    }
}
