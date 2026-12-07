/* mallu firmware (DF5LC, OK8LC) for the Quansheng UV-K5 - main loop
 *
 * Keys on the main screen:
 *   UP / DOWN   frequency +/- step (VFO) or next / previous channel (hold = fast)
 *   0-9         type a frequency (6 digits: 439175) or a channel (3 digits: 012)
 *   *           switch VFO <-> memory channel
 *   #           reverse on/off          hold #: lock / unlock the keys
 *   EXIT        switch between A and B, or cancel typing
 *   MENU        menu: SMS, Settings, Internet
 *   PTT         transmit (amateur bands only)
 *   SIDE 1      1750 Hz tone burst
 *   SIDE 2      short: save the VFO into a memory channel, hold: flashlight (other screens: press)
 *
 * Program flow: start.S -> Main() -> endless loop, one pass every 10 ms.
 * SystickHandler() is called by the hardware every 10 ms.
 */

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "board.h"
#include "clock.h"
#include "driver/bk4819.h"
#include "driver/keyboard.h"
#include "driver/st7565.h"
#include "driver/system.h"
#include "driver/systick.h"
#include "diag.h"
#include "fc.h"
#include "fmradio.h"
#include "driver/uart.h"
#include "gfx.h"
#include "external/printf/printf.h"
#include "launcher.h"
#include "mainscreen.h"
#include "textin.h"
#include "menu.h"
#include "netui.h"
#include "pclink.h"
#include "modem.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"
#include "smsui.h"

#define VERSION_TEXT "1.8"

// ------------------------------------------------------------------ timer
static volatile uint32_t ticks;   // +1 every 10 ms

void SystickHandler(void)          // name is fixed in start.S
{
    ticks++;
}

uint32_t CLOCK_Ticks(void)
{
    return ticks;
}

static bool Passed(uint32_t when)
{
    return CLOCK_Passed(ticks, when);
}

void _putchar(char c)   // printf() goes to the programming cable
{
    UART_Send(&c, 1);
}

// ------------------------------------------------------------------ state
enum { SCR_MAIN, SCR_LAUNCH, SCR_SETTINGS, SCR_SMS, SCR_NET, SCR_FM, SCR_FC };

static uint8_t    screen;
static uint8_t    smsReturn;       // where EXIT goes after an SMS popped up
static uint8_t    netReturn;       // the same for an Internet answer
static MainView_t view = { .saveCh = -1 };
static char       entry[8];        // digits typed on the main screen
static uint8_t    entryLen;
static bool       txBlocked;       // after a timeout or "TX locked": wait for PTT release
static uint32_t   txStart;
static uint32_t   toneUntil;       // 1750 Hz burst with a fixed length
static uint32_t   messageUntil;
static uint32_t   lightOffAt;      // 0 = stays on
static uint32_t   saveAt;          // 0 = nothing to save
static uint32_t   lastKeyAt;
static bool       flashlight;

// saving the VFO into a memory channel (side key 2)
static int16_t  saveCh = -1;   // target channel, -1 = not saving
static char     saveName[11];
static TextIn_t saveIn;
static bool       channelBusy;
static bool       pcOnly;
static uint32_t   netBeepAt;       // Internet answer: beep once the parts stop coming
static bool       fnArmed;         // F (#) pressed: the next key does what is printed on it
static uint32_t   fnUntil;
static KEY_Code_t ignoreRelease = KEY_INVALID;   // this key stopped the scan: its release does nothing
static int8_t     scanDir;         // 0 = no scan, +1 / -1
static uint32_t   scanNextAt, scanHoldUntil;
static uint8_t    quadFrom, quadHeard;   // 4-VFO scan: VFO before the start, VFO last heard (0xFF = none)
static bool       voxTx;           // VOX keys the transmitter
static uint32_t   voxStopAt, voxIgnoreUntil, fmRefreshAt;          // k5gate.py runs: only frequency and TX power

static Vfo_t *Active(void)
{
    return ACTIVE_VFO();
}

static void Message(const char *text)
{
    view.message = text;
    messageUntil = ticks + 2 * TICKS_PER_S;
}

static void Changed(void)   // radio setting changed: retune now, save in 3 s
{
    RADIO_SetupRx(Active());
    view.rxOpen = false;
    saveAt = ticks + 3 * TICKS_PER_S;
}

static void LightOn(void)
{
    BOARD_Backlight(gSettings.backlight * 102);
    const uint8_t s = BL_TIMEOUT_S[gSettings.blTimeout];
    lightOffAt = s ? ticks + s * TICKS_PER_S : 0;
    if (lightOffAt == 0 && s)
        lightOffAt = 1;
}

static void Beep(uint16_t hz, uint16_t ms)
{
    RADIO_Beep(Active(), hz, ms);
    RADIO_GreenLed(false);
    view.rxOpen = false;   // squelch and speaker are checked again
    voxIgnoreUntil = ticks + 50;
    FM_Refresh();
}

// ------------------------------------------------------------------ pop-up
// A message that came in while another screen is open: drawn on top of every
// screen (GFX_Overlay), MENU opens it, EXIT closes the pop-up.
enum { POP_NONE, POP_SMS, POP_NET };
static uint8_t popup;
static char    popFrom[8];

