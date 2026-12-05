#include "external/printf/printf.h"
#include <string.h>

#include "clock.h"
#include "driver/bk4819.h"
#include "driver/eeprom.h"
#include "driver/system.h"
#include "modem.h"
#include "netui.h"
#include "pclink.h"
#include "pocsag.h"
#include "radio.h"
#include "settings.h"
#include "sms.h"

#define MAGIC     0x534D   // "SM"
#define TYPE_MSG  1
#define TYPE_ACK  2
#define TYPE_NET  3   // part of an Internet answer: text[0] = part << 4 | (parts - 1)
#define TYPE_NAK  4   // "received, but rejected": the user cancelled the request
#define TYPE_NETB  5  // Internet answer part sent in a burst (several parts, one key-up)
#define TYPE_NETBL 6  // the last part of a burst: answer now
#define TYPE_NETACK 7 // answer to a burst: text[0..3] = bit mask of all parts we have
#define TYPE_PATH  8  // over digipeaters: to = receiver, from = writer,
                      // text[0..6] VIA1, [7..13] VIA2 (spaces = none), [14] hop (0 = from the writer), then the text
#define PATH_HEAD  15
#define TYPE_TEST  9   // bytes 4..69 = TestByte(i), for the link test
#define BURST_MAX 6
#define TAIL      400   // repeater: 4 s after the last packet the carrier is still ours
#define SLOTS     6

typedef union {
    uint16_t w[MODEM_PACKET_WORDS];
    struct __attribute__((packed)) {
        uint16_t magic;
        uint8_t  type;
        uint8_t  id;
        char     to[7];      // space padded
        char     from[7];
        uint8_t  len;
        char     text[51];
        uint16_t crc;        // over the 70 bytes before
    };
} Packet_t;

_Static_assert(sizeof(Packet_t) == 72, "packet must be 72 bytes");
_Static_assert(sizeof(Sms_t) == 64, "message must be 64 bytes");

static const uint16_t SLOT_ADDR[SLOTS] = { 0x1C00, 0x1C40, 0x1C80, 0x1CC0, 0x1D80, 0x1DC0 };

static Sms_t    list[SMS_MAX];   // [0] = newest
static int      count;
static uint16_t nextSeq = 1;

static struct {                  // packet being sent
    bool     active, waitAck;
    uint16_t seq;                // message in the list, 0 = not kept (Internet answer)
    uint8_t  type, id, tries, len, tag;
    char     to[8];
    char     from[8];            // digipeater: the writer, "" = me
    char     ackFrom[8];         // who answers "received" (next hop)
    char     text[51];
    uint32_t nextAt, ackUntil, giveUpAt;
} tx;
static bool    pagerNew;
static SmsTest_t test;

static uint8_t TestByte(int i) { return (uint8_t)(i * 37 + 11); }
const SmsTest_t *SMS_Test(void) { return &test; }
static uint8_t doneTag;
static bool    noStore;          // PC link mode: messages only go to the PC
static uint32_t lastAir;         // last packet heard or sent (repeater tail)
static uint32_t ackMask;         // from the last burst answer

static Packet_t pk[BURST_MAX];   // packets of one transmission

static struct {                  // burst of Internet answer parts (tx.type == TYPE_NETB)
    uint8_t n;
    uint8_t len[BURST_MAX];
    char    text[BURST_MAX][51];
} burst;

static struct {                  // "received" answer to send
    bool     active, reject, burst;
    uint8_t  id;
    char     to[8];
    uint32_t at;
} ack;

static struct {                  // Internet answers from this station are refused
    char     from[8];
    uint32_t until;
} reject;

static struct { char from[8]; uint8_t id; } seen[8];   // against doubles after a repeat
static uint8_t  seenNext;
static uint32_t rnd = 0x1234567;

static bool Passed(uint32_t now, uint32_t when) { return (int32_t)(now - when) >= 0; }

