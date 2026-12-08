#include <stddef.h>
#include <string.h>

#include "driver/eeprom.h"
#include "settings.h"

#define EEPROM_ADDR 0x1D00   // free in the open firmware (DTMF contacts end at 0x1CFF)
#define MAGIC       0x4B35   // "K5"
#define VERSION     7
#define OLD_SIZE    ((offsetof(Settings_t, gateway) + 3) & ~3u)    // version 2 ended there
#define V3_SIZE     ((offsetof(Settings_t, netParts) + 3) & ~3u)   // version 3 (0.4, 0.5) ended there
#define V4_SIZE     ((offsetof(Settings_t, rptDelay) + 3) & ~3u)   // version 4 (0.6, 0.7) ended there
#define V5_SIZE     ((offsetof(Settings_t, vox) + 3) & ~3u)        // version 5 (0.8 .. 1.0) ended there

Settings_t gSettings;

const uint8_t  BL_TIMEOUT_S[6] = { 0, 5, 10, 20, 30, 60 };
const uint16_t TX_TIMEOUT_S[5] = { 30, 60, 120, 180, 300 };
const uint16_t SMS_DELAY_MS[5] = { 100, 200, 300, 500, 800 };
const uint16_t RPT_DELAY_MS[5] = { 300, 500, 800, 1000, 1500 };
const uint8_t  KEYLOCK_S[4]    = { 0, 15, 30, 60 };

typedef union {
    struct {
        uint16_t   magic;
        uint8_t    version;
        uint8_t    sum;
        Settings_t s;
    };
    uint8_t bytes[(sizeof(Settings_t) + 4 + 7) & ~7];   // whole 8-byte blocks
} Stored_t;

_Static_assert(sizeof(Stored_t) <= 128, "settings block too big (0x1D80.. holds SMS)");

static void ExtLoad(void);
#define EXT_VER 0xA8
static void VfoLoad(void);

static uint8_t Checksum(const Settings_t *s, unsigned size)
{
    const uint8_t *p = (const uint8_t *)s;
    uint8_t sum = 0x5A;
    for (unsigned i = 0; i < size; i++)
        sum = (sum << 1 | sum >> 7) ^ p[i];
    return sum;
}

static void DefaultVfo(Vfo_t *v, uint32_t freq)
{
    memset(v, 0, sizeof(*v));
    v->freq   = freq;
    v->offset = freq >= 40000000 ? 760000 : 60000;   // 7.6 MHz on 70 cm, 600 kHz on 2 m
    v->power  = POWER_LOW;
    v->step   = 4;                                    // 12.5 kHz
}

void SETTINGS_Defaults(void)
{
    memset(&gSettings, 0, sizeof(gSettings));
    memset(&gExt, 0, sizeof(gExt));
    gExt.rptData = 0;   // mallu FSK
    gExt.dtmfSpeed = 1;
    gExt.extVer = EXT_VER;
    gExt.afskTrim = 10;
    DefaultVfo(&gSettings.vfo[0], 14550000);   // 145.500
    DefaultVfo(&gSettings.vfo[1], 43350000);   // 433.500
    DefaultVfo(&gVfoCD[0], 14480000);          // C 144.800
    DefaultVfo(&gVfoCD[1], 43998750);          // D 439.9875 (pager)
    gSettings.dualMark  = DUAL_MARK;
    gSettings.squelch   = 3;
    gSettings.volume    = 9;
    gSettings.mic       = 4;
    gSettings.backlight = 6;
    gSettings.blTimeout = 3;   // 20 s
    gSettings.txTimeout = 2;   // 120 s
    gSettings.keyBeep   = 1;
    gSettings.lightRx   = 1;
    gSettings.contrast  = 10;
    gSettings.smsAck    = 1;
    gSettings.smsRetry  = 2;
    gSettings.smsDelay  = 1;   // 200 ms
    gSettings.smsBeep   = 1;
    gSettings.bootScreen = 1;
    gSettings.netParts   = 8;
    gSettings.rptDelay   = 1;   // 500 ms
    gSettings.voxLevel   = 3;
    gSettings.fmFreq     = 1000;
}

static uint8_t Limit(uint8_t v, uint8_t lo, uint8_t hi, uint8_t def)
{
    return (v < lo || v > hi) ? def : v;
}

static void CheckCall(char *call)
{
    call[CALL_LEN] = 0;
    for (int i = 0; call[i]; i++) {
        const char c = call[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/')) {
            call[0] = 0;
            return;
        }
    }
}

