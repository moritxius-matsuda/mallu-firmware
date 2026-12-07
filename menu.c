/* Settings screen
 *
 *   SETTINGS                         VFO A
 *   ==================================
 *   >Groups< |  Setting    |  Config
 *   Repeater | TX Offset   | -007.600
 *   Radio    | Offset Dir  | -
 *   Audio    | Reverse     | OFF
 *   ...
 *
 * Keys: UP/DOWN select or change, MENU = one column to the right,
 *       EXIT = one column to the left (closes the menu from Groups),
 *       0-9 = type the TX offset (6 digits, 007600 = 7.600 MHz) or the callsign.
 *
 * Adding a setting: new ID in the enum, name in NAMES[], put it in a group,
 * then write how it is shown (Value) and changed (Change).
 */

#include "mainscreen.h"
#include <string.h>

#include "ax25.h"
#include "driver/st7565.h"
#include "external/printf/printf.h"
#include "gfx.h"
#include "menu.h"
#include "modem.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"
#include "textin.h"

#define VERSION_TEXT "1.8"
#define ROWS 6   // lines visible under the column titles

enum {
    I_OFFSET, I_DIR, I_REVERSE, I_CTCSS, I_BURST,                  // Repeater
    I_POWER, I_BW, I_STEP, I_MOD, I_TXLOCK, I_BUSYLOCK, I_ROGER, I_DW,   // Radio
    I_SQUELCH, I_VOLUME, I_MIC, I_VOX, I_KEYBEEP,                         // Audio
    I_BRIGHT, I_LIGHTOFF, I_LIGHTRX, I_CONTRAST, I_INVERT, I_BATSHOW,   // Display
    I_CALL, I_SMSACK, I_SMSRETRY, I_SMSDELAY, I_RPTDELAY, I_SMSALL, I_SMSBEEP, I_DIGI, I_RPTDATA, I_DTMFSPD, // SMS
    I_GATEWAY, I_PCLINK, I_NETPARTS, I_TNC, I_AFSK, I_DUAL,
    I_PAGER, I_RIC1, I_RIC2, I_PAGERVAR,                           // Pager                               // Internet
    I_TXTIME, I_KEYLOCK, I_BOOT, I_RESET, I_BATTERY, I_RXINFO, I_DATARX, I_DATAW, I_AXHEARD, I_VERSION,   // System
    I_CHNUM, I_CHNAME, I_CHFREQ, I_CHDEL,                          // Channel
};


static const char *const NAMES[] = {
    [I_OFFSET]   = "TX Offset",
    [I_DIR]      = "Offset Dir",
    [I_REVERSE]  = "Reverse",
    [I_CTCSS]    = "CTCSS",
    [I_BURST]    = "1750 Burst",
    [I_POWER]    = "TX Power",
    [I_BW]       = "Bandwidth",
    [I_STEP]     = "Step",
    [I_MOD]      = "Modulation",
    [I_TXLOCK]   = "TX Lock",
    [I_BUSYLOCK] = "Busy Lock",
    [I_ROGER]    = "Roger Beep",
    [I_DW]       = "Dual Watch",
    [I_SQUELCH]  = "Squelch",
    [I_VOLUME]   = "Volume",
    [I_MIC]      = "Mic Gain",
    [I_VOX]      = "VOX",
    [I_KEYBEEP]  = "Key Beep",
    [I_BRIGHT]   = "Brightness",
    [I_LIGHTOFF] = "Light Off",
    [I_LIGHTRX]  = "Light on RX",
    [I_CONTRAST] = "Contrast",
    [I_INVERT]   = "Invert",
    [I_BATSHOW]  = "Battery In",
    [I_CALL]     = "My Call",
    [I_SMSACK]   = "Auto ACK",
    [I_SMSRETRY] = "Retries",
    [I_SMSDELAY] = "TX Delay",
    [I_RPTDELAY] = "Rptr Delay",
    [I_SMSALL]   = "Show All",
    [I_SMSBEEP]  = "SMS Beep",
    [I_GATEWAY]  = "Gateway",
    [I_PCLINK]   = "PC Link",
    [I_NETPARTS] = "Max Parts",
    [I_TNC]      = "TNC Mode",
    [I_AFSK]     = "AFSK Baud",
    [I_DUAL]     = "Dual GW/PKT",
    [I_CHNUM]    = "Channel",
    [I_CHNAME]   = "Name",
    [I_CHFREQ]   = "Frequency",
    [I_CHDEL]    = "Delete",
    [I_AXHEARD]  = "AX25 Heard",
    [I_DIGI]     = "Digi",
    [I_RPTDATA]  = "Data Mode",
    [I_DTMFSPD]  = "DTMF Speed",
    [I_PAGER]    = "Pager",
    [I_RIC1]     = "RIC 1",
    [I_RIC2]     = "RIC 2",
    [I_PAGERVAR] = "Pager Var",
    [I_TXTIME]   = "TX Timeout",
    [I_KEYLOCK]  = "Key Lock",
    [I_BOOT]     = "Boot Screen",
    [I_RESET]    = "Reset All",
    [I_BATTERY]  = "Battery",
    [I_RXINFO]   = "RX Signal",
    [I_DATARX]   = "Data RX",
    [I_DATAW]    = "Data Test",
    [I_VERSION]  = "Firmware",
};

