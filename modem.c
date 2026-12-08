/* FSK modem. Register values are the AirCopy ones of the open firmware
 * (BK4819_SetupAircopy, BK4819_PrepareFSKReceive), the same as in the data link firmware.
 */
#include "driver/bk4819.h"
#include "driver/system.h"
#include "ax25.h"
#include "modem.h"
#include "pocsag.h"
#include "settings.h"

#define POCSAG_WORDS 100                 // 200 bytes after the sync word: 3 batches
static uint16_t rxBuf[POCSAG_WORDS];
static uint16_t sync5A, sync5B;          // the chip's own sync word, back after POCSAG
static bool     syncSaved;
static ModemStats_t stats;
const ModemStats_t *MODEM_Stats(void) { return &stats; }
void MODEM_ResetStats(void) { stats = (ModemStats_t){ 0 }; }
static void Count(uint8_t *c) { if (*c < 99) (*c)++; }
static uint8_t  rxWords;
static uint32_t lastWordAt;
static void   (*idle)(void);
static uint8_t  mode;   // MODEM_FSK / MODEM_POCSAG
static uint16_t extraMask, extraSeen;   // other chip interrupts (VOX), kept for the main loop

void MODEM_SetExtraIrq(uint16_t mask)
{
    extraMask = mask;
}

uint16_t MODEM_TakeIrq(void)
{
    const uint16_t r = extraSeen;
    extraSeen = 0;
    return r;
}

void MODEM_PollIrq(void)   // while transmitting (no packet receive running)
{
    while (BK4819_ReadRegister(BK4819_REG_0C) & 1u) {
        BK4819_WriteRegister(BK4819_REG_02, 0);
        extraSeen |= BK4819_ReadRegister(BK4819_REG_02) & extraMask;
    }
}

void MODEM_SetMode(uint8_t m)
{
    mode = m <= MODEM_MFSK ? m : MODEM_FSK;   // MFSK (FSK2) is the last mode
}

/* DTMF data (repeater channels): every byte as two DTMF digits, high nibble first. The chip
 * decodes DTMF itself. Trailing zero bytes of the 70 data bytes are left out, the 2 CRC bytes
 * always come last; silence ends the packet. Digit value = the chip's code: 0-9, A-D, *, #. */
static uint8_t dtmfNib[MODEM_PACKET_WORDS * 4 + 1];   // the digits received, one per byte
static uint8_t dtmfN;   // digits received
static uint32_t dtmfAt;   // tick of the last one
static const uint16_t ROW_HZ[4] = { 697, 770, 852, 941 };
static const uint16_t COL_HZ[4] = { 1209, 1336, 1477, 1633 };
static const uint8_t  DTMF_RC[16] = {   // row << 2 | column for 0..9, A, B, C, D, *, #
    0xD, 0x0, 0x1, 0x2, 0x4, 0x5, 0x6, 0x8, 0x9, 0xA, 0x3, 0x7, 0xB, 0xF, 0xC, 0xE };
static const uint8_t DTMF_ON[3]  = { 50, 70, 100 };   // ms tone, per speed
static const uint8_t DTMF_OFF[3] = { 40, 60, 100 };   // ms pause

// digits -> packet; true when magic ("SM") and CRC agree
static bool DtmfPacket(const uint8_t *nib, int n, uint8_t *p)
{
    if (n & 1 || n < 12) return false;
    const int len = n / 2 - 2;
    for (int i = 0; i < 72; i++) p[i] = 0;
    for (int i = 0; i < n / 2; i++)
        p[i < len ? i : 70 + i - len] = (uint8_t)(nib[2 * i] << 4 | nib[2 * i + 1]);
    return p[0] == 0x4D && p[1] == 0x53 && MODEM_Crc(p, 70, 0xFFFF) == (p[70] | p[71] << 8);
}