void SETTINGS_Load(void)
{
    Stored_t st;
    EEPROM_ReadBuffer(EEPROM_ADDR, &st, sizeof(st));

    if (st.magic == MAGIC && st.version == VERSION && st.sum == Checksum(&st.s, sizeof(st.s))) {
        gSettings = st.s;
    } else if (st.magic == MAGIC && st.version == 6 && st.sum == Checksum(&st.s, sizeof(st.s))) {
        gSettings = st.s;                       // 1.1: same size, the new byte was padding
    } else if (st.magic == MAGIC && st.version == 5 && st.sum == Checksum(&st.s, V5_SIZE)) {
        SETTINGS_Defaults();                    // 0.8 .. 1.0: keep everything
        memcpy(&gSettings, &st.s, offsetof(Settings_t, vox));
    } else if (st.magic == MAGIC && st.version == 4 && st.sum == Checksum(&st.s, V4_SIZE)) {
        SETTINGS_Defaults();                    // 0.6 / 0.7: keep everything
        memcpy(&gSettings, &st.s, offsetof(Settings_t, rptDelay));
    } else if (st.magic == MAGIC && st.version == 3 && st.sum == Checksum(&st.s, V3_SIZE)) {
        SETTINGS_Defaults();                    // 0.4 / 0.5: keep everything
        memcpy(&gSettings, &st.s, offsetof(Settings_t, netParts));
    } else if (st.magic == MAGIC && st.version == 2 && st.sum == Checksum(&st.s, OLD_SIZE)) {
        SETTINGS_Defaults();                    // 0.3: keep everything, new fields get defaults
        memcpy(&gSettings, &st.s, OLD_SIZE);
        memset(gSettings.gateway, 0, sizeof(gSettings) - offsetof(Settings_t, gateway));
    } else {
        SETTINGS_Defaults();
    }

    ExtLoad();   // after the defaults above (they clear it too)

    Settings_t *s = &gSettings;
    VfoLoad();
    s->active    = s->active & 3;
    s->squelch   = Limit(s->squelch, 0, 9, 3);
    s->volume    = Limit(s->volume, 1, 10, 9);
    s->mic       = Limit(s->mic, 1, 5, 4);
    s->backlight = Limit(s->backlight, 1, 10, 6);
    s->blTimeout = Limit(s->blTimeout, 0, 5, 3);
    s->txTimeout = Limit(s->txTimeout, 0, 4, 2);
    s->keyBeep   = s->keyBeep & 1;
    s->lightRx   = s->lightRx & 1;
    s->contrast  = Limit(s->contrast, 1, 20, 10);
    s->invert    = s->invert & 1;
    s->batPercent = s->batPercent & 1;
    s->burst     = Limit(s->burst, 0, 3, 0);
    s->txLock    = s->txLock & 1;
    s->busyLock  = s->busyLock & 1;
    s->roger     = Limit(s->roger, 0, 2, 0);
    s->smsAck    = s->smsAck & 1;
    s->smsRetry  = Limit(s->smsRetry, 0, 3, 2);
    s->smsDelay  = Limit(s->smsDelay, 0, 4, 1);
    s->smsAll    = s->smsAll & 1;
    s->smsBeep   = s->smsBeep & 1;
    s->keyLock   = Limit(s->keyLock, 0, 3, 0);
    s->bootScreen = s->bootScreen & 1;

    // callsigns: A-Z, 0-9 and / only
    CheckCall(s->call);
    CheckCall(s->gateway);
    s->pcLink = s->pcLink & 1;
    s->netParts = Limit(s->netParts, 1, 20, 8);
    s->rptDelay = Limit(s->rptDelay, 0, 4, 1);
    s->vox      = s->vox & 1;
    s->voxLevel = Limit(s->voxLevel, 1, 10, 3);
    if (s->fmFreq < 875 || s->fmFreq > 1080) s->fmFreq = 1000;
    s->wxPlace[sizeof(s->wxPlace) - 1] = 0;
    for (int i = 0; s->wxPlace[i]; i++)
        if (s->wxPlace[i] < 32 || s->wxPlace[i] > 126) { s->wxPlace[0] = 0; break; }

    static const uint32_t DEF[4] = { 14550000, 43350000, 14480000, 43998750 };
    for (int i = 0; i < 4; i++) {
        Vfo_t *v = SETTINGS_Vfo(i);
        if (v->freq < FREQ_MIN || v->freq > FREQ_MAX)
            DefaultVfo(v, DEF[i]);
        v->dir   = Limit(v->dir, 0, 2, 0);
        v->power = Limit(v->power, 0, 2, 0);
        v->bw    = v->bw & 1;
        v->step  = Limit(v->step, 0, STEP_COUNT - 1, 4);
        v->ctcss = Limit(v->ctcss, 0, 100, 0);
        v->mod   = v->mod & 1;
        v->name[sizeof(v->name) - 1] = 0;

        // channel mode: fetch the channel again, it may have been reprogrammed
        if (v->isChannel && !RADIO_LoadChannel(v->channel, v)) {
            v->isChannel = 0;
            v->name[0] = 0;
        }
    }
}

// ---- second block
#define EXT_ADDR  0x0E40
#define EXT_MAGIC 0x5835
typedef union {
    struct { uint16_t magic; uint8_t sum, pad; Ext_t e; };
    uint8_t bytes[32];
} ExtStored_t;
_Static_assert(sizeof(ExtStored_t) == 32, "second block must be 32 bytes");

Ext_t gExt;