typedef struct {
    const char *name;
    uint8_t     count;
    uint8_t     items[10];
} Group_t;

#define CH_GROUP 1   // edits the memory channel "chNum" instead of the active VFO
static const Group_t GROUPS[] = {
    { "Repeater", 5, { I_OFFSET, I_DIR, I_REVERSE, I_CTCSS, I_BURST } },
    { "Channel", 10, { I_CHNUM, I_CHNAME, I_CHFREQ, I_OFFSET, I_DIR, I_CTCSS, I_POWER, I_BW, I_MOD, I_CHDEL } },
    { "Radio",    8, { I_POWER, I_BW, I_STEP, I_MOD, I_TXLOCK, I_BUSYLOCK, I_ROGER, I_DW } },
    { "Audio",    5, { I_SQUELCH, I_VOLUME, I_MIC, I_VOX, I_KEYBEEP } },
    { "Display",  6, { I_BRIGHT, I_LIGHTOFF, I_LIGHTRX, I_CONTRAST, I_INVERT, I_BATSHOW } },
    { "SMS",     10, { I_CALL, I_SMSACK, I_SMSRETRY, I_SMSDELAY, I_RPTDELAY, I_SMSALL, I_SMSBEEP, I_DIGI, I_RPTDATA, I_DTMFSPD } },
    { "Internet", 6, { I_GATEWAY, I_PCLINK, I_NETPARTS, I_TNC, I_AFSK, I_DUAL } },
    { "Pager",    4, { I_PAGER, I_RIC1, I_RIC2, I_PAGERVAR } },
    { "System",  10, { I_TXTIME, I_KEYLOCK, I_BOOT, I_RESET, I_BATTERY, I_RXINFO, I_DATARX, I_DATAW, I_AXHEARD, I_VERSION } },
};
#define GROUP_COUNT (sizeof(GROUPS) / sizeof(GROUPS[0]))

static const char *const DIR_TEXT[]   = { "OFF", "+", "-" };
static const char *const POWER_TEXT[] = { "LOW", "MID", "HIGH" };
static const char *const STEP_TEXT[STEP_COUNT] = { "2.5K", "5K", "6.25K", "10K", "12.5K", "20K", "25K", "50K", "100K" };
static const char *const BURST_TEXT[] = { "HOLD", "0.5 S", "1 S", "2 S" };
static const char *const ROGER_TEXT[] = { "OFF", "BEEP", "2 TONES" };

static uint8_t  column;          // 0 = Groups, 1 = Setting, 2 = Config
static uint8_t  group, item;
static char     input[7];        // typed offset digits
static uint8_t  inputLen;
static bool     resetArmed;
static TextIn_t callIn;

