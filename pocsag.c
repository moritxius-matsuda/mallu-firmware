#include <string.h>

#include "driver/system.h"
#include "modem.h"
#include "pocsag.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"

#define SYNC 0x7CD215D8u
#define IDLE 0x7A89C197u

static uint8_t  bytes[72 + 3 * 68];   // receive: 200 bytes; send: preamble + 3 batches
static char     msg[SMS_TEXT_LEN + 1];
static int      len;
static uint32_t ric;
static uint8_t  func;
static bool     active;          // collecting a message for one of my RICs
static uint8_t  acc, nbits;
static uint32_t lastRic;
static char     last[SMS_TEXT_LEN + 1];

static uint32_t Codeword(int b)
{
    uint32_t cw = (uint32_t)bytes[b] << 24 | (uint32_t)bytes[b + 1] << 16 | (uint32_t)bytes[b + 2] << 8 | bytes[b + 3];
    return gExt.pagerVar & 2 ? ~cw : cw;
}

static bool Parity(uint32_t cw)   // even parity over all 32 bits
{
    cw ^= cw >> 16; cw ^= cw >> 8; cw ^= cw >> 4; cw ^= cw >> 2; cw ^= cw >> 1;
    return !(cw & 1);
}

static void End(void)
{
    if (!active)
        return;
    active = false;
    while (len && msg[len - 1] == ' ') len--;
    msg[len] = 0;
    if (ric == lastRic && strcmp(msg, last) == 0)
        return;   // the same page again (from another transmitter)
    lastRic = ric;
    strcpy(last, msg);
    SMS_AddPager(ric, msg);
}

static void Put(char c)
{
    if (len < SMS_TEXT_LEN) msg[len++] = c;
}

static void Data(uint32_t cw)   // 20 data bits, MSB first; characters LSB first
{
    static const char NUM[] = "0123456789*U -)(";
    const int size = func == 0 ? 4 : 7;
    for (int i = 30; i >= 11; i--) {
        acc |= ((cw >> i) & 1) << nbits;
        if (++nbits < size)
            continue;
        if (size == 4)          Put(NUM[acc & 15]);
        else if (acc >= 32 && acc < 127) Put(acc);
        else if (acc == 10 || acc == 13) Put(' ');
        acc = nbits = 0;
    }
}

static void Word(uint32_t cw, int frame)
{
    if (cw == IDLE) { End(); return; }
    if (!Parity(cw)) {   // broken: keep the position in the text
        if (active) Put('?');
        return;
    }
    if (cw & 0x80000000u) {   // message codeword
        if (active) Data(cw);
        return;
    }
    End();   // address codeword: a new page starts
    const uint32_t r = ((cw >> 13) & 0x3FFFFu) << 3 | (uint32_t)frame;
    for (int i = 0; i < 2; i++) {
        const uint32_t mine = SETTINGS_Ric(i);
        if (mine && mine == r) {
            active = true;
            ric    = r;
            func   = (cw >> 11) & 3;
            len    = 0;
            acc = nbits = 0;
            return;
        }
    }
}

void POCSAG_Batch(const uint16_t *w, int n)
{
    if (!gExt.ric[0][0] && !gExt.ric[1][0])
        return;
    if (n > 100) n = 100;
    for (int i = 0; i < n; i++) {   // FIFO words to bytes in air order
        const uint16_t v = w[i];
        const bool swap = gExt.pagerVar & 1;
        bytes[2 * i]     = swap ? v >> 8 : v & 0xFF;
        bytes[2 * i + 1] = swap ? v & 0xFF : v >> 8;
    }
    const int nb = n * 2;
    for (int b = 0; b + 64 <= nb; b += 68) {   // batch, then the next sync word
        if (b && Codeword(b - 4) != SYNC)
            break;
        for (int k = 0; k < 16; k++)
            Word(Codeword(b + k * 4), k >> 1);
    }
    End();   // what came is all we get
}

// ------------------------------------------------------------------ send
static uint32_t Bch(uint32_t data21)   // 21 bits -> 31-bit BCH(31,21) codeword + even parity
{
    uint32_t cw = data21 << 10;
    for (int i = 30; i >= 10; i--)
        if (cw & (1u << i)) cw ^= 0x769u << (i - 10);
    cw = (data21 << 10 | (cw & 0x3FF)) << 1;
    return Parity(cw) ? cw : cw | 1;   // Parity() is true when the count of ones is even
}

static int nb;   // bytes written
static void PutWord(uint32_t cw)
{
    if (gExt.pagerVar & 2) cw = ~cw;
    for (int i = 24; i >= 0; i -= 8) bytes[nb++] = cw >> i;
}

bool POCSAG_Send(uint32_t ric, const char *text)
{
    Vfo_t *v = ACTIVE_VFO();
    if (gSettings.txLock || !RADIO_TxAllowed(v) || !ric || ric > 0x1FFFFF)
        return false;

    // message codewords: 7-bit characters, LSB first, 20 bits per codeword
    uint32_t msg[16];
    int nm = 0, bits = 0;
    uint32_t cur = 0;
    for (const char *p = text; *p && nm < 15; p++)
        for (int b = 0; b < 7; b++) {
            cur = cur << 1 | ((*p >> b) & 1);
            if (++bits == 20) { msg[nm++] = cur; cur = 0; bits = 0; }
        }
    if (bits) msg[nm++] = cur << (20 - bits);

    nb = 0;
    for (int i = 0; i < 72; i++) bytes[nb++] = 0xAA;   // preamble, 576 bits
    const int frame = ric & 7;
    int  k = -1;          // message codeword to send next, -1 = address not yet
    bool ended = false;   // an idle codeword came after the message
    for (int batch = 0; batch < 3 && !ended; batch++) {
        PutWord(0x7CD215D8u);   // sync
        for (int c = 0; c < 16; c++) {
            if (k < 0 && c >> 1 == frame) {
                PutWord(Bch((ric >> 3) << 2 | 3u));   // address in its frame, function 3 = alphanumeric
                k = 0;
            } else if (k >= 0 && k < nm) {
                PutWord(Bch(1u << 20 | msg[k++]));
            } else {
                PutWord(0x7A89C197u);   // idle
                if (k >= 0) ended = true;
            }
        }
    }

    RADIO_StartTx(v, false);
    SYSTEM_DelayMs(100);
    MODEM_SendRaw(bytes, nb, gExt.pagerVar & 1);
    RADIO_StopTx(v);
    return true;
}