static uint8_t BlockSum(const void *data, unsigned n)
{
    const uint8_t *p = data;
    uint8_t s = 0x5A;
    for (unsigned i = 0; i < n; i++) s = (uint8_t)(s * 31 + p[i]);
    return s;
}
#define ExtSum(e) BlockSum(e, offsetof(Ext_t, afskTrim))   // 1.7 byte added behind the old block

// ---- VFO C and D
#define VFO_ADDR  0x0EB0
#define VFO_MAGIC 0x5643
typedef union {
    struct { uint16_t magic; uint8_t sum, pad; Vfo_t v[2]; };
    uint8_t bytes[64];
} VfoStored_t;
_Static_assert(sizeof(VfoStored_t) == 64, "VFO block must be 64 bytes");

Vfo_t gVfoCD[2];

Vfo_t *SETTINGS_Vfo(int i)
{
    return i < 2 ? &gSettings.vfo[i & 1] : &gVfoCD[i & 1];
}

static void VfoLoad(void)
{
    VfoStored_t st;
    EEPROM_ReadBuffer(VFO_ADDR, &st, sizeof(st));
    if (st.magic == VFO_MAGIC && st.sum == BlockSum(st.v, sizeof(st.v)))
        memcpy(gVfoCD, st.v, sizeof(gVfoCD));
}

static void VfoSave(void)
{
    VfoStored_t st;
    memset(&st, 0xFF, sizeof(st));
    st.magic = VFO_MAGIC;
    memcpy(st.v, gVfoCD, sizeof(gVfoCD));
    st.sum = BlockSum(st.v, sizeof(st.v));
    for (unsigned i = 0; i < sizeof(st); i += 8)
        EEPROM_WriteBuffer(VFO_ADDR + i, &st.bytes[i]);   // skips unchanged blocks
}

static void ExtLoad(void)
{
    ExtStored_t st;
    EEPROM_ReadBuffer(EXT_ADDR, &st, sizeof(st));
    if (st.magic == EXT_MAGIC && st.sum == ExtSum(&st.e)) gExt = st.e;
    else memset(&gExt, 0, sizeof(gExt));
    for (int i = 0; i < 2; i++) {
        gExt.ric[i][7] = 0;
        for (int k = 0; gExt.ric[i][k]; k++)
            if (gExt.ric[i][k] < '0' || gExt.ric[i][k] > '9') { gExt.ric[i][0] = 0; break; }
    }
    gExt.pager &= 1;
    gExt.pagerVar &= 3;
    gExt.digi &= 1;
    if (gExt.extVer != EXT_VER) {   // first start with a new version
        if (gExt.extVer < 0xA5 || gExt.extVer > 0xA7)   // 1.4.1 / 1.5: old AFSK values in these bytes
            gExt.dtmfSpeed = 1;
        if (gExt.extVer != 0xA7)
            gExt.afskTrim = 10;
        gExt.rptData = 0;   // 1.8: the old FSK and FSK2 are gone, every radio sends mallu FSK
        gExt.extVer  = EXT_VER;
    }
    if (gExt.rptData > 2) gExt.rptData = 0;
    if (gExt.afskTrim > 20) gExt.afskTrim = 10;
    if (gExt.dtmfSpeed > 2) gExt.dtmfSpeed = 1;
    if (gExt.tncMode > 2) gExt.tncMode = 0;
    if (gSettings.dualMark != DUAL_MARK) {   // first start with dual watch: Snake values in these bytes
        if (gSettings.dualMark != 0xD7) gSettings.dual = 0;
        gSettings.dualVoice = 0;
        gSettings.dualMark  = DUAL_MARK;
    }
    if (gSettings.dual > 4)      gSettings.dual = 0;
    if (gSettings.dualVoice > 2) gSettings.dualVoice = 0;
}

uint32_t SETTINGS_Ric(int i)
{
    uint32_t n = 0;
    for (const char *p = gExt.ric[i]; *p; p++)
        if (*p >= '0' && *p <= '9') n = n * 10 + (*p - '0');
    return n;
}

void SETTINGS_Save(void)
{
    RADIO_VisitSwap();   // on a GW/PKT channel for a while: store the user's own frequency
    VfoSave();
    ExtStored_t es;
    memset(&es, 0xFF, sizeof(es));
    es.magic = EXT_MAGIC;
    es.e     = gExt;
    es.sum   = ExtSum(&es.e);
    for (unsigned i = 0; i < sizeof(es); i += 8)
        EEPROM_WriteBuffer(EXT_ADDR + i, &es.bytes[i]);

    Stored_t st;
    memset(&st, 0xFF, sizeof(st));
    st.magic   = MAGIC;
    st.version = VERSION;
    st.s       = gSettings;
    st.sum     = Checksum(&st.s, sizeof(st.s));

    for (unsigned i = 0; i < sizeof(st); i += 8)
        EEPROM_WriteBuffer(EEPROM_ADDR + i, &st.bytes[i]);   // skips unchanged blocks
    RADIO_VisitSwap();
}