static uint8_t chNum;            // Channel group: the memory channel being edited
static Vfo_t   chEdit, chSaved;  // its values, and what is in the EEPROM

static bool IsCall(uint8_t id) { return id == I_CALL || id == I_GATEWAY || id == I_CHNAME; }
static char *CallOf(uint8_t id) { return id == I_GATEWAY ? gSettings.gateway : id == I_CHNAME ? chEdit.name : gSettings.call; }

static Vfo_t *ActiveVfo(void)
{
    return group == CH_GROUP ? &chEdit : ACTIVE_VFO();
}

static void ChLoad(void)   // free channel: starts as a copy of the VFO
{
    if (!RADIO_LoadChannel(chNum, &chEdit)) {
        chEdit = *ACTIVE_VFO();
        chEdit.name[0]   = 0;
        chEdit.isChannel = 1;
        chEdit.channel   = chNum;
    }
    chSaved = chEdit;
}

void MENU_Open(void)
{
    const Vfo_t *v = ACTIVE_VFO();
    chNum = v->isChannel ? v->channel : 0;
    ChLoad();
    column = 0;
    inputLen = 0;
    resetArmed = false;
}

static const char *OnOff(uint8_t v) { return v ? "ON" : "OFF"; }

// ------------------------------------------------------------------ values
static void Value(uint8_t id, char *out)
{
    const Vfo_t *v = ActiveVfo();

    switch (id) {
    case I_OFFSET: {
        const char sign = v->dir == OFFSET_PLUS ? '+' : v->dir == OFFSET_MINUS ? '-' : ' ';
        sprintf(out, "%c%03lu.%03lu", sign, v->offset / 100000, (v->offset / 100) % 1000);
        break;
    }
    case I_DIR:      strcpy(out, DIR_TEXT[v->dir]); break;
    case I_REVERSE:  strcpy(out, OnOff(v->reverse)); break;
    case I_CTCSS:
        if (v->ctcss) sprintf(out, CTCSS_RX(v->ctcss) ? "%u.%u TX+RX" : "%u.%u Hz", CTCSS_TONE(v->ctcss) / 10u, CTCSS_TONE(v->ctcss) % 10u);
        else          strcpy(out, "OFF");
        break;
    case I_BURST:    strcpy(out, BURST_TEXT[gSettings.burst]); break;
    case I_POWER:    strcpy(out, POWER_TEXT[v->power]); break;
    case I_BW:       strcpy(out, v->bw == BW_NARROW ? "NARR 12.5K" : "WIDE 25K"); break;
    case I_STEP:     strcpy(out, STEP_TEXT[v->step]); break;
    case I_MOD:      strcpy(out, v->mod == MOD_AM ? "AM (RX)" : "FM"); break;
    case I_TXLOCK:   strcpy(out, OnOff(gSettings.txLock)); break;
    case I_BUSYLOCK: strcpy(out, OnOff(gSettings.busyLock)); break;
    case I_ROGER:    strcpy(out, ROGER_TEXT[gSettings.roger]); break;
    case I_DW:       strcpy(out, gSettings.dualVoice ? (gSettings.dualVoice == 1 ? "A + B" : "C + D") : "OFF"); break;
    case I_SQUELCH:
        if (gSettings.squelch) sprintf(out, "%u", gSettings.squelch);
        else                   strcpy(out, "OPEN");
        break;
    case I_VOLUME:   sprintf(out, "%u", gSettings.volume); break;
    case I_MIC:      sprintf(out, "%u", gSettings.mic); break;
    case I_VOX:
        if (gSettings.vox) sprintf(out, "LEVEL %u", gSettings.voxLevel);
        else               strcpy(out, "OFF");
        break;
    case I_KEYBEEP:  strcpy(out, OnOff(gSettings.keyBeep)); break;
    case I_BRIGHT:   sprintf(out, "%u", gSettings.backlight); break;
    case I_LIGHTOFF:
        if (BL_TIMEOUT_S[gSettings.blTimeout]) sprintf(out, "%u S", BL_TIMEOUT_S[gSettings.blTimeout]);
        else                                   strcpy(out, "NEVER");
        break;
    case I_LIGHTRX:  strcpy(out, OnOff(gSettings.lightRx)); break;
    case I_CONTRAST: sprintf(out, "%u", gSettings.contrast); break;
    case I_INVERT:   strcpy(out, OnOff(gSettings.invert)); break;
    case I_BATSHOW:  strcpy(out, gSettings.batPercent ? "PERCENT" : "VOLT"); break;
    case I_CHNUM:
        sprintf(out, RADIO_ChannelValid(chNum) ? "CH%03u" : "CH%03u FREE", chNum + 1);
        break;
    case I_CHFREQ:
        if (inputLen) strcpy(out, input);
        else          MAIN_FormatFreq(out, chEdit.freq);
        break;
    case I_CHDEL:
        strcpy(out, !RADIO_ChannelValid(chNum) ? "-" : resetArmed ? "SURE? MENU" : "MENU = DEL");
        break;
    case I_CHNAME:
        if (!(column == 2 && GROUPS[group].items[item] == id)) { strcpy(out, chEdit.name[0] ? chEdit.name : "-"); break; }
        // fall through
    case I_CALL:
    case I_GATEWAY:
        if (column == 2 && GROUPS[group].items[item] == id)
            sprintf(out, "%s%s", CallOf(id), callIn.pending ? "" : "_");
        else
            strcpy(out, CallOf(id)[0] ? CallOf(id) : "NOT SET");
        break;
    case I_PCLINK:   strcpy(out, OnOff(gSettings.pcLink)); break;
    case I_DIGI:     strcpy(out, OnOff(gExt.digi)); break;
    case I_RPTDATA:  strcpy(out, gExt.rptData == 3 ? "FSK2" : gExt.rptData == 2 ? "DTMF ALL" : gExt.rptData ? "DTMF" : "FSK"); break;
    case I_DTMFSPD: {
        static const char *const SPEED[] = { "FAST", "NORMAL", "SLOW" };
        strcpy(out, SPEED[gExt.dtmfSpeed]);
        break;
    }
    case I_PAGER:    strcpy(out, OnOff(gExt.pager)); break;
    case I_PAGERVAR: sprintf(out, "%u", gExt.pagerVar + 1); break;
    case I_RIC1:
    case I_RIC2: {
        const char *r = gExt.ric[id - I_RIC1];
        if (column == 2 && GROUPS[group].items[item] == id) sprintf(out, "%s_", r);
        else strcpy(out, r[0] ? r : "NOT SET");
        break;
    }
    case I_NETPARTS: sprintf(out, "%u (%u)", gSettings.netParts, gSettings.netParts * 49); break;
    case I_SMSACK:   strcpy(out, OnOff(gSettings.smsAck)); break;
    case I_SMSRETRY: sprintf(out, "%u", gSettings.smsRetry); break;
    case I_SMSDELAY: sprintf(out, "%u MS", SMS_DELAY_MS[gSettings.smsDelay]); break;
    case I_RPTDELAY: sprintf(out, "%u MS", RPT_DELAY_MS[gSettings.rptDelay]); break;
    case I_SMSALL:   strcpy(out, OnOff(gSettings.smsAll)); break;
    case I_SMSBEEP:  strcpy(out, OnOff(gSettings.smsBeep)); break;
    case I_TXTIME:   sprintf(out, "%u S", TX_TIMEOUT_S[gSettings.txTimeout]); break;
    case I_KEYLOCK:
        if (KEYLOCK_S[gSettings.keyLock]) sprintf(out, "AUTO %uS", KEYLOCK_S[gSettings.keyLock]);
        else                              strcpy(out, "HOLD #");
        break;
    case I_BOOT:     strcpy(out, gSettings.bootScreen ? "CALL" : "OFF"); break;
    case I_RESET:    strcpy(out, resetArmed ? "SURE? MENU" : "MENU = YES"); break;
    case I_BATTERY: {
        const uint16_t mv = RADIO_BatteryVoltage();
        sprintf(out, "%u.%02uV %u%%", mv / 100, mv % 100, RADIO_BatteryPercent(mv));
        break;
    }
    case I_RXINFO: {   // live: RSSI, noise and glitch indicator (squelch closes on noise > ~60)
        const RadioSignal_t *sg = RADIO_Signal();
        sprintf(out, "%d/%u/%u", sg->dBm, sg->noise, sg->glitch);   // dBm / noise / glitch
        break;
    }
    case I_TNC: {
        static const char *const TNC[] = { "K5 FSK", "AX.25 V1", "AX.25 V2" };
        strcpy(out, TNC[gExt.tncMode]);
        break;
    }
    case I_AFSK:     sprintf(out, "%u BD", 1080u + 12u * gExt.afskTrim); break;
    case I_DUAL:     if (gSettings.dual) sprintf(out, "%c / %c", 'A' + DUAL_GW(), 'A' + DUAL_PKT()); else strcpy(out, "OFF"); break;
    case I_AXHEARD: {   // AX.25: last station, good / bad frames
        const Ax25Stats_t *a = AX25_Stats();
        sprintf(out, "%s %u/%u", a->call[0] ? a->call : "-", a->ok, a->bad);
        break;
    }
    case I_DATARX: {   // sync found / packets / CRC ok, first word of the last packet (534D = ours)
        const ModemStats_t *st = MODEM_Stats();
        sprintf(out, "S%uP%uC%u", st->sync, st->pkt, SMS_Test()->ok);   // C = our own CRC good
        break;
    }
    case I_DATAW: {    // received test packets: count, wrong bits, first wrong byte
        const SmsTest_t *t = SMS_Test();
        if (t->n) sprintf(out, "%u:E%u@%u%s", t->n, t->err, t->first, t->crc ? "" : "!");   // ! = CRC wrong
        else      strcpy(out, "UP=SEND");
        break;
    }
    case I_VERSION:  strcpy(out, VERSION_TEXT); break;
    default:         out[0] = 0;
    }
}

