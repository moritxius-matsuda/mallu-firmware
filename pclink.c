#include <string.h>

#include "bsp/dp32g030/dma.h"
#include "bsp/dp32g030/uart.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "driver/system.h"
#include "driver/uart.h"
#include "ax25.h"
#include "clock.h"
#include "netui.h"
#include "modem.h"
#include "pclink.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"

#define MAX_FRAME  512
#define FRAG_DATA  64
#define TXQ_SIZE   1536
#define UTX_SIZE   768
#define CMD_MAX    400   // 'W' burst: up to 6 parts

#define FEND  0xC0
#define FESC  0xDB
#define TFEND 0xDC
#define TFESC 0xDD

#define VERSION_TEXT "1.8"

static uint32_t rebootAt;   // 1.8: restart after settings came over the cable

// same layout as the data link firmware
typedef union {
    uint16_t w[MODEM_PACKET_WORDS];
    struct __attribute__((packed)) {
        uint16_t magic;
        uint8_t  station;
        uint8_t  seq;
        uint8_t  frag;        // index << 4 | (count - 1)
        uint8_t  len;
        uint8_t  data[FRAG_DATA];
        uint16_t crc;         // over the 70 bytes before, CRC start value 0
    };
} Packet_t;

_Static_assert(sizeof(Packet_t) == 72, "packet must be 72 bytes");

// ------------------------------------------------------------------ state
static uint16_t dmaRead;

static uint8_t  utx[UTX_SIZE];            // bytes waiting for the UART
static uint16_t utxHead, utxTail, utxUsed;

static uint8_t  kissIn[MAX_FRAME + 1];    // frame coming from the PC (command byte first)
static uint16_t kissLen;
static bool     kissEsc, kissOverflow;

static uint8_t  cmd[CMD_MAX];             // gateway command waiting for the main loop
static uint16_t cmdLen;
static bool     pcBurst;                  // the PC waits for a burst result (with part mask)
static bool     pcWaiting;                // PC waits for the result of an SMS

static uint8_t  txq[TXQ_SIZE];            // data frames to send: 2 byte length + data
static uint16_t txqHead, txqTail, txqUsed;
static uint32_t waitSince;
static bool     waiting;

static uint8_t  frame[MAX_FRAME];         // frame being sent / put together
static uint16_t rxLen;
static uint8_t  rxStation, rxSeq, rxNext;
static bool     rxActive;
static uint8_t  station, txSeq;
static uint32_t pcOnlyUntil;              // k5gate.py says "I am here" every 5 s
static bool     smack;                    // the PC talks SMACK (KISS with CRC, FlexNet): answer the same way
static uint16_t kissTxDelay;              // KISS command 1 (TXDELAY), ms; 0 = TX Delay of the settings
static bool     pcOnly;

// ------------------------------------------------------------------ UART out
static void Pump(void)
{
    while (utxUsed && (UART1->IF & UART_IF_TXFIFO_FULL_MASK) == UART_IF_TXFIFO_FULL_BITS_NOT_SET) {
        UART1->TDR = utx[utxTail];
        utxTail = (utxTail + 1u) % UTX_SIZE;
        utxUsed--;
    }
}

static void Put(uint8_t b)
{
    while (utxUsed >= UTX_SIZE)
        Pump();
    utx[utxHead] = b;
    utxHead = (utxHead + 1u) % UTX_SIZE;
    utxUsed++;
}

static void PutEsc(uint8_t b)
{
    if (b == FEND)      { Put(FESC); Put(TFEND); }
    else if (b == FESC) { Put(FESC); Put(TFESC); }
    else                  Put(b);
}

// SMACK CRC: CRC-16, polynomial 0x8005 reflected (0xA001), start 0, low byte first
static uint16_t Smack(uint16_t crc, uint8_t b)
{
    crc ^= b;
    for (int i = 0; i < 8; i++) crc = crc & 1 ? (crc >> 1) ^ 0xA001 : crc >> 1;
    return crc;
}