// One digit lost (odd count): each value at each place. One heard wrong: each value at each
// place in its stead. About 2300 tries at most, a fraction of a second, only for a bad packet.
static bool DtmfRepair(int n, uint8_t *p)
{
    uint8_t t[sizeof(dtmfNib)];
    const int ins = n & 1;
    for (int at = 0; at < n + ins; at++) {
        for (int i = 0, j = 0; i < n + ins; i++)
            t[i] = i == at && ins ? 0 : dtmfNib[j++];
        for (uint8_t v = 0; v < 16; v++) {
            t[at] = v;
            if (DtmfPacket(t, n + ins, p)) return true;
        }
    }
    return false;
}

static uint16_t ToneReg(uint16_t hz)
{
    return (uint16_t)(((uint32_t)hz * 1353245u + (1u << 16)) >> 17);
}

static void Wait(int ms)
{
    while (ms-- > 0) {
        if (idle) idle();
        SYSTEM_DelayMs(1);
    }
}

static void SendDtmf(const uint8_t *b)
{
    int len = 70;
    while (len && !b[len - 1])
        len--;
    const uint8_t on = DTMF_ON[gExt.dtmfSpeed], off = DTMF_OFF[gExt.dtmfSpeed];

    BK4819_WriteRegister(BK4819_REG_59, 0x0068);   // FSK off
    BK4819_WriteRegister(BK4819_REG_58, 0);
    BK4819_EnterTxMute();
    BK4819_WriteRegister(BK4819_REG_70, 0xD3D3);   // tone 1 + tone 2 on, gain 83 each
    for (int i = 0; i < 2 * (len + 2); i++) {
        const uint8_t byte = i / 2 < len ? b[i / 2] : b[70 + i / 2 - len];
        const uint8_t rc   = DTMF_RC[i & 1 ? byte & 15 : byte >> 4];
        BK4819_WriteRegister(BK4819_REG_71, ToneReg(ROW_HZ[rc >> 2]));
        BK4819_WriteRegister(BK4819_REG_72, ToneReg(COL_HZ[rc & 3]));
        BK4819_ExitTxMute();
        Wait(on);
        BK4819_EnterTxMute();
        Wait(off);
    }
    BK4819_WriteRegister(BK4819_REG_70, 0);
    BK4819_ExitTxMute();
    Wait(MODEM_DTMF_GAP * 10 + 50);   // carrier only: the receiver sees the end of the packet
}

uint8_t MODEM_Mode(void)
{
    return mode;
}

void MODEM_SetIdle(void (*fn)(void))
{
    idle = fn;
}

uint16_t MODEM_Crc(const void *data, int len, uint16_t crc)
{
    const uint8_t *p = data;
    while (len--) {
        crc ^= (uint16_t)*p++ << 8;
        for (int i = 0; i < 8; i++)
            crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
    }
    return crc;
}

// scrambling, so long runs of the same bit never go on the air (word 0 stays readable)
const uint16_t WHITEN[8] = { 0x6C16, 0xE614, 0x912E, 0x400D, 0x3521, 0x40D5, 0x0313, 0x80E9 };

#define MFSK_SYNC  0xA559  // 0xC2 Manchester coded
#define MFSK_WORDS 72   // one Manchester word per packet byte

static int Words(void)
{
    return mode == MODEM_POCSAG ? POCSAG_WORDS : mode == MODEM_MFSK ? MFSK_WORDS : MODEM_PACKET_WORDS;
}

// Manchester: bit 1 = 10, bit 0 = 01, most significant bit first
static uint16_t Manchester(uint8_t b)
{
    uint16_t w = 0;
    for (int k = 7; k >= 0; k--)
        w = (uint16_t)(w << 2 | (b >> k & 1 ? 2 : 1));
    return w;
}

// back to a byte; a pair that is 00 or 11 (a chip lost) takes its first chip, the CRC decides
static uint8_t Unmanchester(uint16_t w)
{
    uint8_t b = 0;
    for (int k = 7; k >= 0; k--)
        b = (uint8_t)(b << 1 | (w >> (2 * k + 1) & 1));
    return b;
}

