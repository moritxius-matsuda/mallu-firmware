/* Radio logic. The TX sequence and the power calibration follow the
 * UV-K5 open firmware step by step (radio.c, functions.c, frequencies.c).
 */
#include <string.h>

#include "board.h"
#include "clock.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "driver/system.h"
#include "modem.h"
#include "radio.h"
#include "settings.h"

const uint16_t STEPS[STEP_COUNT] = { 250, 500, 625, 1000, 1250, 2000, 2500, 5000, 10000 };

const uint16_t CTCSS_TONES[50] = {
     670,  693,  719,  744,  770,  797,  825,  854,  885,  915,
     948,  974, 1000, 1035, 1072, 1109, 1148, 1188, 1230, 1273,
    1318, 1365, 1413, 1462, 1514, 1567, 1598, 1622, 1655, 1679,
    1713, 1738, 1773, 1799, 1835, 1862, 1899, 1928, 1966, 1995,
    2035, 2065, 2107, 2181, 2257, 2291, 2336, 2418, 2503, 2541
};

// the 7 bands of the power calibration table in the EEPROM (lower limits)
static const uint32_t BAND_LOWER[7] = { 5000000, 10800000, 13700000, 17400000, 35000000, 40000000, 47000000 };
static const uint32_t BAND_UPPER[7] = { 7600000, 13700000, 17400000, 35000000, 40000000, 47000000, 60000000 };

// transmitting is only allowed here (German amateur bands, 10 Hz units)
static const uint32_t TX_BANDS[][2] = {
    { 14400000, 14600000 },   //   2 m
    { 43000000, 44000000 },   //  70 cm
};

static const uint8_t MIC_GAIN[5] = { 3, 8, 16, 24, 31 };   // same as the open firmware

static uint8_t  attributes[200];        // 0xFF = channel empty
static uint16_t batteryCal = 2000;      // ADC value at 7.6 V

// ------------------------------------------------------------------ frequencies
uint32_t RADIO_RxFreq(const Vfo_t *v)
{
    if (v->reverse && v->dir != OFFSET_OFF) {
        Vfo_t t = *v;
        t.reverse = 0;
        return RADIO_TxFreq(&t);
    }
    return v->freq;
}

uint32_t RADIO_TxFreq(const Vfo_t *v)
{
    if (v->reverse && v->dir != OFFSET_OFF)
        return v->freq;
    if (v->dir == OFFSET_PLUS)  return v->freq + v->offset;
    if (v->dir == OFFSET_MINUS) return v->freq - v->offset;
    return v->freq;
}

bool RADIO_TxAllowed(const Vfo_t *v)
{
    if (v->mod != MOD_FM)
        return false;
    const uint32_t f = RADIO_TxFreq(v);
    for (unsigned i = 0; i < sizeof(TX_BANDS) / sizeof(TX_BANDS[0]); i++)
        if (f >= TX_BANDS[i][0] && f <= TX_BANDS[i][1])
            return true;
    return false;
}

// ------------------------------------------------------------------ power
// base + (b - a) * num / den, rounded toward base; unsigned so the K5 needs no signed division
static uint8_t Step(uint8_t base, uint8_t a, uint8_t b, uint32_t num, uint32_t den)
{
    return b >= a ? base + (b - a) * num / den : base - (a - b) * num / den;
}

// FREQUENCY_CalculateOutputPower from the open firmware, same results
static uint8_t Interpolate(uint8_t low, uint8_t mid, uint8_t high, int32_t lower, int32_t middle, int32_t upper, int32_t f)
{
    if (f <= lower) return low;
    if (upper <= f) return high;
    if (f <= middle) return Step(mid, low, mid, f - lower, middle - lower);
    return Step(mid, mid, high, f - middle, upper - middle);
}

// PA bias for this frequency and power level, from the factory calibration
static uint8_t PowerBias(uint32_t f, uint8_t power)
{
    int band = 6;
    while (band > 0 && f < BAND_LOWER[band])
        band--;

    uint8_t txp[3];
    EEPROM_ReadBuffer(0x1ED0 + (band * 16) + (power * 3), txp, 3);

    return Interpolate(txp[0], txp[1], txp[2],
                       BAND_LOWER[band], (BAND_LOWER[band] + BAND_UPPER[band]) / 2, BAND_UPPER[band], f);
}