static void SendKiss(uint8_t command, const uint8_t *a, int na, const uint8_t *b, int nb)
{
    const bool crc = smack && command == 0;   // data frames in SMACK get a CRC
    if (crc) command = 0x80;
    uint16_t c = Smack(0, command);
    Put(FEND);
    Put(command);
    for (int i = 0; i < na; i++) { PutEsc(a[i]); c = Smack(c, a[i]); }
    for (int i = 0; i < nb; i++) { PutEsc(b[i]); c = Smack(c, b[i]); }
    if (crc) { PutEsc(c & 0xFF); PutEsc(c >> 8); }
    Put(FEND);
}

static void Pad(uint8_t *out7, const char *call)
{
    for (int i = 0; i < 7; i++)
        out7[i] = *call ? (uint8_t)*call++ : ' ';
}

static void Unpad(char *out, const uint8_t *in7)
{
    int n = 7;
    while (n > 0 && in7[n - 1] == ' ')
        n--;
    memcpy(out, in7, n);
    out[n] = 0;
}

// ------------------------------------------------------------------ data frame queue
static void Queue(const uint8_t *p, uint16_t len)
{
    if (len == 0 || len > MAX_FRAME || txqUsed + len + 2 > TXQ_SIZE)
        return;   // too big or no room: dropped, the layer above repeats
    const uint8_t hdr[2] = { len & 0xFF, len >> 8 };
    for (uint16_t i = 0; i < len + 2; i++) {
        txq[txqHead] = i < 2 ? hdr[i] : p[i - 2];
        txqHead = (txqHead + 1u) % TXQ_SIZE;
    }
    txqUsed += len + 2;
}

static uint16_t Dequeue(uint8_t *p)
{
    uint16_t len = txq[txqTail] | (txq[(txqTail + 1u) % TXQ_SIZE] << 8);
    txqTail = (txqTail + 2u) % TXQ_SIZE;
    for (uint16_t i = 0; i < len; i++) {
        p[i] = txq[txqTail];
        txqTail = (txqTail + 1u) % TXQ_SIZE;
    }
    txqUsed -= len + 2;
    return len;
}

// ------------------------------------------------------------------ CHIRP
// 1.8: the Quansheng programming protocol, so CHIRP reads and writes the channels (with or without PC link).
// Packet: AB CD len 00, payload + CRC-16/XMODEM (low byte first) XORed with the key, DC BA.
#define CHIRP_VERSION "1o11 mallu " VERSION_TEXT   // "1o11": CHIRP takes its normal UV-K5 driver
static const uint16_t CHIRP_KEY[8] = { 0x6C16, 0xE614, 0x912E, 0x400D, 0x3521, 0x40D5, 0x0313, 0x80E9 };
#define CHIRP_XOR ((const uint8_t *)CHIRP_KEY)   // the Quansheng key
static void KissByte(uint8_t b);
#define chirp kissIn   // CHIRP comes only between KISS frames: same buffer (4 + 140 + 4 bytes, answer from 160)
static uint8_t chirpLen;

static void ChirpXor(uint8_t *p, int n)
{
    for (int i = 0; i < n; i++) p[i] ^= CHIRP_XOR[i & 15];
}

static void ChirpReply(uint8_t *p, uint8_t n)   // p has room for the CRC
{
    const uint16_t c = MODEM_Crc(p, n, 0);
    p[n] = c;
    p[n + 1] = c >> 8;
    ChirpXor(p, n + 2);
    Put(0xAB); Put(0xCD); Put(n); Put(0);
    for (int i = 0; i < n + 2; i++) Put(p[i]);
    Put(0xDC); Put(0xBA);
    while (utxUsed) Pump();   // also without PC link
}