// POCSAG sync word 0x7CD215D8. How the chip orders the bytes in the register and whether
// its FSK has the same polarity as a pager transmitter is not known: Settings > Pager > Var.
static uint16_t PagerWord(uint16_t w)
{
    if (gExt.pagerVar & 1) w = (uint16_t)(w << 8 | w >> 8);
    if (gExt.pagerVar & 2) w = ~w;
    return w;
}

static void Setup(void)
{
    BK4819_WriteRegister(BK4819_REG_24, 0);   // DTMF decoder off (DTMF mode turns it on in StartRx)
    if (!syncSaved) {
        sync5A    = BK4819_ReadRegister(BK4819_REG_5A);
        sync5B    = BK4819_ReadRegister(BK4819_REG_5B);
        syncSaved = true;
    }
    if (mode == MODEM_POCSAG) {
        BK4819_WriteRegister(BK4819_REG_70, 0x00E0);
        BK4819_WriteRegister(BK4819_REG_72, 0x3065);   // 1200 baud
        BK4819_WriteRegister(BK4819_REG_58, 0x00C1);   // FSK, 1.2K RX bandwidth
        BK4819_WriteRegister(BK4819_REG_5A, PagerWord(0x7CD2));
        BK4819_WriteRegister(BK4819_REG_5B, PagerWord(0x15D8));
        BK4819_WriteRegister(BK4819_REG_5C, 0x5665);
        BK4819_WriteRegister(BK4819_REG_5D, (POCSAG_WORDS * 2 - 1) << 8);
        return;
    }
    if (mode == MODEM_MFSK) {
        BK4819_WriteRegister(BK4819_REG_70, 0x00E0);
        BK4819_WriteRegister(BK4819_REG_72, 0x3065);   // 1200 baud
        BK4819_WriteRegister(BK4819_REG_58, 0x00C1);
        BK4819_WriteRegister(BK4819_REG_5A, MFSK_SYNC);
        BK4819_WriteRegister(BK4819_REG_5B, MFSK_SYNC);
        BK4819_WriteRegister(BK4819_REG_5C, 0xAA30);   // chip CRC off
        BK4819_WriteRegister(BK4819_REG_5D, (MFSK_WORDS * 2 - 1) << 8);
        return;
    }
    if (mode == MODEM_AX25) {
        // AFSK receiver 1200/2400 Hz (2200 Hz counts as the high tone), RX gain 3 as found in 1.3.2.
        // Sync = tone pattern of HDLC flags: 7 equal tones, 1 other. No chip CRC, longest packet.
        const uint16_t s = gExt.tncMode == 2 ? 0x0101 : 0xFEFE;
        BK4819_WriteRegister(BK4819_REG_58, (3u << 13) | (4u << 10) | (3u << 8) | (3u << 6) | (4u << 1) | 1u);
        BK4819_WriteRegister(BK4819_REG_5A, s);
        BK4819_WriteRegister(BK4819_REG_5B, s);
        BK4819_WriteRegister(BK4819_REG_5C, 0xAA30);
        BK4819_WriteRegister(BK4819_REG_5D, 0xFEE0);   // 2047 bytes
        return;
    }
    BK4819_WriteRegister(BK4819_REG_5A, sync5A);
    BK4819_WriteRegister(BK4819_REG_5B, sync5B);
    BK4819_WriteRegister(BK4819_REG_70, 0x00E0);   // tone 2 is the FSK generator, gain 96
    BK4819_WriteRegister(BK4819_REG_72, 0x3065);   // 1200 baud
    BK4819_WriteRegister(BK4819_REG_58, 0x00C1);   // FSK on, 1.2K RX bandwidth
    BK4819_WriteRegister(BK4819_REG_5C, 0x5665);   // chip CRC on
    BK4819_WriteRegister(BK4819_REG_5D, 0x4700);   // 72 byte packets
}