static void Popup(uint8_t kind, const char *from)
{
    popup = kind;
    strncpy(popFrom, from, 7);
    popFrom[7] = 0;
}

static void CloseRadioApp(void)   // FM radio / frequency catch off, normal receive again
{
    if (screen != SCR_FM && screen != SCR_FC)
        return;
    if (screen == SCR_FM) FM_Close();
    else                  FC_Close();
    screen = SCR_MAIN;
    Changed();
}

static bool Stuck(void)   // waiting for an Internet answer: the pop-up cannot open anything
{
    return screen == SCR_NET && NETUI_Waiting();
}

void GFX_Overlay(void)
{
    if (!popup || screen == SCR_MAIN)
        return;
    const char *title = popup == POP_SMS ? "NEW SMS" : "INTERNET ANSWER";
    GFX_Fill(6, 12, 116, 40, false);
    GFX_Frame(6, 12, 116, 40);
    GFX_Frame(8, 14, 112, 36);
    GFX_Small((GFX_W - GFX_SmallWidth(title)) / 2, 15, title);
    GFX_Invert(8, 14, 112, 9);
    GFX_Small((GFX_W - GFX_SmallWidth(popFrom)) / 2, 27, popFrom);
    const char *hint = Stuck() ? "EXIT = OK, READ IT LATER" : "MENU = OPEN  EXIT = LATER";
    GFX_Tiny((GFX_W - GFX_TinyWidth(hint)) / 2, 41, hint);
}

static void PopupKey(KEY_Code_t key)
{
    if (key == KEY_EXIT) {
        popup = POP_NONE;
        return;
    }
    if (key != KEY_MENU)
        return;
    if (Stuck()) {
        popup = POP_NONE;
        return;
    }
    CloseRadioApp();
    const uint8_t from = screen;
    if (from == SCR_SETTINGS) SETTINGS_Save();
    if (popup == POP_SMS) {
        if (from != SCR_SMS) smsReturn = from;
        screen = SCR_SMS;
        SMSUI_OpenNewest();
    } else {
        if (from != SCR_NET) netReturn = from;
        screen = SCR_NET;
        NETUI_OpenAnswer(true);
    }
    popup = POP_NONE;
}

static void TwoTones(uint16_t a, uint16_t b)
{
    Beep(a, 60);
    SYSTEM_DelayMs(60);
    Beep(b, 80);
}

// ------------------------------------------------------------------ keys
enum { EV_NONE, EV_PRESS, EV_LONG, EV_RELEASE };

static KEY_Code_t heldKey = KEY_INVALID;
static KEY_Code_t evKey;
static bool       evWasLong;

// key events after 10 ms debounce: press, long press (0.8 s), release.
// UP/DOWN repeat while held.
static uint8_t KeyEvent(void)
{
    static KEY_Code_t last = KEY_INVALID;
    static uint32_t   downAt, repeatAt;
    static bool       longDone;

    const KEY_Code_t now = KEYBOARD_Poll();
    uint8_t ev = EV_NONE;

    if (now == last) {
        if (now != heldKey) {
            if (heldKey != KEY_INVALID) {
                evKey     = heldKey;
                evWasLong = longDone;
                heldKey   = KEY_INVALID;
                ev        = EV_RELEASE;
            } else {
                heldKey  = evKey = now;
                downAt   = ticks;
                repeatAt = ticks + 50;
                longDone = false;
                ev       = EV_PRESS;
            }
        } else if (heldKey != KEY_INVALID) {
            if (!longDone && ticks - downAt >= 80) {
                longDone = true;
                evKey    = heldKey;
                ev       = EV_LONG;
            } else if ((heldKey == KEY_UP || heldKey == KEY_DOWN) && Passed(repeatAt)) {
                repeatAt = ticks + 8;
                evKey    = heldKey;
                ev       = EV_PRESS;
            }
        }
    }
    last = now;
    return ev;
}

static void EntryShow(void)
{
    static char shown[10];
    Vfo_t *v = Active();

    if (v->isChannel) {
        strcpy(shown, "CH ---");
        memcpy(shown + 3, entry, entryLen);
    } else {
        strcpy(shown, "___.___");
        for (int k = 0, p = 0; k < entryLen; k++, p++) {
            if (p == 3) p++;
            shown[p] = entry[k];
        }
    }
    view.entry = shown;
}

static void EntryDigit(KEY_Code_t key)
{
    Vfo_t *v = Active();
    entry[entryLen++] = '0' + key;

    uint32_t n = 0;
    for (int i = 0; i < entryLen; i++)
        n = n * 10 + (entry[i] - '0');

    if (v->isChannel && entryLen == 3) {
        if (!RADIO_LoadChannel(n - 1, v)) Message("CHANNEL EMPTY");
        else                              Changed();
        entryLen = 0;
    } else if (!v->isChannel && entryLen == 6) {
        const uint32_t f = n * 100;   // kHz -> 10 Hz
        if (f < FREQ_MIN || f > FREQ_MAX) Message("OUT OF RANGE");
        else { v->freq = f; Changed(); }
        entryLen = 0;
    }

    if (entryLen) EntryShow();
    else          view.entry = NULL;
}