static uint32_t Random(void)
{
    rnd = rnd * 1103515245u + 12345u + (uint16_t)BK4819_ReadRegister(BK4819_REG_67);
    return rnd >> 8;
}

static uint16_t Crc(const void *data, int len)
{
    return MODEM_Crc(data, len, 0xFFFF);
}

// ------------------------------------------------------------------ storage
static uint8_t Sum(const Sms_t *m)
{
    const uint8_t *p = (const uint8_t *)m;
    uint8_t s = 0xA5;
    for (unsigned i = 4; i < sizeof(*m); i++)   // everything after mark/flags/id/sum
        s = (s << 1 | s >> 7) ^ p[i];
    return s ^ m->flags ^ m->id;
}

static void WriteSlot(int slot, const Sms_t *m)
{
    const uint8_t *p = (const uint8_t *)m;
    for (unsigned i = 0; i < sizeof(Sms_t); i += 8)
        EEPROM_WriteBuffer(SLOT_ADDR[slot] + i, p + i);   // skips unchanged blocks
}

static void Persist(Sms_t *m)   // only the newest SLOTS messages live in the EEPROM
{
    if (m->seq + SLOTS < nextSeq)
        return;
    m->mark = 0x5A;
    m->sum  = Sum(m);
    WriteSlot(m->seq % SLOTS, m);
}

static void EraseSlotOf(const Sms_t *m)
{
    if (m->seq + SLOTS < nextSeq)
        return;
    Sms_t empty;
    memset(&empty, 0xFF, sizeof(empty));
    WriteSlot(m->seq % SLOTS, &empty);
}

void SMS_Init(void)
{
    count = 0;
    for (int s = 0; s < SLOTS; s++) {
        Sms_t m;
        EEPROM_ReadBuffer(SLOT_ADDR[s], &m, sizeof(m));
        if (m.mark != 0x5A || m.sum != Sum(&m))
            continue;
        m.call[7] = 0;
        m.text[SMS_TEXT_LEN] = 0;
        m.flags &= ~SMS_SENDING;
        // sorted insert, newest first
        int i = count++;
        while (i > 0 && list[i - 1].seq < m.seq) {
            list[i] = list[i - 1];
            i--;
        }
        list[i] = m;
        if (m.seq >= nextSeq)
            nextSeq = m.seq + 1;
    }
}

static Sms_t *Add(const Sms_t *m)
{
    if (count < SMS_MAX) count++;
    memmove(&list[1], &list[0], (count - 1) * sizeof(Sms_t));
    list[0] = *m;
    list[0].seq = nextSeq++;
    Persist(&list[0]);
    return &list[0];
}

static Sms_t *Find(uint16_t seq)
{
    for (int i = 0; i < count; i++)
        if (list[i].seq == seq)
            return &list[i];
    return NULL;
}

int    SMS_Count(void)  { return count; }
Sms_t *SMS_Get(int i)   { return i >= 0 && i < count ? &list[i] : NULL; }
bool   SMS_Sending(void) { return tx.active; }
uint8_t SMS_DoneTag(void) { return doneTag; }

int SMS_Unread(void)
{
    int n = 0;
    for (int i = 0; i < count; i++)
        if (!(list[i].flags & (SMS_OUT | SMS_READ)))
            n++;
    return n;
}

void SMS_MarkRead(Sms_t *m)
{
    if (m->flags & SMS_READ)
        return;
    m->flags |= SMS_READ;
    Persist(m);
}

void SMS_Delete(Sms_t *m)
{
    const int i = m - list;
    if (i < 0 || i >= count)
        return;
    if (tx.active && tx.seq == m->seq)
        tx.active = false;
    EraseSlotOf(m);
    memmove(&list[i], &list[i + 1], (count - i - 1) * sizeof(Sms_t));
    count--;
}