// ------------------------------------------------------------------ squelch
// Like the original firmware: a signal needs enough RSSI AND little noise AND few glitches.
// With RSSI alone a high noise floor (PC, USB cable, a second radio next to it)
// keeps the squelch open and makes the channel look busy all the time.
typedef struct { uint16_t rssiOpen, rssiClose; uint8_t noiseOpen, noiseClose, glitchOpen, glitchClose; } Squelch_t;

static Squelch_t sqUser, sqBusy;   // the user's level, and the level for "channel busy"
static bool      sqOpen, busyOpen, toneOk;
static RadioSignal_t signal;

static void LoadSquelch(Squelch_t *q, uint32_t f, uint8_t level)
{
    if (level == 0) {   // OPEN
        *q = (Squelch_t){ 0, 0, 127, 127, 255, 255 };
        return;
    }
    // factory calibration, open firmware RADIO_ConfigureSquelchAndOutputPower
    const uint16_t base = f < 17400000 ? 0x1E60 : 0x1E00;
    uint8_t c[6];
    EEPROM_ReadBuffer(base + 0x00 + level, &c[0], 1);   // RSSI open
    EEPROM_ReadBuffer(base + 0x10 + level, &c[1], 1);   // RSSI close
    EEPROM_ReadBuffer(base + 0x20 + level, &c[2], 1);   // noise open
    EEPROM_ReadBuffer(base + 0x30 + level, &c[3], 1);   // noise close
    EEPROM_ReadBuffer(base + 0x40 + level, &c[4], 1);   // glitch close
    EEPROM_ReadBuffer(base + 0x50 + level, &c[5], 1);   // glitch open

    const bool ok = c[0] >= 20 && c[0] < 200 && c[1] <= c[0] && c[1] >= 10 &&
                    c[2] && c[2] < 128 && c[3] >= c[2] && c[3] < 128 &&
                    c[5] && c[4] >= c[5] && c[4] < 255;
    if (ok) {
        *q = (Squelch_t){ c[0], c[1], c[2], c[3], c[5], c[4] };
        return;
    }
    // no calibration: RSSI level 1 = -122 dBm ... 9 = -106 dBm (raw = 2 * (dBm + 160))
    const uint16_t r = 2 * (38 + 2 * level);
    *q = (Squelch_t){ r, r - 6, 72 - level * 4, 77 - level * 4, 60 - level * 5, 70 - level * 5 };
}

static bool SquelchStep(const Squelch_t *q, bool open)
{
    if (!open)
        return signal.rssiRaw >= q->rssiOpen && signal.noise <= q->noiseOpen && signal.glitch <= q->glitchOpen;
    return !(signal.rssiRaw < q->rssiClose || signal.noise > q->noiseClose || signal.glitch > q->glitchClose);
}

void RADIO_UpdateSquelch(void)
{
    signal.rssiRaw = BK4819_ReadRegister(BK4819_REG_67) & 0x01FF;
    signal.dBm     = signal.rssiRaw / 2 - 160;
    signal.noise   = BK4819_ReadRegister(BK4819_REG_65) & 0x7F;
    signal.glitch  = BK4819_ReadRegister(BK4819_REG_63) & 0xFF;
    sqOpen   = SquelchStep(&sqUser, sqOpen) && toneOk;
    busyOpen = SquelchStep(&sqBusy, busyOpen);
}

bool RADIO_SquelchOpen(void)  { return sqOpen; }

void RADIO_ToneIrq(uint16_t irq)   // CTCSS RX: tone found / lost (only reported while it is on)
{
    if (irq & BK4819_REG_02_CTCSS_FOUND) toneOk = true;
    if (irq & BK4819_REG_02_CTCSS_LOST)  toneOk = false;
}
bool RADIO_ChannelBusy(void)  { return busyOpen || (sqOpen && gSettings.squelch); }
const RadioSignal_t *RADIO_Signal(void) { return &signal; }

// ------------------------------------------------------------------ RX / TX
void RADIO_GreenLed(bool on)
{
    BK4819_ToggleGpioOut(BK4819_GPIO6_PIN2_GREEN, on);
}