static void ChirpPacket(void)
{
    uint8_t *p = chirp + 4;
    const uint8_t n = chirp[2];
    ChirpXor(p, n + 2);
    if (n < 4 || p[1] != 0x05 || MODEM_Crc(p, n, 0) != (p[n] | p[n + 1] << 8))
        return;
    uint8_t *r = kissIn + 160;   // 8 + 128 + 2
    const uint16_t addr = p[4] | p[5] << 8;
    const uint8_t  len  = p[6];
    memset(r, 0, 24);
    r[0] = p[0] + 1;   // the answer: command + 1
    r[1] = 0x05;
    r[4] = p[4];
    r[5] = p[5];
    if (p[0] == 0x14) {          // hello: the version from byte 4
        strcpy((char *)r + 4, CHIRP_VERSION);
        ChirpReply(r, 20);
    } else if (p[0] == 0x1B && n >= 8 && len <= 128) {   // read: data from byte 8
        r[6] = len;
        EEPROM_ReadBuffer(addr, r + 8, len);
        ChirpReply(r, 8 + len);
    } else if (p[0] == 0x1D && n == 12 + len) {          // write: channels and settings below 0x1D00 only
        if (!((addr | len) & 7) && addr + len <= 0x1D00)
            for (uint8_t i = 0; i < len; i += 8)
                EEPROM_WriteBuffer(addr + i, p + 12 + i);
        ChirpReply(r, 6);        // calibration: "ok" but not written
    } else if (p[0] == 0xDD) {   // reset after the upload: load the new channels
        rebootAt = CLOCK_Ticks() + 30;
    }
}

static bool ChirpByte(uint8_t b)   // true = the byte belongs to a CHIRP packet
{
    if (chirpLen == 0 && (b != 0xAB || kissLen))   // only between KISS frames
        return false;
    if (chirpLen == 1 && b != 0xCD) {
        chirpLen = 0;
        if (gSettings.pcLink) KissByte(0xAB);
        return false;
    }
    if (chirpLen == 3 && (b || chirp[2] > 140))
        return (chirpLen = 0);
    chirp[chirpLen++] = b;
    if (chirpLen >= 8 && chirpLen == chirp[2] + 8) {
        chirpLen = 0;
        if (b == 0xBA && chirp[chirp[2] + 6] == 0xDC)
            ChirpPacket();
    }
    return true;
}

// ------------------------------------------------------------------ UART in
static void KissByte(uint8_t b)
{
    if (b == FEND) {
        if (kissLen > 1 && !kissOverflow) {
            uint8_t c = kissIn[0];
            if (c & 0x80) {   // SMACK (FlexNet): CRC over everything must come out 0
                uint16_t crc = 0;
                for (uint16_t i = 0; i < kissLen; i++) crc = Smack(crc, kissIn[i]);
                if (crc || kissLen < 4) { kissLen = 0; kissEsc = kissOverflow = false; return; }
                kissLen -= 2;
                smack = true;
                c = 0;
            }
            c &= 0x0F;   // the port (high nibble) is ignored
            if (c == 0)
                Queue(kissIn + 1, kissLen - 1);
            else if (c == 1)   // TXDELAY in 10 ms
                kissTxDelay = kissIn[1] * 10u;
            else if (c == 6 && kissLen - 1 <= CMD_MAX && !cmdLen) {
                memcpy(cmd, kissIn + 1, kissLen - 1);
                cmdLen = kissLen - 1;
            }
        }
        kissLen = 0;
        kissEsc = kissOverflow = false;
        return;
    }
    if (kissEsc) {
        kissEsc = false;
        if (b == TFEND)      b = FEND;
        else if (b == TFESC) b = FESC;
    } else if (b == FESC) {
        kissEsc = true;
        return;
    }
    if (kissLen < sizeof(kissIn)) kissIn[kissLen++] = b;
    else                          kissOverflow = true;
}

void PCLINK_Poll(void)
{
    const uint16_t dmaWrite = DMA_CH0->ST & 0xFFFU;
    while (dmaRead != dmaWrite) {
        const uint8_t b = UART_DMA_Buffer[dmaRead];
        dmaRead = (dmaRead + 1) % sizeof(UART_DMA_Buffer);
        if (!ChirpByte(b) && gSettings.pcLink)
            KissByte(b);   // PC link off: bytes are thrown away (headset noise ...)
    }
    if (gSettings.pcLink) Pump();
    else                  utxUsed = utxHead = utxTail = 0;
}

void PCLINK_Init(void)
{
    dmaRead = DMA_CH0->ST & 0xFFFU;
    station = BK4819_ReadRegister(BK4819_REG_67) ^ (BK4819_ReadRegister(BK4819_REG_67) >> 7);
    MODEM_SetIdle(PCLINK_Poll);   // keep the UART going while packets go out
}

// ------------------------------------------------------------------ gateway commands
static void Result(char r)
{
    const uint8_t p[2] = { 'D', (uint8_t)r };
    SendKiss(6, p, 2, NULL, 0);
}

