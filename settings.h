/* Settings, kept in the EEPROM at 0x1D00 (a block the normal firmware does not use). */
#ifndef SETTINGS_H
#define SETTINGS_H

#include <stdint.h>

#include "radio.h"

#define CALL_LEN 7   // longest callsign, e.g. DO5LC/P

typedef struct {
    Vfo_t    vfo[2];       // A and B
    uint8_t  active;       // 0..3 = A, B, C, D (C and D are kept in their own block)

    // Audio
    uint8_t  squelch;      // 0 = always open, 1..9
    uint8_t  volume;       // 1..10
    uint8_t  mic;          // 1..5
    uint8_t  keyBeep;      // 0 / 1

    // Display
    uint8_t  backlight;    // 1..10
    uint8_t  blTimeout;    // index into BL_TIMEOUT_S
    uint8_t  lightRx;      // light on when a signal comes in
    uint8_t  contrast;     // 1..20, 10 = normal
    uint8_t  invert;       // white on black
    uint8_t  batPercent;   // battery in % instead of volts

    // Radio / Repeater
    uint8_t  burst;        // 1750 Hz: 0 = as long as held, 1..3 = 0.5 / 1 / 2 s
    uint8_t  txLock;       // never transmit
    uint8_t  busyLock;     // no TX while the channel is busy
    uint8_t  roger;        // 0 = off, 1 = beep, 2 = two tones

    // SMS
    char     call[CALL_LEN + 1];   // own callsign, "" = not set
    uint8_t  smsAck;       // answer messages automatically with "received"
    uint8_t  smsRetry;     // 0..3 repeats when no answer comes
    uint8_t  smsDelay;     // index into SMS_DELAY_MS: carrier before the data
    uint8_t  smsAll;       // also show messages for other stations
    uint8_t  smsBeep;      // tone when a message comes in

    // System
    uint8_t  txTimeout;    // index into TX_TIMEOUT_S
    uint8_t  keyLock;      // 0 = only by hand, 1..3 = automatically after 15 / 30 / 60 s
    uint8_t  bootScreen;   // show the own callsign when switching on

    // Snake until 1.7; since 1.8 dual watch gateway + packet (dualMark: the byte was set up by 1.8)
    uint8_t  dual;         // 0 = off, 1..4: gateway VFO A/B/C/D, packet on its partner (A<->B, C<->D)
    uint8_t  dualMark;     // DUAL_MARK, else the bytes still hold Snake values
    uint8_t  dualVoice;    // dual watch for voice: 0 = off, 1 = VFO A + B, 2 = VFO C + D
    uint8_t  unused18;

    // Internet (added in 0.4, the fields above keep their place)
    char     gateway[CALL_LEN + 1];   // callsign of the radio at the PC
    uint8_t  pcLink;       // talk KISS over the programming cable
    char     wxPlace[16];  // last place asked for the weather
    uint8_t  netParts;     // Internet answer: at most this many parts (1..20, 49 characters each)
    uint8_t  rptDelay;     // repeater: key-up time before data, index into RPT_DELAY_MS
    // added in 1.1
    uint8_t  vox;          // VOX on (F+7 / hold 7)
    uint8_t  voxLevel;     // 1..10, 1 = most sensitive (calibration table of the radio)
    // added in 1.2, in the byte that was padding before fmFreq (the block is full)
    uint8_t  unused12;     // AFSK data modes of 1.2, no longer used
    uint16_t fmFreq;       // FM radio, 0.1 MHz units (1000 = 100.0 MHz)
} Settings_t;

extern Settings_t gSettings;

// VFO C and D (1.4), EEPROM 0x0EB0 (welcome text of the original firmware, not used here)
extern Vfo_t gVfoCD[2];
Vfo_t *SETTINGS_Vfo(int i);    // 0..3 = A..D
#define ACTIVE_VFO() SETTINGS_Vfo(gSettings.active)
#define DUAL_MARK  0xD8   // 0xD7: first 1.8 build, only "dual" was set up
#define DUAL_GW()  (gSettings.dual - 1)          // VFO for SMS / Internet gateway (K5 FSK)
#define DUAL_PKT() ((gSettings.dual - 1) ^ 1)    // VFO for packet radio (AX.25)

/* More settings (1.3): the main block is full. Kept at 0x0E40, the FM channel list of the
 * original firmware, which this firmware does not use. */
typedef struct {
    char     ric[2][8];    // POCSAG addresses (RIC) as digits, "" = not used
    uint8_t  pager;        // POCSAG receive on 439.9875 MHz
    uint8_t  pagerVar;     // 0..3: bit 0 = byte order, bit 1 = inverted (the chip's FSK is untested here)
    uint8_t  digi;         // digipeater: pass on SMS that name this radio in their VIA path
    uint8_t  rptData;      // 1.4.1: data on repeater channels, 0 = FSK, 1 = DTMF; 2 = DTMF on every channel; 3 = FSK2
                           // (Manchester FSK on every channel, DM-1701 compatible)
    uint8_t  dtmfSpeed;    // 0 = fast, 1 = normal, 2 = slow
    uint8_t  extVer;       // EXT_VER once the two fields above are set up (were AFSK settings)
    uint8_t  tncMode;      // 1.5: 0 = K5 FSK packets, 1/2 = AX.25 AFSK 1200 (sync polarity V1/V2)
    uint8_t  afskTrim;     // 1.7: AX.25 send speed 0..20 = 1080..1320 baud, 10 = 1200 (not in the checksum)
} Ext_t;
extern Ext_t gExt;
#define PAGER_FREQ 43998750u   // DAPNET
uint32_t SETTINGS_Ric(int i);  // RIC as a number, 0 = not set


extern const uint8_t  BL_TIMEOUT_S[6];   // 0 = always on
extern const uint16_t TX_TIMEOUT_S[5];
extern const uint16_t SMS_DELAY_MS[5];
extern const uint16_t RPT_DELAY_MS[5];
extern const uint8_t  KEYLOCK_S[4];      // 0 = only by hand

void SETTINGS_Load(void);
void SETTINGS_Save(void);      // writes only the parts that changed
void SETTINGS_Defaults(void);  // factory reset (not saved yet)

#endif