static void MainKey(KEY_Code_t key)
{
    Vfo_t *v = Active();

    if (key <= KEY_9) {
        EntryDigit(key);
        return;
    }

    switch (key) {
    case KEY_EXIT:
        if (entryLen) { entryLen = 0; view.entry = NULL; break; }
        gSettings.active ^= 1;
        Changed();
        break;

    case KEY_UP:
    case KEY_DOWN: {
        const int dir = key == KEY_UP ? 1 : -1;
        if (v->isChannel) {
            const int ch = RADIO_NextChannel(v->channel, dir);
            if (ch >= 0) RADIO_LoadChannel(ch, v);
        } else {
            const uint32_t f = v->freq + dir * STEPS[v->step];
            if (f >= FREQ_MIN && f <= FREQ_MAX) v->freq = f;
        }
        Changed();
        break;
    }

    case KEY_MENU:
        entryLen = 0;
        view.entry = NULL;
        screen = SCR_LAUNCH;
        break;

    default:
        break;
    }
}

// ------------------------------------------------------------------ key functions
// What is printed on the keys: F (#) and then the key, or hold the key.
typedef struct { uint32_t lo, hi, home; const char *name; } Band_t;
static const Band_t BANDS[] = {   // 10 Hz units
    {  FREQ_MIN,   5000000,  2850000, "BAND 18-50 MHZ" },
    {   5000000,   7600000,  5151000, "BAND 50-76 MHZ" },
    {   7600000,  10800000, 10000000, "BAND 76-108 MHZ" },
    {  10800000,  13600000, 12150000, "BAND 108-136 AIR (AM)" },
    {  13600000,  17400000, 14550000, "BAND 136-174 MHZ (2 M)" },
    {  17400000,  35000000, 20000000, "BAND 174-350 MHZ" },
    {  35000000,  40000000, 38000000, "BAND 350-400 MHZ" },
    {  40000000,  47000000, 43350000, "BAND 400-470 MHZ (70 CM)" },
    {  47000000, FREQ_MAX,  50000000, "BAND 470-1300 MHZ" },
};
#define BAND_COUNT (int)(sizeof(BANDS) / sizeof(BANDS[0]))
static uint32_t bandLast[BAND_COUNT];   // last frequency in each band (until switched off)

static int BandOf(uint32_t f)
{
    for (int i = 0; i < BAND_COUNT; i++)
        if (f >= BANDS[i].lo && f < BANDS[i].hi) return i;
    return BAND_COUNT - 1;
}

static void NextBand(Vfo_t *v)
{
    if (v->isChannel) { v->isChannel = 0; v->name[0] = 0; }   // bands are VFO only
    const int b = BandOf(v->freq), n = (b + 1u) % BAND_COUNT;
    bandLast[b] = v->freq;
    v->freq = bandLast[n] ? bandLast[n] : BANDS[n].home;
    v->mod  = n == 3 ? MOD_AM : MOD_FM;   // air band is AM
    if (n == 3 || b == 3) v->dir = OFFSET_OFF;
    v->reverse = 0;
    Message(BANDS[n].name);
    Changed();
}

static void VfoMr(Vfo_t *v)   // VFO <-> memory channel
{
    if (v->isChannel) {
        v->isChannel = 0;
        v->name[0] = 0;
        Message("VFO MODE");
    } else {
        const int ch = RADIO_ChannelValid(v->channel) ? v->channel : RADIO_NextChannel(-1, 1);
        if (ch < 0) { Message("NO CHANNELS STORED"); return; }
        RADIO_LoadChannel(ch, v);
        Message("CHANNEL MODE");
    }
    Changed();
}

static void ShiftCycle(Vfo_t *v)   // repeater shift: OFF -> minus -> plus -> OFF
{
    static char text[24];
    if (v->dir == OFFSET_OFF) {
        if (!v->offset) {   // usual shift of the band
            const uint32_t f = RADIO_RxFreq(v);
            v->offset = (f >= 43000000 && f < 44000000) ? 760000 :
                        (f >= 14400000 && f < 14600000) ? 60000 :
                        (f >= 2800000  && f < 2970000)  ? 10000 : 0;
        }
        if (!v->offset) { Message("SET OFFSET: SETTINGS>REPEATER"); return; }
        v->dir = OFFSET_MINUS;
    } else if (v->dir == OFFSET_MINUS) {
        v->dir = OFFSET_PLUS;
    } else {
        v->dir = OFFSET_OFF;
        v->reverse = 0;
    }
    if (v->dir == OFFSET_OFF) {
        strcpy(text, "SHIFT OFF");
    } else {
        char f[16];
        MAIN_FormatFreq(f, v->offset);
        sprintf(text, "SHIFT %c%s MHZ", v->dir == OFFSET_MINUS ? '-' : '+', f);
    }
    Message(text);
    Changed();
}