void RADIO_Init(void)
{
    BK4819_Init();

    // battery calibration (open firmware: settings.c)
    uint16_t cal[6];
    EEPROM_ReadBuffer(0x1F40, cal, sizeof(cal));
    if (cal[3] > 1000 && cal[3] < 3000)
        batteryCal = cal[3];

    EEPROM_ReadBuffer(0x0D60, attributes, sizeof(attributes));
}

void RADIO_SetupRx(const Vfo_t *v)
{
    const uint32_t f = RADIO_RxFreq(v);

    BOARD_Speaker(false);
    BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, false);
    BK4819_SetupPowerAmplifier(0, 0);
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, false);
    BK4819_WriteRegister(BK4819_REG_70, 0);   // tone generator off (after 1750 Hz)
    BK4819_ExitSubAu();                        // no CTCSS
    BK4819_WriteRegister(BK4819_REG_24, 0);   // no DTMF
    BK4819_WriteRegister(BK4819_REG_3F, 0);   // no chip interrupts

    BK4819_SetFilterBandwidth(v->bw == BW_NARROW ? BK4819_FILTER_BW_NARROW : BK4819_FILTER_BW_WIDE, false);
    BK4819_WriteRegister(BK4819_REG_7D, 0xE940 | MIC_GAIN[gSettings.mic - 1]);
    BK4819_SetFrequency(f);
    BK4819_PickRXFilterPathBasedOnFrequency(f);
    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, true);

    // repeater channel (shift on, not reversed) or simplex: modulation from the settings
    // pager channel: POCSAG instead of SMS packets
    // dual watch: packet VFO in the TNC mode, gateway VFO always SMS packets
    const bool ax = gExt.tncMode && (!gSettings.dual || v == SETTINGS_Vfo(DUAL_PKT()));
    MODEM_SetMode(gExt.pager && RADIO_RxFreq(v) == PAGER_FREQ ? MODEM_POCSAG
                : ax ? MODEM_AX25
                : gExt.rptData == 3 ? MODEM_MFSK
                : gExt.rptData == 2 || (gExt.rptData && v->dir != OFFSET_OFF && !v->reverse) ? MODEM_DTMF : MODEM_FSK);

    // volume: AF RX gain 2 (0.5 dB steps), DAC gain at max like the open firmware.
    // The chip's DTMF decoder hears the audio after this gain and loses most digits above
    // volume 5 (on air: volume 1 and 5 decode, 9 and 10 do not): DTMF data stops there.
    // In every mode with the DTMF decoder on (DTMF, FSK, FSK2) the level is halved (-6 dB,
    // 12 steps): strong signals overdrive the decoder.
    const uint8_t md = MODEM_Mode();
    uint8_t vol = gSettings.volume;
    if (md == MODEM_DTMF && vol > 5) vol = 5;
    uint16_t gain = 63 - (10 - vol) * 4;
    if (md == MODEM_DTMF || md == MODEM_FSK || md == MODEM_MFSK) gain -= 12;
    BK4819_WriteRegister(BK4819_REG_48, (11u << 12) | (gain << 4) | 15u);

    BK4819_SetCompander(0);
    BK4819_InitAGC(v->mod == MOD_AM);
    BK4819_SetAF(v->mod == MOD_AM ? BK4819_AF_AM : BK4819_AF_FM);
    BK4819_WriteRegister(BK4819_REG_3D, 0x2AAB);
    const uint16_t r73 = BK4819_ReadRegister((BK4819_REGISTER_t)0x73);   // AFC off for AM
    BK4819_WriteRegister((BK4819_REGISTER_t)0x73, (r73 & ~(1u << 4)) | ((v->mod != MOD_FM) << 4));

    // squelch thresholds for this band; "busy" for the SMS/packet sender uses level 3 or higher
    LoadSquelch(&sqUser, f, gSettings.squelch);
    LoadSquelch(&sqBusy, f, gSettings.squelch > 3 ? gSettings.squelch : 3);
    sqOpen = busyOpen = false;

    if (gSettings.vox && v->mod == MOD_FM) {   // thresholds from the calibration, like the open firmware
        uint16_t on, off;
        EEPROM_ReadBuffer(0x1F50 + (gSettings.voxLevel - 1) * 2, &on, 2);
        EEPROM_ReadBuffer(0x1F68 + (gSettings.voxLevel - 1) * 2, &off, 2);
        BK4819_EnableVox(on, off);
    } else {
        BK4819_DisableVox();
    }
    // CTCSS RX: the chip reports the tone, the squelch opens only with it
    toneOk = !CTCSS_RX(v->ctcss);
    if (!toneOk)
        BK4819_SetCTCSSFrequency(CTCSS_TONE(v->ctcss));
    MODEM_SetExtraIrq((gSettings.vox && v->mod == MOD_FM ? BK4819_REG_3F_VOX_FOUND | BK4819_REG_3F_VOX_LOST : 0) |
                      (toneOk ? 0 : BK4819_REG_3F_CTCSS_FOUND | BK4819_REG_3F_CTCSS_LOST));
    MODEM_StartRx();   // turns RX on and listens for SMS packets
}