void SMS_DeleteAll(void)
{
    Sms_t empty;
    memset(&empty, 0xFF, sizeof(empty));
    for (int s = 0; s < SLOTS; s++)
        WriteSlot(s, &empty);
    count = 0;
    tx.active = false;
}

// ------------------------------------------------------------------ callsigns
static void Pad(char *out7, const char *call)
{
    for (int i = 0; i < 7; i++)
        out7[i] = *call ? *call++ : ' ';
}

static bool Unpad(char *out, const char *in7)   // false = not a callsign
{
    int n = 7;
    while (n > 0 && in7[n - 1] == ' ')
        n--;
    for (int i = 0; i < n; i++) {
        const char c = in7[i];
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '/'))
            return false;
        out[i] = c;
    }
    out[n] = 0;
    return n >= 3;
}

// ------------------------------------------------------------------ air
// ------------------------------------------------------------------ repeater
// A channel with offset = repeater. Then:
//  - the key-up time is longer (repeater has to open, CTCSS has to be detected),
//    unless its carrier is still up from the last packet,
//  - for 4 s after a packet the carrier on the channel is the repeater tail, not
//    another station: answers go out at once instead of waiting for a free channel,
//  - the ACK takes longer to come back.
bool SMS_Repeater(void)
{
    const Vfo_t *v = ACTIVE_VFO();
    return v->dir != OFFSET_OFF && !v->reverse;
}

uint16_t SMS_TxDelayMs(void)
{
    const uint16_t base = SMS_DELAY_MS[gSettings.smsDelay];
    if (!SMS_Repeater() || RADIO_ChannelBusy())   // simplex, or repeater still open
        return base;
    const uint16_t r = RPT_DELAY_MS[gSettings.rptDelay];
    return r > base ? r : base;
}

static bool InTail(uint32_t now)
{
    return SMS_Repeater() && lastAir && !Passed(now, lastAir + TAIL);
}

void SMS_Aired(void)
{
    lastAir = CLOCK_Ticks();
}

// one key-up, n packets back to back
static bool Transmit(Packet_t *p, int n)
{
    Vfo_t *v = ACTIVE_VFO();
    if (gSettings.txLock || !RADIO_TxAllowed(v))
        return false;

    const uint16_t delay = SMS_TxDelayMs();
    RADIO_StartTx(v, false);
    SYSTEM_DelayMs(delay);   // let the receiver (or repeater) open
    for (int i = 0; i < n; i++) {
        p[i].magic = MAGIC;
        p[i].crc   = Crc(&p[i], 70);
        MODEM_Send(p[i].w);
        if (i + 1 < n)
            SYSTEM_DelayMs(60);   // the receiver restarts between packets
    }
    RADIO_StopTx(v);
    SMS_Aired();
    return true;
}

bool SMS_SendTest(void)
{
    if (tx.active)
        return false;
    memset(&pk[0], 0, sizeof(pk[0]));
    uint8_t *b = (uint8_t *)&pk[0];
    for (int i = 4; i < 70; i++) b[i] = TestByte(i);
    pk[0].type = TYPE_TEST;
    return Transmit(pk, 1);
}

static void StartTx(uint8_t type, const char *to, const char *data, int len, uint8_t tag, uint32_t now)
{
    memset(&tx, 0, sizeof(tx));
    tx.active   = true;
    tx.type     = type;
    tx.id       = Random();
    tx.tag      = tag;
    tx.len      = len;
    strncpy(tx.to, to, 7);
    strncpy(tx.ackFrom, to, 7);
    memcpy(tx.text, data, len);
    tx.nextAt   = now;
    tx.giveUpAt = now + 800;    // channel really busy for 8 s -> send anyway
}