// step through 0..max, wrapping around
static uint8_t Cycle(uint8_t v, int dir, uint8_t min, uint8_t max)
{
    if (dir > 0) return v >= max ? min : v + 1;
    return v <= min ? max : v - 1;
}

// returns true when the radio has to be retuned
static bool Change(uint8_t id, int dir)
{
    Vfo_t *v = ActiveVfo();

    switch (id) {
    case I_CHNUM:
        chNum = Cycle(chNum, dir, 0, 199);
        ChLoad();
        return false;
    case I_CHFREQ: {
        const uint32_t f = v->freq + dir * STEPS[v->step];
        if (f >= FREQ_MIN && f <= FREQ_MAX) v->freq = f;
        return false;
    }
    case I_OFFSET:
        if (dir > 0 && v->offset + 10000 < 10000000) v->offset += 10000;   // 100 kHz
        if (dir < 0 && v->offset >= 10000)            v->offset -= 10000;
        return true;
    case I_DIR:      v->dir     = Cycle(v->dir, dir, 0, 2);               return true;
    case I_REVERSE:  v->reverse = !v->reverse;                            return true;
    case I_CTCSS:    v->ctcss   = Cycle(v->ctcss, dir, 0, 100);           return false;
    case I_POWER:    v->power   = Cycle(v->power, dir, 0, 2);             return false;
    case I_BW:       v->bw      = !v->bw;                                 return true;
    case I_STEP:     v->step    = Cycle(v->step, dir, 0, STEP_COUNT - 1); return false;
    case I_MOD:      v->mod     = !v->mod;                                return true;
    case I_SQUELCH:  gSettings.squelch   = Cycle(gSettings.squelch, dir, 0, 9);   return false;
    case I_VOLUME:   gSettings.volume    = Cycle(gSettings.volume, dir, 1, 10);   return true;
    case I_MIC:      gSettings.mic       = Cycle(gSettings.mic, dir, 1, 5);       return true;
    case I_BRIGHT:   gSettings.backlight = Cycle(gSettings.backlight, dir, 1, 10); return false;
    case I_LIGHTOFF: gSettings.blTimeout = Cycle(gSettings.blTimeout, dir, 0, 5); return false;
    case I_TXTIME:   gSettings.txTimeout = Cycle(gSettings.txTimeout, dir, 0, 4); return false;
    case I_BURST:    gSettings.burst     = Cycle(gSettings.burst, dir, 0, 3);     return false;
    case I_TXLOCK:   gSettings.txLock   ^= 1;                                     return false;
    case I_BUSYLOCK: gSettings.busyLock ^= 1;                                     return false;
    case I_ROGER:    gSettings.roger     = Cycle(gSettings.roger, dir, 0, 2);     return false;
    case I_DW:       gSettings.dualVoice = Cycle(gSettings.dualVoice, dir, 0, 2); return false;
    case I_VOX: {    // OFF, 1..10
        const uint8_t n = Cycle(gSettings.vox ? gSettings.voxLevel : 0, dir, 0, 10);
        gSettings.vox = n != 0;
        if (n) gSettings.voxLevel = n;
        return true;
    }
    case I_KEYBEEP:  gSettings.keyBeep  ^= 1;                                     return false;
    case I_LIGHTRX:  gSettings.lightRx  ^= 1;                                     return false;
    case I_CONTRAST:
        gSettings.contrast = Cycle(gSettings.contrast, dir, 1, 20);
        ST7565_SetLook(11 + gSettings.contrast * 2, gSettings.invert);
        return false;
    case I_INVERT:
        gSettings.invert ^= 1;
        ST7565_SetLook(11 + gSettings.contrast * 2, gSettings.invert);
        return false;
    case I_BATSHOW:  gSettings.batPercent ^= 1;                                   return false;
    case I_SMSACK:   gSettings.smsAck   ^= 1;                                     return false;
    case I_SMSRETRY: gSettings.smsRetry  = Cycle(gSettings.smsRetry, dir, 0, 3);  return false;
    case I_SMSDELAY: gSettings.smsDelay  = Cycle(gSettings.smsDelay, dir, 0, 4);  return false;
    case I_RPTDELAY: gSettings.rptDelay = Cycle(gSettings.rptDelay, dir, 0, 4);      return false;
    case I_SMSALL:   gSettings.smsAll   ^= 1;                                     return false;
    case I_SMSBEEP:  gSettings.smsBeep  ^= 1;                                     return false;
    case I_KEYLOCK:  gSettings.keyLock   = Cycle(gSettings.keyLock, dir, 0, 3);   return false;
    case I_BOOT:     gSettings.bootScreen ^= 1;                                   return false;
    case I_PCLINK:   gSettings.pcLink ^= 1;                                       return false;
    case I_DIGI:     gExt.digi ^= 1;                                              return false;
    case I_RPTDATA:  gExt.rptData = Cycle(gExt.rptData, dir, 0, 3);               return true;
    case I_DTMFSPD:  gExt.dtmfSpeed = Cycle(gExt.dtmfSpeed, dir, 0, 2);           return false;
    case I_DATARX:   MODEM_ResetStats();                                          return false;
    case I_AXHEARD:  AX25_ResetStats();                                           return false;
    case I_TNC:      gExt.tncMode = Cycle(gExt.tncMode, dir, 0, 2);               return true;
    case I_DATAW:    if (gExt.tncMode) AX25_SendTest(); else SMS_SendTest();      return false;
    case I_AFSK:     gExt.afskTrim = Cycle(gExt.afskTrim, dir, 0, 20);             return true;
    case I_DUAL:     gSettings.dual = Cycle(gSettings.dual, dir, 0, 4);             return true;
    case I_PAGER:    gExt.pager ^= 1;                                             return true;
    case I_PAGERVAR: gExt.pagerVar = Cycle(gExt.pagerVar, dir, 0, 3);             return true;
    case I_NETPARTS: gSettings.netParts = Cycle(gSettings.netParts, dir, 1, 20);   return false;
    default:         return false;   // read only or an action
    }
}