// DTMF digits are heard in the SMS modes besides FSK and FSK2, whatever the channel: a DM-1701
// or a K5 set to DTMF reaches a K5 on any setting. Digits in progress are kept across the FSK
// receiver's restarts (a false sync); the 250 ms pause ends their packet.
static void DtmfOn(void)
{
    BK4819_WriteRegister(BK4819_REG_21, 0x06D8);   // DTMF decoder, values of the open firmware
    BK4819_WriteRegister(BK4819_REG_24, 0x8C7F);   // on, DTMF, threshold 24, 15 symbols
}

void MODEM_StartRx(void)
{
    rxWords = 0;
    if (mode == MODEM_DTMF) {
        BK4819_WriteRegister(BK4819_REG_3F, 0);
        BK4819_WriteRegister(BK4819_REG_59, 0x0068);   // FSK off
        BK4819_WriteRegister(BK4819_REG_58, 0);
        BK4819_WriteRegister(BK4819_REG_70, 0);
        DtmfOn();
        BK4819_WriteRegister(BK4819_REG_02, 0);
        BK4819_RX_TurnOn();
        BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_DTMF_5TONE_FOUND | extraMask);
        return;
    }
    Setup();
    BK4819_WriteRegister(BK4819_REG_3F, 0);
    BK4819_WriteRegister(BK4819_REG_59, 0x0068);   // FSK reset: 7 byte preamble, 4 byte sync
    BK4819_WriteRegister(BK4819_REG_02, 0);
    BK4819_RX_TurnOn();
    const bool sms = mode == MODEM_FSK || mode == MODEM_MFSK;
    if (sms) DtmfOn();
    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_FSK_RX_FINISHED | BK4819_REG_3F_FSK_FIFO_ALMOST_FULL | BK4819_REG_3F_FSK_RX_SYNC |
                         (sms ? BK4819_REG_3F_DTMF_5TONE_FOUND : 0) | extraMask);
    BK4819_WriteRegister(BK4819_REG_59, 0x4068);   // clear RX FIFO
    BK4819_WriteRegister(BK4819_REG_59, mode == MODEM_FSK ? 0x3068 : 0x1068);   // RX on, scrambler on (POCSAG, AX.25: off)
    if (mode == MODEM_AX25) AX25_RxReset();
    rxWords = 0;
}

// back to normal audio: FSK off, otherwise the chip sends no microphone audio
void MODEM_Stop(void)
{
    BK4819_WriteRegister(BK4819_REG_3F, 0);
    BK4819_WriteRegister(BK4819_REG_59, 0x0068);   // FSK RX/TX off, FIFOs reset
    BK4819_WriteRegister(BK4819_REG_58, 0);        // FSK mode off
    BK4819_WriteRegister(BK4819_REG_70, 0);        // tone 2 generator off
    BK4819_WriteRegister(BK4819_REG_24, 0);        // DTMF decoder off
    BK4819_WriteRegister(BK4819_REG_02, 0);
    BK4819_WriteRegister(BK4819_REG_3F, extraMask);   // VOX keeps reporting while sending
    rxWords = 0;
}