bool SMS_SendTagged(const char *to, const char *text, uint32_t now, uint8_t tag)
{
    if (!gSettings.call[0] || tx.active || strlen(to) < 3)
        return false;

    int len = strlen(text);
    if (len > SMS_TEXT_LEN) len = SMS_TEXT_LEN;
    StartTx(TYPE_MSG, to, text, len, tag, now);

    Sms_t m;
    memset(&m, 0, sizeof(m));
    m.flags = SMS_OUT | SMS_READ | SMS_SENDING | (strcmp(to, "ALL") == 0 ? SMS_TO_ALL : 0);
    m.id    = tx.id;
    strncpy(m.call, to, 7);
    memcpy(m.text, text, len);
    if (!noStore)
        tx.seq = Add(&m)->seq;
    return true;
}

int SMS_CallPrefix(const char *s, char open, char close, char *call)
{
    if (s[0] != open)
        return 0;
    int n = 0;
    while (n < CALL_LEN && s[1 + n] && s[1 + n] != close && s[1 + n] != ' ') {
        call[n] = s[1 + n];
        n++;
    }
    call[n] = 0;
    int i = 1 + n;
    if (close != ' ') {
        if (s[i] != close) return 0;
        i++;
    }
    if (s[i] != ' ' || n < 3)
        return 0;
    return i + 1;
}

static int PathVias(const char *t, char v[2][8])   // number of digipeaters in a TYPE_PATH text
{
    const int n1 = Unpad(v[0], t) ? 1 : 0;
    if (!n1) return 0;
    return Unpad(v[1], t + 7) ? 2 : 1;
}

bool SMS_SendPath(const char *to, const char *v1, const char *v2, const char *text, uint32_t now)
{
    if (!v1[0])
        return SMS_Send(to, text, now);
    if (!gSettings.call[0] || tx.active || strlen(to) < 3 || strlen(v1) < 3 || strcmp(to, "ALL") == 0)
        return false;
    const int nv = v2[0] ? 2 : 1;
    int len = strlen(text);
    if (len > SMS_PATH_LEN(nv)) len = SMS_PATH_LEN(nv);

    char d[51];
    Pad(d, v1);
    Pad(d + 7, nv == 2 ? v2 : "");
    d[14] = 0;
    memcpy(d + PATH_HEAD, text, len);
    StartTx(TYPE_PATH, to, d, PATH_HEAD + len, SMS_TAG_USER, now);
    strncpy(tx.ackFrom, v1, 7);

    Sms_t m;
    memset(&m, 0, sizeof(m));
    m.flags = SMS_OUT | SMS_READ | SMS_SENDING;
    m.id    = tx.id;
    strncpy(m.call, to, 7);
    if (nv == 2) snprintf(m.text, sizeof(m.text), "[%s,%s] %.*s", v1, v2, len, text);
    else         snprintf(m.text, sizeof(m.text), "[%s] %.*s", v1, len, text);
    if (!noStore)
        tx.seq = Add(&m)->seq;
    return true;
}

void SMS_AddPager(uint32_t ric, const char *text)
{
    PCLINK_OnSms("POCSAG", "ALL", text, strlen(text));
    if (noStore)
        return;
    Sms_t m;
    memset(&m, 0, sizeof(m));
    m.id = (uint8_t)ric;
    snprintf(m.call, sizeof(m.call), "%lu", (unsigned long)(ric % 10000000));
    snprintf(m.text, sizeof(m.text), "%s", text[0] ? text : "(TONE ONLY)");
    Add(&m);
    pagerNew = true;
}

bool SMS_IsRic(const char *to)
{
    int n = 0;
    for (; to[n]; n++)
        if (to[n] < '0' || to[n] > '9') return false;
    return n >= 1 && n <= 7;
}

bool SMS_SendPage(const char *ric, const char *text)
{
    uint32_t r = 0;
    for (const char *p = ric; *p; p++) r = r * 10 + (*p - '0');
    char t[POCSAG_TEXT + 1];
    snprintf(t, sizeof(t), "%s", text);
    const bool ok = POCSAG_Send(r, t);
    Sms_t m;
    memset(&m, 0, sizeof(m));
    m.flags = SMS_OUT | SMS_READ | SMS_TO_ALL | (ok ? 0 : SMS_FAILED);
    strncpy(m.call, ric, 7);
    strcpy(m.text, t);
    if (!noStore) Add(&m);
    return ok;
}

