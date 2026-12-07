/* Radio logic: one VFO = everything needed to receive and transmit on a frequency. */
#ifndef RADIO_H
#define RADIO_H

#include <stdbool.h>
#include <stdint.h>

enum { OFFSET_OFF = 0, OFFSET_PLUS, OFFSET_MINUS };   // same numbers as in the F4HWN channel memory
enum { POWER_LOW = 0, POWER_MID, POWER_HIGH };
enum { BW_WIDE = 0, BW_NARROW };
enum { MOD_FM = 0, MOD_AM };

typedef struct {
    uint32_t freq;       // RX frequency in 10 Hz units (14550000 = 145.500 MHz)
    uint32_t offset;     // repeater shift in 10 Hz units (760000 = 7.6 MHz)
    uint8_t  dir;        // OFFSET_OFF / OFFSET_PLUS / OFFSET_MINUS
    uint8_t  power;      // POWER_LOW / MID / HIGH
    uint8_t  bw;         // BW_WIDE (25 kHz) / BW_NARROW (12.5 kHz)
    uint8_t  step;       // index into STEPS[]
    uint8_t  ctcss;      // 0 = off, 1..50 = TX tone CTCSS_TONES[ctcss - 1], 51..100 = same tone TX + RX
    uint8_t  mod;        // MOD_FM / MOD_AM
    uint8_t  reverse;    // 1 = listen on the TX frequency and the other way round
    uint8_t  isChannel;  // 0 = free VFO, 1 = memory channel
    uint8_t  channel;    // 0..199 (shown as 1..200)
    char     name[11];   // channel name, empty in VFO mode
} Vfo_t;

#define STEP_COUNT 9
extern const uint16_t STEPS[STEP_COUNT];   // 10 Hz units
extern const uint16_t CTCSS_TONES[50];     // 0.1 Hz units (670 = 67.0 Hz)
#define CTCSS_TONE(c) CTCSS_TONES[((c) - 1u) % 50]   // c = Vfo_t.ctcss, not 0
#define CTCSS_RX(c)   ((c) > 50)                    // squelch opens only with the tone

#define FREQ_MIN    1800000u   // 18 MHz
#define FREQ_MAX  130000000u   // 1300 MHz

uint32_t RADIO_RxFreq(const Vfo_t *v);
uint32_t RADIO_TxFreq(const Vfo_t *v);
bool     RADIO_TxAllowed(const Vfo_t *v);   // amateur bands only, FM only

void RADIO_Init(void);
void RADIO_SetupRx(const Vfo_t *v);
void RADIO_StartTx(const Vfo_t *v, bool tone1750);
void RADIO_StopTx(const Vfo_t *v);
void RADIO_GreenLed(bool on);

typedef struct { uint16_t rssiRaw; int16_t dBm; uint8_t noise, glitch; } RadioSignal_t;
void RADIO_UpdateSquelch(void);              // every 10 ms while receiving
bool RADIO_SquelchOpen(void);                // squelch of the user's level (and CTCSS RX tone)
void RADIO_ToneIrq(uint16_t irq);            // chip interrupts: CTCSS RX tone found / lost
bool RADIO_ChannelBusy(void);                // a real signal is on the channel (not just noise)
const RadioSignal_t *RADIO_Signal(void);
void RADIO_Beep(const Vfo_t *v, uint16_t hz, uint16_t ms);   // tone in the speaker
void RADIO_Roger(uint8_t type);                                // on air, before RADIO_StopTx

// memory channels (same layout as CHIRP / the normal firmware)
bool RADIO_ChannelValid(int ch);
int  RADIO_NextChannel(int from, int dir);   // -1 = no channel stored
bool RADIO_LoadChannel(int ch, Vfo_t *v);
void RADIO_SaveChannel(int ch, const Vfo_t *v);   // with v->name; v NULL = delete the channel

// 1.8: channel kinds by the start of the name: "GW DB0ABC" (gateway DB0ABC), "PKT ...", "APRS", "RPT ..."
int  RADIO_FindKind(const char *kind, int after, char *call);   // next such channel after "after", -1 = none;
                                                                // call = word after the kind (if there is one)
bool RADIO_Visit(int ch, uint16_t hold);   // tune to a channel for a while (ticks), true = switched; ch -1 = only the time
void RADIO_VisitTick(bool idle);           // main loop: back to the old frequency when the time is over and idle
void RADIO_VisitEnd(bool restore);         // stop it now (false = stay where we are)
void RADIO_VisitSwap(void);                // around saving: the user's own frequency is stored, not the visit

uint16_t RADIO_BatteryVoltage(void);   // 10 mV units, 790 = 7.90 V
uint8_t  RADIO_BatteryPercent(uint16_t voltage);

#endif