// short beep in the speaker (open firmware: AUDIO_PlayBeep); RX is set up again afterwards
void RADIO_Beep(const Vfo_t *v, uint16_t hz, uint16_t ms)
{
    BOARD_Speaker(false);
    BK4819_PlayTone(hz, true);
    SYSTEM_DelayMs(2);
    BOARD_Speaker(true);
    SYSTEM_DelayMs(20);
    BK4819_ExitTxMute();
    SYSTEM_DelayMs(ms);
    BK4819_EnterTxMute();
    SYSTEM_DelayMs(5);
    BOARD_Speaker(false);
    BK4819_TurnsOffTones_TurnsOnRX();
    BK4819_SetAF(v->mod == MOD_AM ? BK4819_AF_AM : BK4819_AF_FM);
    MODEM_StartRx();
}

// roger beep at the end of a transmission: 1 = beep, 2 = two tones
void RADIO_Roger(uint8_t type)
{
    if (type == 1) BK4819_SendRoger(1000, 0);
    if (type == 2) BK4819_SendRoger(800, 1200);
}

// same order as RADIO_SetTxParameters + FUNCTION_Transmit in the open firmware
void RADIO_StartTx(const Vfo_t *v, bool tone1750)
{
    const uint32_t f = RADIO_TxFreq(v);

    BOARD_Speaker(false);
    RADIO_GreenLed(false);
    MODEM_Stop();                              // leave FSK receive mode, or the mic is not modulated
    BK4819_WriteRegister(BK4819_REG_24, 0);   // DTMF off, it changes the TX audio
    BK4819_ToggleGpioOut(BK4819_GPIO0_PIN28_RX_ENABLE, false);
    BK4819_SetFilterBandwidth(v->bw == BW_NARROW ? BK4819_FILTER_BW_NARROW : BK4819_FILTER_BW_WIDE, false);
    BK4819_SetFrequency(f);
    BK4819_SetCompander(0);
    BK4819_PrepareTransmit();
    SYSTEM_DelayMs(10);
    BK4819_PickRXFilterPathBasedOnFrequency(f);
    BK4819_ToggleGpioOut(BK4819_GPIO1_PIN29_PA_ENABLE, true);
    SYSTEM_DelayMs(5);
    BK4819_SetupPowerAmplifier(PowerBias(f, v->power), f);
    SYSTEM_DelayMs(10);

    if (v->ctcss)
        BK4819_SetCTCSSFrequency(CTCSS_TONE(v->ctcss));
    else
        BK4819_ExitSubAu();

    BK4819_ToggleGpioOut(BK4819_GPIO5_PIN1_RED, true);

    if (tone1750) {
        BK4819_TransmitTone(true, 1750);   // true = you hear the tone in the speaker
        SYSTEM_DelayMs(2);
        BOARD_Speaker(true);
    }
}

void RADIO_StopTx(const Vfo_t *v)
{
    SYSTEM_DelayMs(5);
    RADIO_SetupRx(v);   // switches PA, tone and red LED off, then receives again
}

// ------------------------------------------------------------------ memory channels
// EEPROM layout of the open firmware:
//   0x0000 + ch * 16 : frequency, offset, codes, flags
//   0x0D60 + ch      : attributes (band in bit 0..2, 7 = empty)
//   0x0F50 + ch * 16 : name, 10 characters
bool RADIO_ChannelValid(int ch)
{
    return ch >= 0 && ch < 200 && (attributes[ch] & 7) <= 6;
}