bool SMS_Send(const char *to, const char *text, uint32_t now)
{
    return SMS_SendTagged(to, text, now, 0);
}

void SMS_RejectNet(const char *from, uint32_t now)
{
    strncpy(reject.from, from, 7);
    reject.from[7] = 0;
    reject.until   = now + 6000;   // 60 s after the last refused part
}

void SMS_AcceptNet(void)
{
    reject.from[0] = 0;
}

void SMS_CancelTagged(uint8_t tag)
{
    if (!tx.active || tx.tag != tag)
        return;
    Sms_t *m = tx.seq ? Find(tx.seq) : NULL;
    if (m) {
        m->flags = (m->flags & ~SMS_SENDING) | SMS_FAILED;
        Persist(m);
    }
    tx.active = false;
}

bool SMS_SendBurst(const char *to, int n, const char (*data)[51], const uint8_t *len, uint32_t now, uint8_t tag)
{
    if (!gSettings.call[0] || tx.active || strlen(to) < 3 || n < 1 || n > BURST_MAX)
        return false;
    for (int i = 0; i < n; i++) {
        if (len[i] < 2 || len[i] > 51) return false;
        burst.len[i] = len[i];
        memcpy(burst.text[i], data[i], len[i]);
    }
    burst.n = n;
    StartTx(TYPE_NETB, to, "", 0, tag, now);
    return true;
}

uint32_t SMS_AckMask(void) { return ackMask; }

bool SMS_SendNet(const char *to, const char *data, int len, uint32_t now, uint8_t tag)
{
    if (!gSettings.call[0] || tx.active || strlen(to) < 3 || len < 1 || len > 51)
        return false;
    StartTx(TYPE_NET, to, data, len, tag, now);
    return true;
}

static void Finish(Sms_t *m, uint8_t flag)
{
    if (m) {
        m->flags = (m->flags & ~SMS_SENDING) | flag;
        Persist(m);
    }
    doneTag   = tx.tag;
    tx.active = false;
}