static void Function(KEY_Code_t key, bool held)
{
    static char text[24];
    Vfo_t *v = Active();
    fnArmed = view.fn = false;
    entryLen = 0;
    view.entry = NULL;
    if (pcOnly && key != KEY_6 && key != KEY_8) { Message("PC LINK: FREQ, POWER, SHIFT"); return; }

    switch (key) {
    case KEY_0:   // FM broadcast radio
        screen = SCR_FM;
        FM_Open();
        break;
    case KEY_1: NextBand(v); break;
    case KEY_2: {   // A -> B -> C -> D
        static char vn[6] = "VFO A";
        gSettings.active = (gSettings.active + 1) & 3;
        vn[4] = 'A' + gSettings.active;
        Message(vn);
    }
        Changed();
        break;
    case KEY_3: VfoMr(v); break;
    case KEY_4:   // frequency catch
        screen = SCR_FC;
        FC_Open(ticks);
        break;
    case KEY_5:   // Internet
        NETUI_Open();
        netReturn = SCR_MAIN;
        screen = SCR_NET;
        break;
    case KEY_6:   // H / M / L
        v->power = (v->power + 1u) % 3;
        Message(v->power == POWER_HIGH ? "TX POWER HIGH" : v->power == POWER_MID ? "TX POWER MID" : "TX POWER LOW");
        Changed();
        break;
    case KEY_7:   // VOX
        gSettings.vox ^= 1;
        if (gSettings.vox) sprintf(text, "VOX ON - LEVEL %u", gSettings.voxLevel);
        else               strcpy(text, "VOX OFF");
        Message(text);
        voxIgnoreUntil = ticks + 100;
        Changed();
        break;
    case KEY_8:   // R: hold 8 = repeater shift, F+8 = reverse
        if (held) {
            ShiftCycle(v);
        } else {
            if (v->dir == OFFSET_OFF) { Message("NO SHIFT - NOTHING TO REVERSE"); break; }
            v->reverse ^= 1;
            Message(v->reverse ? "REVERSE ON" : "REVERSE OFF");
            Changed();
        }
        break;
    case KEY_9:   // quick SMS
        SMSUI_OpenWrite();
        smsReturn = SCR_MAIN;
        screen = SCR_SMS;
        break;
    default:
        break;
    }
}

// ------------------------------------------------------------------ scan (*)
static void ScanStop(void)
{
    if (!scanDir) return;
    if (view.quad) {   // back to where it was, or (UP/DOWN) quadHeard was put there before
        gSettings.active = quadFrom;
        RADIO_SetupRx(Active());
    }
    scanDir = 0;
    view.scanning = view.quad = false;
    saveAt = ticks + 3 * TICKS_PER_S;
}

static void ScanStart(void)
{
    Vfo_t *v = Active();
    if (v->isChannel && RADIO_NextChannel(v->channel, 1) < 0) { Message("NO CHANNELS STORED"); return; }
    scanDir = 1;
    view.scanning = true;
    scanNextAt = ticks + 10;
    scanHoldUntil = 0;
    entryLen = 0;
    view.entry = NULL;
}

// 4-VFO scan (hold *): A, B, C, D in turn, 150 ms each; a signal holds it, 3 s after it goes on
static void QuadStart(void)
{
    quadFrom  = gSettings.active;
    quadHeard = 0xFF;
    scanDir   = 1;
    view.scanning = view.quad = true;
    scanNextAt = ticks + 15;
    scanHoldUntil = 0;
    entryLen = 0;
    view.entry = NULL;
}

// next frequency / channel every 100 ms; a signal stops it, 3 s after the signal it goes on
static void ScanTick(void)
{
    if (!scanDir) return;
    if (screen != SCR_MAIN || view.txOn) { ScanStop(); return; }
    if (channelBusy) {
        quadHeard = gSettings.active;
        scanHoldUntil = ticks + 3 * TICKS_PER_S;
        return;
    }
    if (scanHoldUntil && !Passed(scanHoldUntil)) return;
    scanHoldUntil = 0;
    if (!Passed(scanNextAt)) return;
    if (view.quad) {
        gSettings.active = (gSettings.active + 1) & 3;
        RADIO_SetupRx(Active());
        view.rxOpen = false;
        scanNextAt = ticks + 15;
        return;
    }

    Vfo_t *v = Active();
    if (v->isChannel) {
        const int ch = RADIO_NextChannel(v->channel, scanDir);
        if (ch >= 0) RADIO_LoadChannel(ch, v);
    } else {
        const Band_t *b = &BANDS[BandOf(v->freq)];
        const int32_t step = STEPS[v->step];
        int32_t f = (int32_t)v->freq + scanDir * step;
        if (f >= (int32_t)b->hi) f = b->lo;
        if (f < (int32_t)b->lo)  f = (int32_t)b->hi - step;
        v->freq = f;
    }
    RADIO_SetupRx(v);
    view.rxOpen = false;
    scanNextAt = ticks + 10;
}

// ------------------------------------------------------------------ dual watch
// One receiver, two frequencies that take turns every 120 ms: gateway (SMS) and packet (AX.25),
// or two VFOs for voice. A signal, own TX, an SMS being sent or a frame waiting for the air keeps
// the radio on its frequency.
static uint32_t dualNext, dualHold;
static uint8_t  dualAt = 0xFF, dualHome;   // VFO dual watch put us on / the user's VFO (stays on the screen)