int RADIO_NextChannel(int from, int dir)
{
    for (int i = 1; i <= 200; i++) {
        const int ch = (from + 400u + dir * i) % 200;
        if (RADIO_ChannelValid(ch))
            return ch;
    }
    return -1;
}

static const uint16_t F4HWN_STEPS[6] = { 250, 500, 625, 1000, 1250, 2500 };

typedef struct __attribute__((packed)) {
    uint32_t freq;
    uint32_t offset;
    uint8_t  rxCode, txCode, codeTypes, dirMod, flags, dtmf, step, scramble;
} Chan_t;

// same layout as the loader below reads it (F4HWN / open firmware, CHIRP)
void RADIO_SaveChannel(int ch, const Vfo_t *v)
{
    if (ch < 0 || ch >= 200)
        return;
    Chan_t c;
    memset(&c, 0xFF, sizeof(c));   // 0xFF = empty for CHIRP
    uint8_t attr = 0xFF;
    if (v) {
        memset(&c, 0, sizeof(c));
        c.freq      = v->freq;
        c.offset    = v->offset;
        c.rxCode    = c.txCode = v->ctcss ? (v->ctcss - 1u) % 50 : 0;
        c.codeTypes = (v->ctcss ? 0x10 : 0) | CTCSS_RX(v->ctcss);   // TX: CTCSS, RX: CTCSS or none
        c.dirMod    = (uint8_t)(v->dir | (v->mod == MOD_AM ? 0x10 : 0));
        c.flags     = (uint8_t)(v->reverse | v->bw << 1 |
                                (v->power == POWER_HIGH ? 7 : v->power == POWER_MID ? 6 : 5) << 2);
        c.step      = 4;
        for (int i = 0; i < 6; i++)
            if (STEPS[v->step] == F4HWN_STEPS[i]) c.step = i;

        static const uint32_t BAND_LIM[6] = { 10800000, 13700000, 17400000, 35000000, 40000000, 47000000 };
        uint8_t band = 0;
        while (band < 6 && v->freq >= BAND_LIM[band]) band++;
        attr = (RADIO_ChannelValid(ch) ? attributes[ch] & 0xF8 : 0) | band;

        uint8_t name[16];
        EEPROM_ReadBuffer(0x0F50 + ch * 16, name, 16);
        const int n = strlen(v->name);
        for (int i = 0; i < 10; i++) name[i] = i < n ? v->name[i] : 0;
        EEPROM_WriteBuffer(0x0F50 + ch * 16, name);
        EEPROM_WriteBuffer(0x0F50 + ch * 16 + 8, name + 8);
    }
    EEPROM_WriteBuffer(ch * 16, &c);
    EEPROM_WriteBuffer(ch * 16 + 8, (const uint8_t *)&c + 8);

    uint8_t a[8];
    const uint16_t base = 0x0D60 + (ch & ~7);
    EEPROM_ReadBuffer(base, a, 8);
    a[ch & 7] = attr;
    EEPROM_WriteBuffer(base, a);
    attributes[ch] = attr;
}

bool RADIO_LoadChannel(int ch, Vfo_t *v)
{
    if (!RADIO_ChannelValid(ch))
        return false;

    Chan_t c;
    EEPROM_ReadBuffer(ch * 16, &c, sizeof(c));

    if (c.freq < FREQ_MIN || c.freq > FREQ_MAX)
        return false;

    v->freq      = c.freq;
    v->offset    = c.offset < 10000000 ? c.offset : 0;
    v->dir       = (c.dirMod & 0x0F) <= OFFSET_MINUS ? (c.dirMod & 0x0F) : OFFSET_OFF;
    v->mod       = (c.dirMod >> 4) == 1 ? MOD_AM : MOD_FM;
    v->isChannel = 1;
    v->channel   = ch;

    // TX tone: only CTCSS (code type 1), DCS is not supported here
    v->ctcss = ((c.codeTypes >> 4) == 1 && c.txCode < 50) ? c.txCode + 1 + ((c.codeTypes & 15) == 1 && c.rxCode == c.txCode) * 50 : 0;

    if (c.flags == 0xFF) {
        v->reverse = 0; v->bw = BW_WIDE; v->power = POWER_LOW;
    } else {
        v->reverse = c.flags & 1;
        v->bw      = (c.flags >> 1) & 1;
        const uint8_t p = (c.flags >> 2) & 7;   // F4HWN: 1..5 = LOW1..5, 6 = MID, 7 = HIGH
        v->power   = p >= 7 ? POWER_HIGH : p == 6 ? POWER_MID : POWER_LOW;
    }

    // step: F4HWN step index -> our table
    const uint16_t stepValue = c.step < 6 ? F4HWN_STEPS[c.step] : 1250;
    v->step = 4;
    for (uint8_t i = 0; i < STEP_COUNT; i++)
        if (STEPS[i] == stepValue)
            v->step = i;

    // name: printable characters only, trailing spaces removed
    char name[10];
    EEPROM_ReadBuffer(0x0F50 + ch * 16, name, 10);
    int n = 0;
    while (n < 10 && name[n] >= 32 && name[n] < 127) {
        v->name[n] = name[n];
        n++;
    }
    while (n > 0 && v->name[n - 1] == ' ')
        n--;
    v->name[n] = 0;
    return true;
}