static void Command(uint32_t now)
{
    char to[8], text[52];
    const uint16_t n = cmdLen;
    cmdLen = 0;

    if (cmd[0] == 'W' && n >= 11) {   // burst: 'W' to7, then per part: length, idx, count, text
        static char    data[6][51];
        static uint8_t lens[6];
        int parts = 0;
        uint16_t at = 8;
        while (at < n && parts < 6) {
            const uint8_t l = cmd[at++];
            if (l < 2 || l > 51 || at + l > n) break;
            memcpy(data[parts], cmd + at, l);
            lens[parts++] = l;
            at += l;
        }
        Unpad(to, cmd + 1);
        pcBurst   = parts && SMS_SendBurst(to, parts, data, lens, now, SMS_TAG_PC);
        pcWaiting = pcBurst;
        if (!pcBurst)
            Result('B');
        return;
    }

    if (cmd[0] == 'P') {   // PC link only mode: 'P' 1 = on (repeat every 5 s), 'P' 0 = off
        pcOnly      = n >= 2 && cmd[1];
        pcOnlyUntil = now + 1500;   // no sign of the PC for 15 s: back to normal
        return;
    }
    if (cmd[0] == 'I') {
        uint8_t p[8] = { 'I' };
        Pad(p + 1, gSettings.call);
        SendKiss(6, p, 8, (const uint8_t *)VERSION_TEXT, sizeof(VERSION_TEXT) - 1);
        return;
    }
    // 1.8: settings and memory over the cable (k5web.py)
    static const uint8_t SIZES[3] = { sizeof(gSettings), sizeof(gExt), sizeof(gVfoCD) };
    if (cmd[0] == 'G') {   // 'G' sizes, settings, more settings, VFO C/D
        uint8_t p[4] = { 'G', SIZES[0], SIZES[1], SIZES[2] };
        SendKiss(6, p, 4, (const uint8_t *)&gSettings, sizeof(gSettings));
        SendKiss(6, (const uint8_t *)"g", 1, (const uint8_t *)&gExt, sizeof(gExt));
        SendKiss(6, (const uint8_t *)"v", 1, (const uint8_t *)gVfoCD, sizeof(gVfoCD));
        return;
    }
    if (cmd[0] == 'E') {   // 'E' + the same three blocks: save, then restart (checks every value)
        if (n != 1u + SIZES[0] + SIZES[1] + SIZES[2]) { Result('L'); return; }
        memcpy(&gSettings, cmd + 1, SIZES[0]);
        memcpy(&gExt, cmd + 1 + SIZES[0], SIZES[1]);
        memcpy(gVfoCD, cmd + 1 + SIZES[0] + SIZES[1], SIZES[2]);
        SETTINGS_Save();
        Result('A');
        rebootAt = now + 50;
        return;
    }
    const uint16_t addr = cmd[1] | cmd[2] << 8;
    if (cmd[0] == 'R' && n == 4 && cmd[3] <= 128) {   // read memory: 'R' addr len
        uint8_t buf[131] = { 'R', cmd[1], cmd[2] };
        EEPROM_ReadBuffer(addr, buf + 3, cmd[3]);
        SendKiss(6, buf, 3 + cmd[3], NULL, 0);
        return;
    }
    if (cmd[0] == 'X') {   // write memory: 'X' addr data (8-byte blocks, channels only, never calibration)
        const uint16_t len = n - 3;
        if ((addr | len) & 7 || addr + len > 0x1D00) { Result('L'); return; }
        for (uint16_t i = 0; i < len; i += 8)
            EEPROM_WriteBuffer(addr + i, cmd + 3 + i);
        Result('A');
        return;
    }
    if (cmd[0] == 'T') {   // data receive counters (bench tests): 'T' [1 = reset after reading]
        const ModemStats_t *st = MODEM_Stats();
        const uint8_t p[5] = { 'T', st->sync, st->pkt, (uint8_t)st->word0, (uint8_t)(st->word0 >> 8) };
        SendKiss(6, p, 5, NULL, 0);
        if (n >= 2 && cmd[1]) MODEM_ResetStats();
        return;
    }
    if (cmd[0] == 'B') {   // restart (e.g. after writing channels)
        rebootAt = now + 50;
        return;
    }

    if ((cmd[0] != 'S' && cmd[0] != 'N') || n < 9) {
        Result('B');
        return;
    }
    Unpad(to, cmd + 1);
    int len = n - 8;
    if (len > 51) len = 51;
    memcpy(text, cmd + 8, len);
    text[len] = 0;

    bool ok;
    if (cmd[0] == 'S') {
        if (len > SMS_TEXT_LEN) text[SMS_TEXT_LEN] = 0;
        ok = SMS_SendTagged(to, text, now, SMS_TAG_PC);
    } else {
        ok = SMS_SendNet(to, text, len, now, SMS_TAG_PC);
    }
    pcWaiting = ok;
    pcBurst   = false;
    if (!ok)
        Result('B');
}