static uint8_t Receive(Packet_t *p, uint32_t now)
{
    if (p->magic == MAGIC && p->type == TYPE_TEST) {   // link test: count the wrong bits
        const uint8_t *b = (const uint8_t *)p;
        int err = 0, first = 0;
        for (int i = 4; i < 70; i++) {
            uint8_t x = b[i] ^ TestByte(i);
            if (x && !first) first = i;
            while (x) { err += x & 1; x >>= 1; }
        }
        if (test.n < 99) test.n++;
        test.err   = err > 255 ? 255 : err;
        test.first = first;
        test.crc   = Crc(p, 70) == p->crc;
        return 0;
    }
    if (p->magic != MAGIC || Crc(p, 70) != p->crc)
        return 0;
    if (test.ok < 99) test.ok++;

    char to[8], from[8];
    if (!Unpad(to, p->to) || !Unpad(from, p->from))
        return 0;
    if (gSettings.call[0] && strcmp(from, gSettings.call) == 0)
        return 0;   // my own packet (e.g. back from a repeater)
    lastAir = now;

    const bool forMe = gSettings.call[0] && strcmp(to, gSettings.call) == 0;
    const bool toAll = strcmp(to, "ALL") == 0;

    if (p->type == TYPE_ACK || p->type == TYPE_NAK || p->type == TYPE_NETACK) {
        if (forMe && tx.active && tx.waitAck && p->id == tx.id && strcmp(from, tx.ackFrom) == 0) {
            if (p->type == TYPE_NETACK)
                ackMask = (uint8_t)p->text[0] | (uint8_t)p->text[1] << 8 |
                          (uint32_t)(uint8_t)p->text[2] << 16 | (uint32_t)(uint8_t)p->text[3] << 24;
            if (p->type == TYPE_NAK) {
                Finish(Find(tx.seq), SMS_FAILED);
                return SMS_EV_FAILED | SMS_EV_REJECTED;
            }
            Finish(Find(tx.seq), SMS_ACKED);
            return SMS_EV_DELIVERED;
        }
        return 0;
    }
    if (p->type == TYPE_PATH) {
        if (p->len < PATH_HEAD || p->len > 51 || !gSettings.call[0])
            return 0;
        char v[2][8];
        const int nv  = PathVias(p->text, v);
        const int hop = p->text[14];
        if (!nv || hop < 0 || hop > nv)
            return 0;
        const char *target = hop < nv ? v[hop] : to;          // who has to take it now
        const char *sender = hop == 0 ? from : v[hop - 1];    // who just sent it
        if (strcmp(target, gSettings.call) != 0)
            return 0;
        const bool last = hop == nv;
        if (!last && !gSettings.call[0])
            return 0;
        if (!last && !gExt.digi)
            return 0;            // not a digipeater: no answer, the sender gives up

        bool dup = false;
        for (int i = 0; i < 8; i++)
            if (seen[i].id == p->id && strcmp(seen[i].from, from) == 0)
                dup = true;
        if (!last && !dup && tx.active)
            return 0;            // busy with my own packet: no answer, the sender repeats

        ack.active = true;       // every hop is confirmed (also a double: the answer may have been lost)
        ack.burst  = false;
        ack.reject = false;
        ack.id     = p->id;
        strcpy(ack.to, sender);
        ack.at     = now + 30 + Random() % 10;
        if (dup)
            return 0;
        strcpy(seen[seenNext].from, from);
        seen[seenNext].id = p->id;
        seenNext = (seenNext + 1) % 8;

        if (!last) {             // pass it on, after our answer
            StartTx(TYPE_PATH, to, p->text, p->len, SMS_TAG_DIGI, now + 60);
            tx.text[14] = hop + 1;
            tx.id = p->id;
            strcpy(tx.from, from);
            strcpy(tx.ackFrom, hop + 1 < nv ? v[hop + 1] : to);
            return 0;
        }
        const char *body = p->text + PATH_HEAD;
        const int   bl   = p->len - PATH_HEAD;
        PCLINK_OnSms(from, to, body, bl);
        if (noStore)
            return 0;
        Sms_t m;
        memset(&m, 0, sizeof(m));
        m.id = p->id;
        strcpy(m.call, from);
        char clean[37];
        int n = 0;
        for (int i = 0; i < bl && n < 36; i++)
            clean[n++] = (body[i] >= 32 && body[i] < 127) ? body[i] : '?';
        clean[n] = 0;
        if (nv == 2) snprintf(m.text, sizeof(m.text), "[%s,%s] %s", v[0], v[1], clean);
        else         snprintf(m.text, sizeof(m.text), "[%s] %s", v[0], clean);
        Add(&m);
        return SMS_EV_NEW;
    }
    const bool isBurst = p->type == TYPE_NETB || p->type == TYPE_NETBL;
    if ((p->type == TYPE_NET || isBurst) && !forMe)
        return 0;
    if (isBurst) {   // one answer for the whole burst, after its last part
        if (p->len > 51)
            return 0;
        const bool refused = reject.from[0] && strcmp(from, reject.from) == 0 && !Passed(now, reject.until);
        if (!ack.active || ack.id != p->id || strcmp(ack.to, from) != 0) {
            ack.active = true;
            ack.burst  = true;
            ack.id     = p->id;
            strcpy(ack.to, from);
        }
        ack.reject = refused;
        ack.at = now + (p->type == TYPE_NETBL ? 10 : 150);   // last part lost: answer after 1.5 s
        if (refused) {
            reject.until = now + 6000;
            return SMS_EV_REJECTED;
        }
        NET_OnPart(from, p->text, p->len);
        return SMS_EV_NET;
    }
    if ((p->type != TYPE_MSG && p->type != TYPE_NET) || p->len > 51 || (p->type == TYPE_MSG && p->len > SMS_TEXT_LEN))
        return 0;

    const bool refused = p->type == TYPE_NET && reject.from[0] && strcmp(from, reject.from) == 0 &&
                         !Passed(now, reject.until);
    if (forMe && (gSettings.smsAck || p->type == TYPE_NET)) {   // answer even a double: our first answer may have been lost
        ack.active = true;
        ack.burst  = false;
        ack.reject = refused;
        ack.id     = p->id;
        strcpy(ack.to, from);
        ack.at     = now + 30 + Random() % 10;
    }
    if (refused) {   // cancelled request: say "rejected" and forget the part
        reject.until = now + 6000;   // the gateway may still be sending: keep refusing
        return SMS_EV_REJECTED;
    }
    if (!forMe && !toAll && !gSettings.smsAll)
        return 0;

    for (int i = 0; i < 8; i++)
        if (seen[i].id == p->id && strcmp(seen[i].from, from) == 0)
            return 0;
    strcpy(seen[seenNext].from, from);
    seen[seenNext].id = p->id;
    seenNext = (seenNext + 1) % 8;

    if (p->type == TYPE_NET) {
        NET_OnPart(from, p->text, p->len);
        return SMS_EV_NET;
    }
    PCLINK_OnSms(from, to, p->text, p->len);
    if (noStore)
        return 0;

    Sms_t m;
    memset(&m, 0, sizeof(m));
    m.flags = toAll ? SMS_TO_ALL : forMe ? 0 : SMS_OTHER;
    m.id    = p->id;
    strcpy(m.call, from);
    int n = 0;
    if (m.flags & SMS_OTHER) {   // show who it was for: ">DL1ABC text"
        m.text[n++] = '>';
        for (int i = 0; to[i]; i++) m.text[n++] = to[i];
        m.text[n++] = ' ';
    }
    for (int i = 0; i < p->len && n < SMS_TEXT_LEN; i++) {
        const char c = p->text[i];
        m.text[n++] = (c >= 32 && c < 127) ? c : '?';
    }
    m.text[n] = 0;

    char orig[CALL_LEN + 1];
    const int k = forMe ? SMS_CallPrefix(m.text, '<', ' ', orig) : 0;
    if (k) {   // came over a relay: show who wrote it, keep the relay as "[DK0ZZ] "
        char body[SMS_TEXT_LEN + 1];
        strcpy(body, m.text + k);
        snprintf(m.text, sizeof(m.text), "[%s] %s", from, body);
        strcpy(m.call, orig);
    }
    Add(&m);
    return SMS_EV_NEW;
}

