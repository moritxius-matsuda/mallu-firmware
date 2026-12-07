/* AX.25 HDLC with Bell 202 AFSK.
 * Bits: LSB first, bit stuffing after five 1s, NRZI (0 = tone changes, 1 = tone stays).
 * FCS: CRC-16/X.25, low byte first.
 *
 * Send: the MCU switches the BK4819 tone generator every bit (timing from the SysTick counter).
 *
 * Receive (experimental): the chip's AFSK receiver for 1200/2400 Hz takes 2200 Hz as its high
 * tone. Its sync word is the tone pattern of HDLC flags (TX delay of every packet station), after
 * that the raw bits come out of the FIFO and are decoded here. NRZI does not care about the
 * polarity of the tones, but the sync word does: TNC Mode V1 / V2. How the chip puts the bits into
 * its FIFO words is not documented, so four decoders try the four possible orders; the first one
 * with a good FCS is used from then on.
 */
#include <string.h>

#include "ARMCM0.h"
#include "ax25.h"
#include "driver/bk4819.h"
#include "driver/system.h"
#include "pclink.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"

// ---------------------------------------------------------------- receive
#define AX_MAX     300   // longest frame with FCS: PacLen up to about 220
#define NOISE_MAX  400   // bytes without any flag: the chip lost the signal

typedef struct {
    uint8_t  buf[AX_MAX];
    uint16_t len;
    uint8_t  cur, nbits, ones, prev;
    bool     inFrame;
} Dec_t;

static Dec_t       dec[4];
static Ax25Stats_t st = { .variant = -1 };
static uint16_t    sinceFlag;

const Ax25Stats_t *AX25_Stats(void) { return &st; }

void AX25_ResetStats(void)
{
    st.ok = st.bad = 0;
    st.call[0] = 0;
}

static uint16_t Fcs(const uint8_t *p, int n, uint16_t fcs)
{
    while (n--) {
        fcs ^= *p++;
        for (int k = 0; k < 8; k++) fcs = fcs & 1 ? (fcs >> 1) ^ 0x8408 : fcs >> 1;
    }
    return fcs;
}

static void Heard(const uint8_t *f)   // source address -> "DB0ABC-1"
{
    char *c = st.call;
    for (int i = 7; i < 13 && f[i] != (' ' << 1); i++) *c++ = (char)(f[i] >> 1);
    const uint8_t ssid = (f[13] >> 1) & 0x0F;
    if (ssid) {
        *c++ = '-';
        if (ssid > 9) *c++ = '1';
        *c++ = (char)('0' + ssid % 10);
    }
    *c = 0;
}

static void FrameEnd(Dec_t *d, int k)
{
    if (d->len < 17 || d->nbits != 7)   // 7 bits of the flag are in already: byte aligned frame
        return;
    if (Fcs(d->buf, d->len, 0xFFFF) == 0xF0B8) {   // residue over data + FCS
        st.variant = (int8_t)k;
        if (st.ok < 9999) st.ok++;
        Heard(d->buf);
        PCLINK_OnAx25(d->buf, d->len - 2);
    } else if (k == (st.variant < 0 ? 0 : st.variant) && st.bad < 9999) {
        st.bad++;
    }
}

static void Bit(Dec_t *d, int k, uint8_t tone)
{
    const uint8_t b = tone == d->prev;   // NRZI
    d->prev = tone;
    if (b) {
        if (++d->ones > 6) {             // abort / idle line
            d->inFrame = false;
            return;
        }
    } else {
        if (d->ones == 6) {              // flag 0x7E
            if (d->inFrame) FrameEnd(d, k);
            d->inFrame = true;
            d->len = d->nbits = d->ones = 0;
            sinceFlag = 0;
            return;
        }
        const bool stuffed = d->ones == 5;
        d->ones = 0;
        if (stuffed) return;
    }
    if (!d->inFrame) return;
    d->cur = (uint8_t)(d->cur >> 1 | b << 7);
    if (++d->nbits == 8) {
        d->nbits = 0;
        if (d->len < AX_MAX) d->buf[d->len++] = d->cur;
        else                 d->inFrame = false;   // too long
    }
}

void AX25_RxReset(void)
{
    for (int k = 0; k < 4; k++) {
        dec[k].inFrame = false;
        dec[k].ones    = 0;
        dec[k].prev    = gExt.tncMode == 2;   // last tone of the sync word
    }
    sinceFlag = 0;
}

// k: bit 0 = LSB of a byte first, bit 1 = low byte of the word first
bool AX25_RxWord(uint16_t w)
{
    for (int k = 0; k < 4; k++) {
        if (st.variant >= 0 && k != st.variant) continue;
        Dec_t *d = &dec[k];
        for (int j = 0; j < 2; j++) {
            const uint8_t byte = (uint8_t)(((k & 2) ? j : 1 - j) ? w >> 8 : w);
            for (int i = 0; i < 8; i++)
                Bit(d, k, (k & 1) ? (byte >> i) & 1 : (byte >> (7 - i)) & 1);
        }
    }
    sinceFlag += 2;
    return sinceFlag < NOISE_MAX;
}