// ------------------------------------------------------------------ channel kinds, short visits
int RADIO_FindKind(const char *kind, int after, char *call)
{
    const int k = strlen(kind);
    for (int ch = after + 1; ch < 200; ch++) {
        uint8_t n[11];
        if (!RADIO_ChannelValid(ch))
            continue;
        EEPROM_ReadBuffer(0x0F50 + ch * 16, n, 10);
        n[10] = 0;
        int i = 0;
        while (i < k && n[i] == kind[i]) i++;
        if (i < k || (n[i] > ' ' && n[i] < 127 && n[i] != '-' && n[i] != ':'))
            continue;   // "GWX" is not "GW"
        while (n[i] == ' ' || n[i] == '-' || n[i] == ':') i++;
        int j = 0;
        while (j < 7 && n[i + j] > ' ' && n[i + j] < 127) j++;
        if (call && j) {
            memcpy(call, n + i, j);
            call[j] = 0;
        }
        return ch;
    }
    return -1;
}

static Vfo_t    visitSaved;
static int8_t   visitVfo = -1;
static uint32_t visitUntil;

bool RADIO_Visit(int ch, uint16_t hold)
{
    visitUntil = CLOCK_Ticks() + hold;
    const uint8_t t = visitVfo >= 0 ? visitVfo : gSettings.dual ? DUAL_GW() : gSettings.active;
    Vfo_t *v = SETTINGS_Vfo(t);
    if (ch < 0 || (v->isChannel && v->channel == ch))
        return false;   // already there
    if (visitVfo < 0) {
        visitSaved = *v;
        visitVfo   = t;
    }
    RADIO_LoadChannel(ch, v);
    if (t == gSettings.active)
        RADIO_SetupRx(v);
    return true;
}

void RADIO_VisitEnd(bool restore)
{
    if (visitVfo < 0)
        return;
    if (restore) {
        Vfo_t *v = SETTINGS_Vfo(visitVfo);
        *v = visitSaved;
        if (visitVfo == gSettings.active)
            RADIO_SetupRx(v);
    }
    visitVfo = -1;
}

void RADIO_VisitSwap(void)
{
    if (visitVfo >= 0) {
        Vfo_t *v = SETTINGS_Vfo(visitVfo), t = *v;
        *v = visitSaved;
        visitSaved = t;
    }
}

void RADIO_VisitTick(bool idle)
{
    if (idle && visitVfo >= 0 && (int32_t)(CLOCK_Ticks() - visitUntil) >= 0)
        RADIO_VisitEnd(true);
}

// ------------------------------------------------------------------ battery
uint16_t RADIO_BatteryVoltage(void)
{
    return (uint32_t)BOARD_BatteryRaw() * 760 / batteryCal;
}

// rough charge of the 2-cell Li-ion pack from its voltage
uint8_t RADIO_BatteryPercent(uint16_t v)
{
    static const uint16_t VOLT[] = { 680, 700, 730, 760, 790, 820, 840 };
    static const uint8_t  PCT[]  = {   0,   5,  20,  45,  70,  92, 100 };
    if (v <= VOLT[0]) return 0;
    for (int i = 1; i < 7; i++)
        if (v < VOLT[i])
            return PCT[i - 1] + (PCT[i] - PCT[i - 1]) * (unsigned)(v - VOLT[i - 1]) / (VOLT[i] - VOLT[i - 1]);
    return 100;
}