void SMS_SetStore(bool store)
{
    noStore = !store;
}

static uint8_t Tick(uint32_t now, bool busy);

uint8_t SMS_Tick(uint32_t now, bool busy)
{
    uint8_t ev = Tick(now, busy);
    if (doneTag == SMS_TAG_DIGI && (ev & (SMS_EV_DELIVERED | SMS_EV_FAILED | SMS_EV_SENT))) {
        ev &= ~(SMS_EV_DELIVERED | SMS_EV_FAILED | SMS_EV_SENT | SMS_EV_REJECTED | SMS_EV_TX_LOCKED);
        doneTag = SMS_TAG_USER;   // passed on for others: nothing to show here
    }
    if (pagerNew) {
        pagerNew = false;
        ev |= SMS_EV_NEW;
    }
    return ev;
}

static uint8_t Tick(uint32_t now, bool busy)
{
    uint8_t  ev = 0;
    Packet_t p;

    if (MODEM_Poll(p.w, now)) {
        if (p.w[0] == PCLINK_MAGIC) PCLINK_OnPacket(p.w);   // data link frame part
        else                        ev |= Receive(&p, now);
    }
    if (InTail(now))
        busy = false;   // the carrier is the repeater tail of our own exchange

    // 1. answer "received"
    if (ack.active && Passed(now, ack.at)) {
        if (busy) {
            ack.at = now + 20;
        } else {
            memset(&p, 0, sizeof(p));
            p.type = ack.reject ? TYPE_NAK : ack.burst ? TYPE_NETACK : TYPE_ACK;
            p.id   = ack.id;
            Pad(p.to, ack.to);
            Pad(p.from, gSettings.call);
            if (p.type == TYPE_NETACK) {   // which parts we have (of the whole answer)
                const uint32_t m = NET_GotMask();
                p.len = 4;
                p.text[0] = m; p.text[1] = m >> 8; p.text[2] = m >> 16; p.text[3] = m >> 24;
            }
            if (Transmit(&p, 1)) ev |= SMS_EV_TX;
            ack.active = false;
        }
        return ev;
    }

    if (!tx.active)
        return ev;
    Sms_t *m = tx.seq ? Find(tx.seq) : NULL;
    if (tx.seq && !m) {   // deleted while sending
        tx.active = false;
        return ev;
    }

    // 2. send our message
    if (!tx.waitAck && Passed(now, tx.nextAt)) {
        if (busy && !Passed(now, tx.giveUpAt)) {
            tx.nextAt = now + 20 + Random() % 30;   // wait until the channel is free
            return ev;
        }
        int n = 1;
        if (tx.type == TYPE_NETB) {
            n = burst.n;
            for (int i = 0; i < n; i++) {
                memset(&pk[i], 0, sizeof(pk[i]));
                pk[i].type = i + 1 == n ? TYPE_NETBL : TYPE_NETB;
                pk[i].id   = tx.id;
                Pad(pk[i].to, tx.to);
                Pad(pk[i].from, gSettings.call);
                pk[i].len = burst.len[i];
                memcpy(pk[i].text, burst.text[i], burst.len[i]);
            }
        } else {
            memset(&pk[0], 0, sizeof(pk[0]));
            pk[0].type = tx.type;
            pk[0].id   = tx.id;
            Pad(pk[0].to, tx.to);
            Pad(pk[0].from, tx.from[0] ? tx.from : gSettings.call);
            pk[0].len = tx.len;
            memcpy(pk[0].text, tx.text, pk[0].len);
        }

        if (!Transmit(pk, n)) {
            Finish(m, SMS_FAILED);
            return ev | SMS_EV_FAILED | SMS_EV_TX_LOCKED;
        }
        ev |= SMS_EV_TX;
        now = CLOCK_Ticks();   // sending took about a second
        tx.tries++;
        if (strcmp(tx.to, "ALL") == 0) {
            Finish(m, 0);
            return ev | SMS_EV_SENT;
        }
        tx.waitAck  = true;
        tx.ackUntil = now + (MODEM_Mode() == MODEM_DTMF ? 1500 : MODEM_Mode() == MODEM_MFSK ? 600
                             : SMS_Repeater() ? 500 : 300);   // the answer needs its own key-up (DTMF: ~5 s, FSK2: ~2.5 s)
        return ev;
    }

    // 3. no answer
    if (tx.waitAck && Passed(now, tx.ackUntil)) {
        const uint8_t retries = tx.tag != SMS_TAG_USER && gSettings.smsRetry < 3 ? 3 : gSettings.smsRetry;
        if (tx.tries <= retries) {
            tx.waitAck  = false;
            tx.nextAt   = now + 50 + Random() % 100;
            tx.giveUpAt = now + 800;
        } else {
            Finish(m, SMS_FAILED);
            ev |= SMS_EV_FAILED;
        }
    }
    return ev;
}