// ------------------------------------------------------------------ keys
static MenuResult_t Key(KEY_Code_t key, uint32_t now);

MenuResult_t MENU_Key(KEY_Code_t key, uint32_t now)
{
    MenuResult_t r = Key(key, now);
    if (group == CH_GROUP && memcmp(&chEdit, &chSaved, sizeof(chEdit))) {   // a channel value changed
        RADIO_SaveChannel(chNum, &chEdit);
        chSaved = chEdit;
        Vfo_t *v = ACTIVE_VFO();
        if (v->isChannel && v->channel == chNum) {   // the radio is on this channel: use it now
            RADIO_LoadChannel(chNum, v);
            if (r == MENU_STAY) r = MENU_RETUNE;
        }
    }
    return r;
}

static MenuResult_t Key(KEY_Code_t key, uint32_t now)
{
    const Group_t *g  = &GROUPS[group];
    const uint8_t  id = g->items[item];

    // typing the own callsign
    if (column == 2 && IsCall(id) && TEXTIN_Key(&callIn, key, now))
        return MENU_STAY;

    // delete the channel: MENU twice
    if (column == 2 && id == I_CHDEL && key == KEY_MENU && RADIO_ChannelValid(chNum)) {
        if (!resetArmed) { resetArmed = true; return MENU_STAY; }
        RADIO_SaveChannel(chNum, NULL);
        ChLoad();
        resetArmed = false;
        column = 1;
        return MENU_STAY;
    }

    // typing the channel frequency: 6 digits, 439175 = 439.175 MHz
    if (column == 2 && id == I_CHFREQ && key <= KEY_9) {
        input[inputLen++] = '0' + key;
        input[inputLen] = 0;
        if (inputLen == 6) {
            uint32_t khz = 0;
            for (int i = 0; i < 6; i++) khz = khz * 10 + (input[i] - '0');
            if (khz * 100 >= FREQ_MIN && khz * 100 <= FREQ_MAX) chEdit.freq = khz * 100;
            inputLen = 0;
        }
        return MENU_STAY;
    }

    // factory reset: MENU twice
    if (column == 2 && id == I_RESET && key == KEY_MENU) {
        if (!resetArmed) { resetArmed = true; return MENU_STAY; }
        SETTINGS_Defaults();
        SMS_DeleteAll();
        SETTINGS_Save();
        ST7565_SetLook(11 + gSettings.contrast * 2, gSettings.invert);
        resetArmed = false;
        column = 0;
        return MENU_RETUNE;
    }
    resetArmed = false;

    // typing a RIC: digits, * = delete
    if (column == 2 && (id == I_RIC1 || id == I_RIC2)) {
        char *r = gExt.ric[id - I_RIC1];
        const int n = strlen(r);
        if (key <= KEY_9) { if (n < 7) { r[n] = '0' + key; r[n + 1] = 0; } return MENU_STAY; }
        if (key == KEY_STAR) { if (n) r[n - 1] = 0; return MENU_STAY; }
        if (key == KEY_UP || key == KEY_DOWN) return MENU_STAY;
    }

    // typing the TX offset
    if (column == 2 && id == I_OFFSET && key <= KEY_9) {
        input[inputLen++] = '0' + key;
        input[inputLen] = 0;
        if (inputLen == 6) {
            uint32_t khz = 0;
            for (int i = 0; i < 6; i++)
                khz = khz * 10 + (input[i] - '0');
            ActiveVfo()->offset = khz * 100;
            inputLen = 0;
            return MENU_RETUNE;
        }
        return MENU_STAY;
    }

    switch (key) {
    case KEY_UP:
    case KEY_DOWN: {
        const int dir = key == KEY_UP ? -1 : 1;   // UP = one line up
        if (column == 2 && IsCall(id)) return MENU_STAY;
        if (column == 0) { group = Cycle(group, dir, 0, GROUP_COUNT - 1); item = 0; }
        if (column == 1) item = Cycle(item, dir, 0, g->count - 1);
        if (column == 2) {
            inputLen = 0;
            return Change(id, -dir) ? MENU_RETUNE : MENU_STAY;   // UP = bigger value
        }
        return MENU_STAY;
    }
    case KEY_MENU:
        if (column == 1 && IsCall(g->items[item]))
            TEXTIN_Start(&callIn, CallOf(g->items[item]), g->items[item] == I_CHNAME ? 10 : CALL_LEN, true);
        if (column < 2) column++;
        else            { column = 1; inputLen = 0; }
        return MENU_STAY;
    case KEY_EXIT:
        if (inputLen)    { inputLen = 0; return MENU_STAY; }
        if (column == 0) { SETTINGS_Save(); return MENU_CLOSED; }
        column--;
        return MENU_STAY;
    default:
        return MENU_STAY;
    }
}