bool PCLINK_PcOnly(uint32_t now)
{
    if (pcOnly && (!gSettings.pcLink || (int32_t)(now - pcOnlyUntil) >= 0))
        pcOnly = false;
    return pcOnly;
}

void PCLINK_SmsDone(uint8_t ev)
{
    if (!pcWaiting || !(ev & (SMS_EV_DELIVERED | SMS_EV_FAILED | SMS_EV_SENT)) || SMS_DoneTag() != SMS_TAG_PC)
        return;
    pcWaiting = false;
    const bool wasBurst = pcBurst;
    pcBurst = false;
    if (!gSettings.pcLink) return;
    if ((ev & SMS_EV_DELIVERED) && wasBurst) {   // 'D' 'A' + mask of the parts the station has
        const uint32_t m = SMS_AckMask();
        const uint8_t p[6] = { 'D', 'A', (uint8_t)m, (uint8_t)(m >> 8), (uint8_t)(m >> 16), (uint8_t)(m >> 24) };
        SendKiss(6, p, 6, NULL, 0);
        return;
    }
    if (ev & SMS_EV_DELIVERED)      Result('A');
    else if (ev & SMS_EV_REJECTED)  Result('R');   // the user cancelled: stop sending the answer
    else if (ev & SMS_EV_SENT)      Result('S');
    else if (ev & SMS_EV_TX_LOCKED) Result('L');
    else                            Result('F');
}

void PCLINK_OnSms(const char *from, const char *to, const char *text, int len)
{
    if (!gSettings.pcLink)
        return;
    uint8_t h[15] = { 'M' };
    Pad(h + 1, from);
    Pad(h + 8, to);
    SendKiss(6, h, 15, (const uint8_t *)text, len);
}

// ------------------------------------------------------------------ data frames over the air
// AX.25 digipeater: the first not yet repeated address in the path is my callsign
// (e.g. "DO5LC-1" or "DO5LC"): mark it as repeated and send the frame again
static bool Digi(uint8_t *f, int len)
{
    uint8_t me[6], ssid = 0;
    const char *c = gSettings.call;
    int i = 0;
    for (; i < 6 && *c && *c != '-' && *c != '/'; i++) me[i] = (uint8_t)(*c++ << 1);
    for (; i < 6; i++) me[i] = ' ' << 1;
    if (*c == '-') for (c++; *c >= '0' && *c <= '9'; c++) ssid = ssid * 10 + (*c - '0');
    if (!gSettings.call[0])
        return false;
    for (int a = 14; a + 7 <= len; a += 7) {
        if (f[a - 1] & 1) return false;     // the address before was the last one
        if (f[a + 6] & 0x80) continue;      // repeated already
        if (memcmp(f + a, me, 6) || ((f[a + 6] >> 1) & 0x0F) != ssid) return false;
        f[a + 6] |= 0x80;
        return true;
    }
    return false;
}