bool MODEM_Poll(uint16_t *packet, uint32_t now)
{
    while (BK4819_ReadRegister(BK4819_REG_0C) & 1u) {   // chip interrupt pending
        BK4819_WriteRegister(BK4819_REG_02, 0);
        const uint16_t irq = BK4819_ReadRegister(BK4819_REG_02);
        extraSeen |= irq & extraMask;
        if (irq & BK4819_REG_02_FSK_RX_SYNC)
            Count(&stats.sync);
        if (irq & BK4819_REG_02_DTMF_5TONE_FOUND) {
            const uint8_t c = (BK4819_ReadRegister(BK4819_REG_0B) >> 8) & 0x0F;
            if (dtmfN < sizeof(dtmfNib) - 1) dtmfNib[dtmfN++] = c;
            dtmfAt = now;
            Count(&stats.sync);   // digits
        }
        if (mode == MODEM_DTMF) continue;

        if (mode == MODEM_AX25) {   // raw bits to the HDLC decoder
            if (irq & BK4819_REG_02_FSK_FIFO_ALMOST_FULL) {
                lastWordAt = now;
                rxWords    = 1;
                bool keep  = true;
                for (int i = 0; i < 4; i++)
                    keep &= AX25_RxWord(BK4819_ReadRegister(BK4819_REG_5F));
                if (!keep) MODEM_StartRx();
            } else if (irq & BK4819_REG_02_FSK_RX_FINISHED) {
                MODEM_StartRx();
            }
            continue;
        }
        if (irq & BK4819_REG_02_FSK_FIFO_ALMOST_FULL) {
            lastWordAt = now;
            for (int i = 0; i < 4 && rxWords < Words(); i++)
                rxBuf[rxWords++] = BK4819_ReadRegister(BK4819_REG_5F);

            if (mode == MODEM_POCSAG && rxWords >= POCSAG_WORDS) {   // chip CRC means nothing here
                MODEM_StartRx();
                POCSAG_Batch(rxBuf, POCSAG_WORDS);
                return false;
            }
            if (rxWords >= Words()) {
                const bool crcError = BK4819_ReadRegister(BK4819_REG_0B) & 0x0010u;
                Count(&stats.pkt);
                Count(crcError ? &stats.crc : &stats.ok);
                stats.word0 = rxBuf[0];
                MODEM_StartRx();
                if (mode == MODEM_MFSK) {   // no chip CRC, no scrambler: our CRC decides
                    uint8_t *p = (uint8_t *)packet;
                    for (int i = 0; i < MFSK_WORDS; i++) p[i] = Unmanchester(rxBuf[i]);
                    return true;
                }
                // the chip CRC flag is read before its CRC bytes are in: our own CRC decides (sms.c)
                packet[0] = rxBuf[0];
                for (int i = 1; i < MODEM_PACKET_WORDS; i++)
                    packet[i] = rxBuf[i] ^ WHITEN[i % 8];
                return true;
            }
        }
    }

    if (dtmfN && now - dtmfAt > MODEM_DTMF_GAP) {
        const int n = dtmfN;
        dtmfN = 0;
        Count(&stats.pkt);
        if (!DtmfPacket(dtmfNib, n, (uint8_t *)packet) && !DtmfRepair(n, (uint8_t *)packet)) {
            Count(&stats.crc);
            return false;
        }
        stats.word0 = packet[0];
        Count(&stats.ok);
        return true;
    }

    if (rxWords && now - lastWordAt > 100) {   // packet started but never finished (1 s)
        const int n = rxWords;
        MODEM_StartRx();
        if (mode == MODEM_POCSAG)   // short pager transmission: decode what came
            POCSAG_Batch(rxBuf, n);
    }
    return false;
}

static void SendWords(const uint16_t *w, int words, uint16_t sync);

void MODEM_Send(const uint16_t *packet)
{
    BK4819_ExitTxMute();
    // microphone off: room noise must not mix into the data tones
    BK4819_WriteRegister(BK4819_REG_30, 0xC1FE & ~BK4819_REG_30_ENABLE_MIC_ADC);
    if (mode == MODEM_DTMF) {
        SendDtmf((const uint8_t *)packet);
        return;
    }
    if (mode == MODEM_MFSK) {
        uint16_t w[MFSK_WORDS];
        const uint8_t *p = (const uint8_t *)packet;
        for (int i = 0; i < MFSK_WORDS; i++) w[i] = Manchester(p[i]);
        SendWords(w, MFSK_WORDS, MFSK_SYNC);
        return;
    }
    const uint8_t keep = mode;
    if (mode == MODEM_POCSAG || mode == MODEM_AX25) mode = MODEM_FSK;   // SMS stay FSK
    Setup();
    mode = keep;
    SYSTEM_DelayMs(20);

    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_FSK_TX_FINISHED);
    BK4819_WriteRegister(BK4819_REG_59, 0x8068);   // clear TX FIFO
    BK4819_WriteRegister(BK4819_REG_59, 0x0068);
    BK4819_WriteRegister(BK4819_REG_5F, packet[0]);
    for (int i = 1; i < MODEM_PACKET_WORDS; i++)
        BK4819_WriteRegister(BK4819_REG_5F, packet[i] ^ WHITEN[i % 8]);
    SYSTEM_DelayMs(20);
    BK4819_WriteRegister(BK4819_REG_59, 0x2868);   // send, chip scrambler on

    // 72 bytes + preamble at 1200 baud: about 0.6 s
    for (int t = 0; t < 1000 && !(BK4819_ReadRegister(BK4819_REG_0C) & 1u); t++) {
        if (idle) idle();
        SYSTEM_DelayMs(1);
    }
    BK4819_WriteRegister(BK4819_REG_02, 0);
    SYSTEM_DelayMs(10);
    BK4819_WriteRegister(BK4819_REG_3F, 0);
}