static void DualGo(uint8_t vfo)
{
    dualAt = gSettings.active = vfo;
    RADIO_SetupRx(Active());
    view.rxOpen = false;
    dualNext = ticks + 12;
}

static void DualTick(void)
{
    if (scanDir || FM_On() || screen == SCR_SETTINGS)   // menu edits the active VFO
        return;
    uint8_t a, b, want = 0xFF;
    if (gSettings.dual) {
        a = DUAL_GW();
        b = DUAL_PKT();
        want = SMS_Sending() ? a : PCLINK_TxPending() ? b : 0xFF;
    } else if (gSettings.dualVoice) {
        a = (gSettings.dualVoice - 1) * 2;
        b = a + 1;
    } else {
        return;
    }
    if (gSettings.active != dualAt) dualHome = gSettings.active;   // the user chose a VFO
    if (dualHome != a && dualHome != b) dualHome = a;
    if (want != 0xFF) {
        if (gSettings.active != want) DualGo(want);
        dualHold = ticks + 300;   // the answer comes on the same frequency
        return;
    }
    if (channelBusy || view.rxOpen) {
        dualHold = ticks + (gSettings.dual ? 150 : 300);   // voice: time to answer
        return;
    }
    if (!Passed(dualHold) || !Passed(dualNext))
        return;
    DualGo(gSettings.active == a ? b : a);
}

// ------------------------------------------------------------------ VOX
static void VoxIrq(uint16_t irq)
{
    if (!gSettings.vox) { voxTx = false; return; }
    const bool found = irq & BK4819_REG_02_VOX_FOUND, lost = irq & BK4819_REG_02_VOX_LOST;
    if (found) {
        voxStopAt = 0;
        if (!voxTx && Passed(voxIgnoreUntil) && !view.rxOpen && !SMS_Sending() && !scanDir && !pcOnly &&
            screen != SCR_FM && screen != SCR_FC && !(screen == SCR_NET && NETUI_Waiting()))
            voxTx = true;
    } else if (lost && voxTx) {
        voxStopAt = ticks + TICKS_PER_S;   // 1 s after the voice ends
    }
    if (voxTx && voxStopAt && Passed(voxStopAt)) {
        voxTx = false;
        voxStopAt = 0;
    }
}

static void OpenApp(int app)
{
    switch (app) {
    case APP_SMS:      SMSUI_Open(); smsReturn = SCR_LAUNCH; screen = SCR_SMS; break;
    case APP_SETTINGS: MENU_Open();  screen = SCR_SETTINGS; break;
    case APP_NET:      NETUI_Open(); netReturn = SCR_LAUNCH; screen = SCR_NET; break;
    case APP_BACK:     screen = SCR_MAIN; break;
    default: break;
    }
}

static void SaveStart(void)
{
    saveCh = 0;
    while (saveCh < 199 && RADIO_ChannelValid(saveCh)) saveCh++;   // first free channel
    view.saveName = NULL;
}

static void SaveKey(KEY_Code_t key)
{
    if (!view.saveName) {   // 1. choose the channel
        if (key == KEY_UP || key == KEY_DOWN) {
            saveCh = (saveCh + (key == KEY_UP ? 1u : 199u)) % 200;
        } else if (key == KEY_MENU) {
            Vfo_t old;
            saveName[0] = 0;
            if (RADIO_LoadChannel(saveCh, &old)) strcpy(saveName, old.name);
            TEXTIN_Start(&saveIn, saveName, 10, true);
            view.saveName = saveName;
        } else if (key == KEY_EXIT) {
            saveCh = -1;
            Message("NOT SAVED");
        }
    } else if (key == KEY_MENU || key == KEY_EXIT) {   // 2. name: MENU = with name, EXIT = without
        Vfo_t c = *Active();
        if (key == KEY_EXIT) saveName[0] = 0;
        strcpy(c.name, saveName);
        RADIO_SaveChannel(saveCh, &c);
        static char note[24];
        sprintf(note, "SAVED CH%03u %s", saveCh + 1, saveName);
        Message(note);
        saveCh = -1;
    } else {
        TEXTIN_Key(&saveIn, key, ticks);
    }
    view.saveCh = saveCh;
}