void PCLINK_OnPacket(const uint16_t *w)
{
    if (!gSettings.pcLink && !gExt.digi)
        return;
    const Packet_t *p = (const Packet_t *)w;
    if (p->len > FRAG_DATA || MODEM_Crc(p, 70, 0) != p->crc) {
        rxActive = false;
        return;
    }
    const uint8_t idx   = p->frag >> 4;
    const uint8_t count = (p->frag & 0x0F) + 1;

    if (idx == 0) {
        rxActive  = true;
        rxStation = p->station;
        rxSeq     = p->seq;
        rxNext    = 0;
        rxLen     = 0;
    }
    if (!rxActive || p->station != rxStation || p->seq != rxSeq || idx != rxNext ||
        rxLen + p->len > MAX_FRAME) {
        rxActive = false;   // a part is missing: the whole frame is lost
        return;
    }
    memcpy(frame + rxLen, p->data, p->len);
    rxLen += p->len;
    if (++rxNext == count) {
        rxActive = false;
        if (gSettings.pcLink) SendKiss(0, frame, rxLen, NULL, 0);
        if (gExt.digi && Digi(frame, rxLen)) Queue(frame, rxLen);   // repeat it
    }
}

void PCLINK_OnAx25(uint8_t *f, int len)
{
    if (len > MAX_FRAME)
        return;
    if (gSettings.pcLink) SendKiss(0, f, len, NULL, 0);
    if (gExt.digi && Digi(f, len)) Queue(f, len);   // repeat it
}

bool PCLINK_TxPending(void)
{
    return txqUsed != 0;
}

static uint16_t MoreFrames(void)   // next queued frame into "frame" (same transmission)
{
    return txqUsed ? Dequeue(frame) : 0;
}

static void SendFrame(uint16_t len)
{
    Vfo_t *v = ACTIVE_VFO();
    if (gSettings.txLock || !RADIO_TxAllowed(v))
        return;
    if (MODEM_Mode() == MODEM_AX25) {   // real packet radio: AFSK 1200
        AX25_Send(frame, len, kissTxDelay, MoreFrames);
        return;
    }

    rxActive = false;   // "frame" is used for sending now
    RADIO_StartTx(v, false);
    SYSTEM_DelayMs(kissTxDelay ? kissTxDelay : SMS_TxDelayMs());
    for (uint8_t k = 0; len; len = ++k < 7 ? MoreFrames() : 0) {   // waiting frames in the same transmission
        const uint8_t count = (len + FRAG_DATA - 1) / FRAG_DATA;
        txSeq++;
        for (uint8_t i = 0; i < count; i++) {
            const uint16_t off = i * FRAG_DATA;
            const uint8_t  n   = len - off > FRAG_DATA ? FRAG_DATA : len - off;
            Packet_t p;
            memset(&p, 0, sizeof(p));
            p.magic   = PCLINK_MAGIC;
            p.station = station;
            p.seq     = txSeq;
            p.frag    = (i << 4) | (count - 1);
            p.len     = n;
            memcpy(p.data, frame + off, n);
            p.crc     = MODEM_Crc(&p, 70, 0);
            MODEM_Send(p.w);
            SYSTEM_DelayMs(30);   // the receiver gets ready for the next part
        }
    }
    RADIO_StopTx(v);
    SMS_Aired();
}

bool PCLINK_Tick(uint32_t now, bool busy)
{
    if (rebootAt && (int32_t)(now - rebootAt) >= 0)
        *(volatile uint32_t *)0xE000ED0CU = 0x05FA0004U;   // SCB->AIRCR: system reset
    if (!gSettings.pcLink) {
        cmdLen = 0;
        smack  = false;
        if (!gExt.digi) txqUsed = txqHead = txqTail = 0;   // the digipeater still sends without the PC
    }
    if (cmdLen)
        Command(now);

    if (!txqUsed || SMS_Sending())
        return false;

    // wait until the channel is free, after 3 s send anyway
    if (!waiting) {
        // 1.8: packet goes out on the channel named "PKT ..." (60 s, then back), not during an Internet request
        static bool held;
        if (held && NETUI_Waiting())
            return false;
        const int pkt = gSettings.dual ? -1 : RADIO_FindKind("PKT", -1, NULL);
        held = pkt >= 0 && NETUI_Waiting();
        if (held)
            return false;
        if (pkt >= 0)
            RADIO_Visit(pkt, 6000);   // switched: the 80 ms below let the receiver settle
        waiting   = true;
        waitSince = now;
    }
    if (now - waitSince < 8)   // 80 ms: collect frames the PC sends together (one transmission)
        return false;
    if (busy && now - waitSince < 300)
        return false;
    waiting = false;

    const uint16_t n = Dequeue(frame);
    SendFrame(n);
    return true;
}
