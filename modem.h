/* Data modem of the BK4819 radio chip: SMS packets of 72 bytes as mallu FSK or DTMF.
 * On the pager frequency it receives POCSAG instead (see pocsag.c), in TNC mode AX.25 (ax25.c).
 */
#ifndef MODEM_H
#define MODEM_H

#include <stdbool.h>
#include <stdint.h>

#define MODEM_PACKET_WORDS 36   // 72 bytes
#define MODEM_DTMF_GAP     25   // ticks (10 ms) of silence that end a DTMF packet

void MODEM_StartRx(void);                       // listen for packets (after every RX setup)
void MODEM_Stop(void);                          // FSK off, normal audio (before voice TX)
bool MODEM_Poll(uint16_t *packet, uint32_t now); // true = a packet arrived (own CRC still to check)
void MODEM_Send(const uint16_t *packet);
// any bytes at 1200 baud, no CRC, no scrambler (POCSAG); the transmitter must already be on
void MODEM_SendRaw(const uint8_t *bytes, int n, bool swap);
// FSK = mallu FSK, the one FSK form of every radio with the mallu firmware: the SMS packet Manchester coded
// (one byte per 16-bit word) at 1200 baud in the chip's raw mode, sync 0xA559 twice. No DC, so it gets
// through the high-pass of other radios' receive audio (the DM-1701 decodes it from there).
// DTMF: goes through any FM repeater. AX25: AFSK 1200 packet radio (ax25.c).
enum { MODEM_FSK, MODEM_POCSAG, MODEM_DTMF, MODEM_AX25 };
void MODEM_SetMode(uint8_t mode);
uint8_t MODEM_Mode(void);
typedef struct { uint8_t sync, pkt; uint16_t word0; } ModemStats_t;   // receive diagnosis
const ModemStats_t *MODEM_Stats(void);
void MODEM_ResetStats(void);
void MODEM_SetExtraIrq(uint16_t mask);          // more chip interrupts to report (REG_3F bits, VOX)
uint16_t MODEM_TakeIrq(void);                    // those that came since the last call
void MODEM_PollIrq(void);                        // read them while transmitting
void MODEM_SetIdle(void (*fn)(void));          // called every ms while a packet goes out
uint16_t MODEM_Crc(const void *data, int len, uint16_t init);   // CRC-16/CCITT, poly 0x1021

#endif