static void HandleKeys(void)
{
    const uint8_t ev = KeyEvent();
    if (ev == EV_NONE || evKey == KEY_PTT)
        return;

    const KEY_Code_t key = evKey;
    lastKeyAt = ticks;
    LightOn();

    if (screen == SCR_MAIN && view.dw && gSettings.active != dualHome)
        DualGo(dualHome);       // dual watch: keys act on the user's VFO
    dualHold = ticks + 300;
    if (screen == SCR_MAIN && ev == EV_PRESS)
        RADIO_VisitEnd(true);    // a key pressed on the main screen: back to the user's own channel
    if (key == KEY_SIDE2 && screen == SCR_MAIN) {   // short = save channel, hold = flashlight
        if (ev == EV_LONG) {
            flashlight = !flashlight;
            BOARD_Flashlight(flashlight);
        } else if (ev == EV_RELEASE && !evWasLong && !view.locked && !scanDir && !pcOnly && saveCh < 0) {
            SaveStart();
            view.saveCh = saveCh;
        }
        return;
    }

    if (ev == EV_LONG) {
        if (screen != SCR_MAIN || saveCh >= 0) return;
        if (key == KEY_F) {
            fnArmed = view.fn = false;
            view.locked = !view.locked;
            Message(view.locked ? "KEYS LOCKED" : "KEYS UNLOCKED");
        } else if (key <= KEY_9 && !view.locked && !scanDir) {
            Function(key, true);   // hold = what is printed on the key
        } else if (key == KEY_STAR && !view.locked && !scanDir && !pcOnly) {
            QuadStart();
            Message("QUAD SCAN A B C D");
        }
        return;
    }

    if (ev == EV_RELEASE) {
        // digits, * and # act when let go: holding them does something else
        if (key == ignoreRelease) { ignoreRelease = KEY_INVALID; return; }
        if (saveCh >= 0) return;   // the save dialog works on key presses
        if (screen != SCR_MAIN || evWasLong || view.locked)
            return;
        if (key == KEY_F) {
            if (pcOnly) {   // PC link mode: # = TX power
                Vfo_t *v = Active();
                v->power = (v->power + 1u) % 3;
                Message(v->power == POWER_HIGH ? "TX POWER HIGH" : v->power == POWER_MID ? "TX POWER MID" : "TX POWER LOW");
                Changed();
            } else {
                fnArmed = view.fn = !fnArmed;
                fnUntil = ticks + 5 * TICKS_PER_S;
            }
        } else if (key == KEY_STAR) {
            fnArmed = view.fn = false;
            if (pcOnly) Message("PC LINK: FREQ, POWER, SHIFT");
            else        ScanStart();
        } else if (key <= KEY_9) {
            if (fnArmed) Function(key, false);
            else         MainKey(key);   // frequency / channel digits
        }
        return;
    }

    // ---- key pressed
    if (key == KEY_SIDE2) {
        flashlight = !flashlight;
        BOARD_Flashlight(flashlight);
        return;
    }
    if (key == KEY_SIDE1) {
        toneUntil = ticks + (gSettings.burst == 1 ? 50 : gSettings.burst == 2 ? 100 : 200);
        return;
    }
    if (gSettings.keyBeep)
        Beep(1000, 15);

    if (popup && screen != SCR_MAIN) {
        PopupKey(key);
        return;
    }
    popup = POP_NONE;   // the main screen shows new SMS by itself

    switch (screen) {
    case SCR_MAIN:
        if (view.locked) { Message("LOCKED - HOLD # TO UNLOCK"); break; }
        if (saveCh >= 0) { SaveKey(key); break; }
        if (scanDir && view.quad) {   // UP/DOWN = stay on the VFO heard last, other keys = back
            const bool stay = (key == KEY_UP || key == KEY_DOWN) && quadHeard != 0xFF;
            if (stay) quadFrom = quadHeard;
            ScanStop();
            ignoreRelease = key;
            Message(stay ? "STAYING ON LAST HEARD" : "QUAD SCAN STOPPED");
            Changed();
            break;
        }
        if (scanDir) {   // UP/DOWN = direction, any other key stops
            if (key == KEY_UP || key == KEY_DOWN) scanDir = key == KEY_UP ? 1 : -1;
            else { ScanStop(); ignoreRelease = key; Message("SCAN STOPPED"); }
            break;
        }
        if (pcOnly && (key == KEY_MENU || key == KEY_EXIT)) { Message("PC LINK: FREQ, POWER, SHIFT"); break; }
        if (key == KEY_UP || key == KEY_DOWN || key == KEY_MENU || key == KEY_EXIT) {
            const bool wasFn = fnArmed;
            fnArmed = view.fn = false;
            if (!(wasFn && key == KEY_EXIT)) MainKey(key);   // EXIT after F only cancels F
        }
        break;

    case SCR_FM:
        if (!FM_Key(key, ticks)) {
            screen = SCR_MAIN;
            Changed();
        }
        break;

    case SCR_FC: {
        const uint8_t r = FC_Key(key, ticks);
        if (r == FC_STAY) break;
        FC_Close();
        if (r == FC_TAKE) {
            FC_Result(Active());
            Message("FREQUENCY TAKEN");
        }
        screen = SCR_MAIN;
        Changed();
        break;
    }

    case SCR_LAUNCH:
        OpenApp(LAUNCHER_Key(key));
        break;

    case SCR_SETTINGS: {
        const MenuResult_t r = MENU_Key(key, ticks);
        if (r == MENU_RETUNE) Changed();
        if (r == MENU_CLOSED) screen = SCR_LAUNCH;
        LightOn();   // brightness may have changed
        break;
    }

    case SCR_SMS:
        if (!SMSUI_Key(key, ticks))
            screen = smsReturn;
        break;

    case SCR_NET:
        if (!NETUI_Key(key, ticks))
            screen = netReturn;
        break;

    }
}