// ---------------------------------------------------------------- send
#define CPU_HZ         48000000u
#define TONE_MARK      12389u   // REG_71 for 1200 Hz (Hz * 10.3244)
#define TONE_SPACE     22714u   // 2200 Hz

static uint32_t prevVal, acc;
static bool     mark;
static uint8_t  ones, bits;
static uint32_t cyclesPerBit;   // CPU_HZ / baud (Settings > Internet > AFSK Baud)

static void WaitBit(void)   // until one bit time has passed since the last one
{
    const uint32_t load = SysTick->LOAD + 1;
    for (;;) {
        const uint32_t v = SysTick->VAL;
        acc += prevVal >= v ? prevVal - v : prevVal + load - v;   // counts down
        prevVal = v;
        if (acc >= cyclesPerBit) {
            acc -= cyclesPerBit;
            if (acc >= cyclesPerBit) acc = 0;   // held up for more than a bit: never catch up with short bits
            return;
        }
    }
}

static void SendBit(int bit)
{
    if (!bit) mark = !mark;   // NRZI
    BK4819_WriteRegister(BK4819_REG_71, mark ? TONE_MARK : TONE_SPACE);
    if (!(++bits & 7)) PCLINK_Poll();   // keep the UART going (well inside one bit time)
    WaitBit();
}

static void SendByte(uint8_t b, bool stuff)
{
    for (int i = 0; i < 8; i++, b >>= 1) {
        const int bit = b & 1;
        SendBit(bit);
        if (!stuff) continue;
        if (bit && ++ones == 5) { SendBit(0); ones = 0; }
        if (!bit) ones = 0;
    }
}

bool AX25_Send(const uint8_t *frame, int len, uint16_t txDelayMs, uint16_t (*more)(void))
{
    Vfo_t *v = ACTIVE_VFO();
    if (gSettings.txLock || !RADIO_TxAllowed(v) || len < 15)
        return false;

    RADIO_StartTx(v, false);
    BK4819_TransmitTone(false, 1200);   // tone generator on, local speaker off
    BK4819_WriteRegister(BK4819_REG_30, 0xC1FE & ~BK4819_REG_30_ENABLE_MIC_ADC);   // no microphone

    // TX delay as flags (KISS TXDELAY from the PC, else TX Delay / Rptr Delay), at least 200 ms
    uint16_t ms = txDelayMs ? txDelayMs : SMS_TxDelayMs();
    if (ms < 200) ms = 200;
    const int flags = ms * 150u / 1000;   // 150 flags per second

    cyclesPerBit = CPU_HZ / (1080u + 12u * gExt.afskTrim);
    mark = true;
    ones = bits = 0;
    acc = 0;
    prevVal = SysTick->VAL;
    for (int i = 0; i < flags; i++) SendByte(0x7E, false);
    for (int k = 0; k < 7; k++) {   // up to 7 frames per transmission (AX.25 window)
        const uint16_t fcs = Fcs(frame, len, 0xFFFF) ^ 0xFFFF;
        for (int i = 0; i < len; i++) SendByte(frame[i], true);
        SendByte(fcs & 0xFF, true);
        SendByte(fcs >> 8, true);
        if (k == 6 || !more) break;   // the rest goes in the next transmission
        do len = more(); while (len && len < 15);
        if (!len) break;
        SendByte(0x7E, false);
        SendByte(0x7E, false);
    }
    for (int i = 0; i < 3; i++)     SendByte(0x7E, false);

    BK4819_WriteRegister(BK4819_REG_70, 0);   // tone off
    RADIO_StopTx(v);
    SMS_Aired();
    return true;
}

static void Addr(uint8_t *p, const char *call, uint8_t last)   // AX.25 address field, SSID 0
{
    for (int i = 0; i < 6; i++) p[i] = (uint8_t)((*call ? *call++ : ' ') << 1);
    p[6] = 0x60 | last;
}

bool AX25_SendTest(void)   // UI frame "TEST" <- My Call, for checking the AFSK with a PC decoder or node
{
    static const char text[] = "mallu";
    uint8_t f[16 + sizeof(text)];
    Addr(f, "TEST", 0);
    Addr(f + 7, gSettings.call, 1);
    f[14] = 0x03;   // UI
    f[15] = 0xF0;   // no layer 3
    memcpy(f + 16, text, sizeof(text) - 1);
    return AX25_Send(f, sizeof(f) - 1, 0, NULL);
}
