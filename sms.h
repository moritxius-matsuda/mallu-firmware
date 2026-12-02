/* SMS between radios running this firmware.
 *
 * One message = one FSK packet (72 bytes, about 0.6 s on air):
 *   to (7), from (7), text (max 49 characters), own CRC on top of the chip CRC.
 * The receiver answers with a short "received" packet (ACK) when the message
 * was for its callsign. No answer -> the sender repeats (Settings > SMS > Retries).
 * "ALL" as receiver = a message for everybody, without ACK.
 *
 * Up to 20 messages are kept while the radio is on, the newest 6 also in the
 * EEPROM (0x1C00..0x1CFF and 0x1D80..0x1DFF).
 */
#ifndef SMS_H
#define SMS_H

#include <stdbool.h>
#include <stdint.h>

#define SMS_TEXT_LEN 49
#define SMS_MAX      20

enum {
    SMS_OUT     = 1,    // sent by me
    SMS_READ    = 2,
    SMS_ACKED   = 4,    // receiver confirmed
    SMS_FAILED  = 8,    // no confirmation after all repeats, or TX not allowed
    SMS_TO_ALL  = 16,
    SMS_SENDING = 32,
    SMS_OTHER   = 64,   // heard, but meant for another station
};

typedef struct {
    uint8_t  mark;       // 0x5A = slot in use
    uint8_t  flags;
    uint8_t  id;
    uint8_t  sum;
    uint16_t seq;        // bigger = newer
    char     call[8];    // the other station ("ALL" for messages to everybody)
    char     text[SMS_TEXT_LEN + 1];
} Sms_t;

// events returned by SMS_Tick
enum {
    SMS_EV_NEW       = 1,    // a message came in (SMS_Get(0))
    SMS_EV_DELIVERED = 2,
    SMS_EV_FAILED    = 4,
    SMS_EV_SENT      = 8,    // message to ALL sent
    SMS_EV_TX        = 16,   // the radio was transmitting
    SMS_EV_TX_LOCKED = 32,   // not sent: TX not allowed on this frequency
    SMS_EV_NET       = 64,   // part of an Internet answer came in
    SMS_EV_REJECTED  = 128,  // FAILED: the receiver rejected it / we rejected an answer part
};

// who started the packet that just finished (SMS_DoneTag after DELIVERED / FAILED / SENT)
enum { SMS_TAG_USER = 0, SMS_TAG_NET, SMS_TAG_PC, SMS_TAG_DIGI };

void   SMS_Init(void);
int    SMS_Count(void);
Sms_t *SMS_Get(int i);       // 0 = newest
int    SMS_Unread(void);
void   SMS_MarkRead(Sms_t *m);
void   SMS_Delete(Sms_t *m);
void   SMS_DeleteAll(void);
bool   SMS_Send(const char *to, const char *text, uint32_t now);
/* SMS over a relay (a gateway with PC Link, k5gate.py):
 *   to the relay:      ">DL1ABC text"   (final receiver)
 *   relay -> receiver: "<DO5LC text"    (who wrote it), kept here as "[DK0ZZ] text"
 * SMS_CallPrefix: length of "<open>CALL<close> " at the start of s, 0 = none (close ' ' = none) */
#define SMS_VIA_LEN (SMS_TEXT_LEN - 9)   // text over a relay: room for the call in front
int    SMS_CallPrefix(const char *s, char open, char close, char *call);
/* SMS over up to two digipeaters (radios with this firmware and Settings > SMS > Digi on):
 *   me -> VIA1 -> VIA2 -> receiver, every hop confirmed on its own.
 *   Kept as "[VIA1,VIA2] text". Text max SMS_PATH_LEN(n vias). */
#define SMS_PATH_LEN(n) ((n) == 2 ? 31 : 36)
bool   SMS_SendPath(const char *to, const char *v1, const char *v2, const char *text, uint32_t now);
void   SMS_AddPager(uint32_t ric, const char *text);   // POCSAG message for one of my RICs
bool   SMS_IsRic(const char *to);                        // only digits: a pager address
bool   SMS_SendPage(const char *ric, const char *text);  // POCSAG page now (blocks ~2 s), kept in SENT
bool   SMS_SendTagged(const char *to, const char *text, uint32_t now, uint8_t tag);
bool   SMS_SendNet(const char *to, const char *data, int len, uint32_t now, uint8_t tag);   // not kept
bool   SMS_Sending(void);
bool   SMS_SendBurst(const char *to, int n, const char (*data)[51], const uint8_t *len, uint32_t now, uint8_t tag);
uint32_t SMS_AckMask(void);         // parts the receiver has, after a burst was DELIVERED
bool   SMS_Repeater(void);          // the active channel has an offset
uint16_t SMS_TxDelayMs(void);       // key-up time before data
void   SMS_Aired(void);             // something was just sent (repeater tail starts)
void   SMS_SetStore(bool store);    // false: received/sent messages are not kept (PC link mode)
void   SMS_RejectNet(const char *from, uint32_t now);   // refuse Internet answers from this station
void   SMS_AcceptNet(void);                             // accept them again (new request)
void   SMS_CancelTagged(uint8_t tag);                   // stop sending a request
uint8_t SMS_DoneTag(void);
uint8_t SMS_Tick(uint32_t now, bool channelBusy);
// data link test: a packet with known content; the receiver counts wrong bits
typedef struct { uint8_t n, ok, err, first, crc; } SmsTest_t;   // crc: the last test packet's CRC was right   // test packets, packets with good CRC, bit errors and first bad byte of the last test
bool SMS_SendTest(void);
const SmsTest_t *SMS_Test(void);

#endif