// ------------------------------------------------------------------ transmit
static void StopTx(void)
{
    RADIO_StopTx(Active());
    view.txOn = view.tx1750 = false;
    view.rxOpen = false;   // squelch is checked again from scratch
}

static void HandleTx(void)
{
    const bool ptt  = BOARD_PttPressed();
    const bool tone = screen == SCR_MAIN &&
                      (gSettings.burst ? !Passed(toneUntil) : heldKey == KEY_SIDE1);
    const bool want = ptt || tone || voxTx;

    if (!want) {
        txBlocked = false;
        if (view.txOn) {
            if (!view.tx1750 && gSettings.roger)
                RADIO_Roger(gSettings.roger);
            StopTx();
        }
        return;
    }

    if (view.txOn) {
        view.txSeconds = (ticks - txStart) / TICKS_PER_S;
        if (view.txSeconds >= TX_TIMEOUT_S[gSettings.txTimeout]) {
            StopTx();
            txBlocked = true;
            Message("TX TIMEOUT");
        }
        return;
    }

    if (txBlocked)
        return;

    // waiting for an Internet answer: no TX, it would cover the answer
    if (screen == SCR_NET && NETUI_Waiting()) {
        NETUI_PttBlocked(ticks);
        txBlocked = true;
        return;
    }

    // PTT brings back the main screen
    popup = POP_NONE;
    ScanStop();
    CloseRadioApp();
    if (screen == SCR_SETTINGS) SETTINGS_Save();
    screen = SCR_MAIN;

    const char *why = NULL;
    if (gSettings.txLock)                       why = "TX LOCK IS ON";
    else if (!RADIO_TxAllowed(Active()))        why = "TX LOCKED - NO HAM BAND";
    else if (gSettings.busyLock && view.rxOpen) why = "CHANNEL BUSY";
    if (why) {
        Message(why);
        txBlocked = true;
        return;
    }

    view.tx1750    = tone && !ptt;
    view.txOn      = true;
    view.txSeconds = 0;
    txStart        = ticks;
    RADIO_StartTx(Active(), view.tx1750);
}

// ------------------------------------------------------------------ receive
static void HandleRx(void)
{
    RADIO_UpdateSquelch();
    view.rssi   = RADIO_Signal()->dBm;
    const bool open = RADIO_SquelchOpen();
    channelBusy = RADIO_ChannelBusy();

    if (open && !view.rxOpen && gSettings.lightRx)
        LightOn();
    if (FM_On())
        FM_Squelch(open);
    if (open != view.rxOpen) {
        view.rxOpen = open;
        if (!FM_On()) BOARD_Speaker(open);
        RADIO_GreenLed(open);
        if (!open) voxIgnoreUntil = ticks + 50;   // the speaker must not key the VOX
    }
}

// ------------------------------------------------------------------ SMS
static void SmsNote(const char *text)
{
    Message(text);
    SMSUI_Note(text, ticks);
}

static void HandleSms(void)
{
    const uint8_t ev = SMS_Tick(ticks, channelBusy);
    if (!ev)
        return;

    if (ev & SMS_EV_TX) {      // the radio was sending: check the squelch again
        RADIO_GreenLed(false);
        view.rxOpen = false;
    }

    if (ev & SMS_EV_NEW) {
        LightOn();
        if (gSettings.smsBeep)
            TwoTones(1200, 1600);
        if (screen == SCR_MAIN || screen == SCR_LAUNCH) {
            smsReturn = screen;
            screen    = SCR_SMS;
            SMSUI_OpenNewest();
        } else {
            Popup(POP_SMS, SMS_Get(0) ? SMS_Get(0)->call : "");
        }
    }
    if (ev & SMS_EV_NET) {     // part of an Internet answer
        const bool first = NETUI_TakeStarted();
        if (screen == SCR_MAIN || screen == SCR_LAUNCH) {
            netReturn = screen;
            screen    = SCR_NET;
            NETUI_OpenAnswer(true);
        } else if (!(screen == SCR_NET && NETUI_AnswerCame()) && first) {
            Popup(POP_NET, gSettings.gateway);
        }
        if (first)
            LightOn();
        if (first || netBeepAt)   // beep when no part came for 1.5 s: a beep now would miss the next part
            netBeepAt = ticks + 150;
    }
    if ((ev & SMS_EV_REJECTED) && !(ev & SMS_EV_FAILED) && screen != SCR_NET)
        Message("INTERNET ANSWER REJECTED");

    PCLINK_SmsDone(ev);
    NETUI_SmsEvent(ev, ticks);
    if (SMS_DoneTag() != SMS_TAG_USER)   // Internet request or PC: no notes
        return;
    if (ev & SMS_EV_DELIVERED) SmsNote("SMS DELIVERED");
    if (ev & SMS_EV_SENT)      SmsNote("SMS SENT TO ALL");
    if (ev & SMS_EV_FAILED)    SmsNote((ev & SMS_EV_TX_LOCKED) ? "SMS: TX NOT ALLOWED HERE" : "SMS NOT DELIVERED");
}