/* Raw words in the chip's raw mode: its preamble and the sync word sync twice, then the words,
 * without CRC or scrambler. From bytes b (n of them, two per word, swap = first byte high) or
 * from words w. Longer than its FIFO: the first 32 words go in before the start, the rest one
 * word every 13.3 ms (16 bits at 1200 baud). */
static void SendStream(const uint8_t *b, const uint16_t *wd, int n, bool swap, uint16_t sync)
{
    BK4819_ExitTxMute();
    BK4819_WriteRegister(BK4819_REG_30, 0xC1FE & ~BK4819_REG_30_ENABLE_MIC_ADC);
    const uint8_t keep = mode;
    mode = MODEM_FSK;
    Setup();
    mode = keep;
    n &= ~1;
    BK4819_WriteRegister(BK4819_REG_5A, sync);
    BK4819_WriteRegister(BK4819_REG_5B, sync);
    BK4819_WriteRegister(BK4819_REG_5C, 0xAA30);   // chip CRC off
    BK4819_WriteRegister(BK4819_REG_5D, (uint16_t)(((n - 1) & 0xFF) << 8 | ((n - 1) >> 8 & 7) << 5));
    SYSTEM_DelayMs(20);

    BK4819_WriteRegister(BK4819_REG_3F, BK4819_REG_3F_FSK_TX_FINISHED);
    BK4819_WriteRegister(BK4819_REG_59, 0x8068);   // clear TX FIFO
    BK4819_WriteRegister(BK4819_REG_59, 0x0068);
    const int words = n / 2;
#define WORD(i) (wd ? wd[i] : swap ? b[2 * (i)] << 8 | b[2 * (i) + 1] : b[2 * (i)] | b[2 * (i) + 1] << 8)
    int w = 0;
    for (; w < words && w < 32; w++)
        BK4819_WriteRegister(BK4819_REG_5F, WORD(w));
    BK4819_WriteRegister(BK4819_REG_59, 0x0868);   // send, no scrambler

    // chip preamble + sync (11 bytes) and 8 of our words have gone out before the first refill
    uint32_t t = 0, next = 73 + 107;
    int part = 0;
    while (t < 200u + (uint32_t)n * 7u && !(BK4819_ReadRegister(BK4819_REG_0C) & 1u)) {
        if (w < words && t >= next) {
            BK4819_WriteRegister(BK4819_REG_5F, WORD(w));
            w++;
            next += ++part % 3 ? 13 : 14;   // 13.33 ms per word
            continue;
        }
        if (idle) idle();
        SYSTEM_DelayMs(1);
        t++;
    }
#undef WORD
    BK4819_WriteRegister(BK4819_REG_02, 0);
    SYSTEM_DelayMs(10);
    BK4819_WriteRegister(BK4819_REG_3F, 0);
}

void MODEM_SendRaw(const uint8_t *b, int n, bool swap)
{
    SendStream(b, 0, n, swap, 0xAAAA);   // the sync looks like more preamble (POCSAG has its own)
}

static void SendWords(const uint16_t *w, int words, uint16_t sync)
{
    SendStream(0, w, words * 2, false, sync);
}