// ------------------------------------------------------------------ drawing
#define COL0_X 0
#define COL0_W 33
#define COL1_X 35
#define COL1_W 49
#define COL2_X 86
#define COL2_W 42
#define ROW_Y  22
#define ROW_H  7

static void Title(int x, int w, const char *name, bool active)
{
    char text[12];
    sprintf(text, active ? ">%s<" : "%s", name);
    GFX_Tiny(x + (w - GFX_TinyWidth(text)) / 2, 13, text);
}

static void Cell(int x, int w, int row, const char *text, bool selected)
{
    const int y = ROW_Y + row * ROW_H;
    GFX_Tiny(x + (x ? 2 : 1), y, text);
    if (selected)
        GFX_Invert(x, y - 1, w, ROW_H);
}

void MENU_Draw(uint32_t now)
{
    TEXTIN_Tick(&callIn, now);
    char text[16];
    const Group_t *g = &GROUPS[group];

    GFX_Clear();

    // header
    GFX_Small((GFX_W - GFX_SmallWidth("SETTINGS")) / 2, 0, "SETTINGS");
    char vn[6] = "VFO A";
    vn[4] += gSettings.active;
    GFX_Tiny(GFX_W - 20, 1, vn);
    GFX_Fill(0, 9, GFX_W, 2, true);

    // column lines
    GFX_Fill(COL1_X - 2, 11, 2, GFX_H - 11, true);
    GFX_Fill(COL2_X - 2, 11, 2, GFX_H - 11, true);

    Title(COL0_X, COL0_W, "Groups",  column == 0);
    Title(COL1_X, COL1_W, "Setting", column == 1);
    Title(COL2_X, COL2_W, "Config",  column == 2);

    const unsigned firstGroup = group >= ROWS ? group - ROWS + 1 : 0;
    for (unsigned i = firstGroup; i < GROUP_COUNT && i < firstGroup + ROWS; i++)
        Cell(COL0_X, COL0_W, i - firstGroup, GROUPS[i].name, i == group);

    const unsigned first = item >= ROWS ? item - ROWS + 1 : 0;
    if (first)                   GFX_Tiny(COL1_X + 1, 13, "^");            // more above
    if (g->count > first + ROWS) GFX_Tiny(COL1_X + COL1_W - 4, 13, "v");   // more below

    for (unsigned i = first; i < g->count && i < first + ROWS; i++) {
        const uint8_t id = g->items[i];
        const unsigned row = i - first;
        Cell(COL1_X, COL1_W, row, NAMES[id], column >= 1 && i == item);

        if (column == 2 && i == item && inputLen) {
            // offset being typed: 007.6__
            char shown[9] = "___.___";
            for (int k = 0, p = 0; k < inputLen; k++, p++) {
                if (p == 3) p++;
                shown[p] = input[k];
            }
            strcpy(text, shown);
        } else {
            Value(id, text);
        }
        Cell(COL2_X, COL2_W, row, text, column == 2 && i == item);
    }

    GFX_Flush();
}