// ------------------------------------------------------------------ PC link mode
// k5gate.py started: main screen only, frequency and TX power, SMS not kept
static void PcOnlyCheck(void)
{
    const bool on = PCLINK_PcOnly(ticks);
    if (on == pcOnly)
        return;
    pcOnly = view.pcOnly = on;
    SMS_SetStore(!on);
    if (on) {
        if (screen == SCR_SETTINGS) SETTINGS_Save();
        screen     = SCR_MAIN;
        popup      = POP_NONE;
        entryLen   = 0;
        view.entry = NULL;
        Message("PC LINK MODE ON");
    } else {
        Message("PC LINK MODE OFF");
    }
}

// ------------------------------------------------------------------ screen
static void Draw(void)
{
    view.unread  = SMS_Unread();
    view.smsBusy = SMS_Sending();
    view.pcLink  = gSettings.pcLink;
    view.vox     = gSettings.vox;
    view.dw      = gSettings.dual || gSettings.dualVoice;
    view.home    = view.dw ? dualHome : gSettings.active;

    switch (screen) {
    case SCR_MAIN:
        if (view.saveName) TEXTIN_Tick(&saveIn, ticks);
        MAIN_Draw(&view);
        break;
    case SCR_LAUNCH:   LAUNCHER_Draw(view.unread); break;
    case SCR_SETTINGS: MENU_Draw(ticks);           break;
    case SCR_SMS:      SMSUI_Draw(ticks);          break;
    case SCR_NET:      NETUI_Draw(ticks);          break;
    case SCR_FM:       GFX_Clear(); FM_Draw(ticks); GFX_Flush(); break;
    case SCR_FC:       GFX_Clear(); FC_Draw(ticks); GFX_Flush(); break;
    }
}

// ------------------------------------------------------------------ main
void Main(void)
{
    SYSTICK_Init();       // first: the delay functions need it
    BOARD_Init();
    UART_Init();
    RADIO_Init();
    SETTINGS_Load();
    SMS_Init();
    ST7565_SetLook(11 + gSettings.contrast * 2, gSettings.invert);
    if (DIAG_Requested())   // upper side key held while switching on
        DIAG_Run();
    PCLINK_Init();
    ST7565_SetLook(11 + gSettings.contrast * 2, gSettings.invert);
    LightOn();

    if (gSettings.bootScreen && gSettings.call[0]) {
        MAIN_DrawBoot(gSettings.call, VERSION_TEXT);
        SYSTEM_DelayMs(1500);
    }

    RADIO_SetupRx(Active());

    uint32_t nextFrame = 0, nextBattery = 0;

    while (true) {
        HandleKeys();

        if (BOARD_PttPressed())
            LightOn();

        HandleTx();

        PCLINK_Poll();
        if (!view.txOn && screen != SCR_FC) {   // frequency catch: the chip is busy measuring
            DualTick();
            HandleRx();
            HandleSms();
            RADIO_VisitTick(!channelBusy && !view.rxOpen && !SMS_Sending() && !PCLINK_TxPending() && !NETUI_Waiting());
            if (PCLINK_Tick(ticks, channelBusy)) {   // data frame went out
                RADIO_GreenLed(false);
                view.rxOpen = false;
            }
            PcOnlyCheck();
        }

        if (view.txOn) { MODEM_PollIrq(); dualHold = ticks + 300; }   // dual watch: stay for the answer
        const uint16_t irq = MODEM_TakeIrq();
        RADIO_ToneIrq(irq);
        VoxIrq(irq);
        ScanTick();
        if (screen == SCR_FM) FM_Tick(ticks);
        if (screen == SCR_FC) FC_Tick(ticks);
        if (fnArmed && Passed(fnUntil)) fnArmed = view.fn = false;
        if (FM_On() && Passed(fmRefreshAt)) {   // a packet or beep may have changed the audio path
            fmRefreshAt = ticks + TICKS_PER_S;
            if (!view.rxOpen) FM_Refresh();
        }

        if (netBeepAt && Passed(netBeepAt) && !view.txOn && !SMS_Sending()) {
            netBeepAt = 0;
            if (gSettings.smsBeep)
                TwoTones(1600, 1200);
        }

        // automatic key lock on the main screen
        const uint8_t lockS = KEYLOCK_S[gSettings.keyLock];
        if (lockS && screen == SCR_MAIN && !view.locked && Passed(lastKeyAt + lockS * TICKS_PER_S)) {
            view.locked = true;
            Message("KEYS LOCKED");
        }

        if (saveAt && Passed(saveAt) && !view.txOn && screen != SCR_SETTINGS) {
            SETTINGS_Save();
            saveAt = 0;
        }

        if (lightOffAt && Passed(lightOffAt) && !view.txOn && !view.rxOpen) {
            BOARD_Backlight(0);
            lightOffAt = 0;
        }

        if (Passed(nextBattery)) {
            nextBattery = ticks + TICKS_PER_S;
            view.battery = RADIO_BatteryVoltage();
        }

        if (view.message && Passed(messageUntil))
            view.message = NULL;

        if (Passed(nextFrame)) {
            nextFrame = ticks + 10;
            Draw();
        }

        // wait for the next 10 ms tick
        const uint32_t t = ticks;
        while (ticks == t) {}
    }
}
