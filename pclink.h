/* PC link: KISS over the programming cable (38400 Bd), only when Settings > Internet > PC Link = ON
 *
 * KISS command 0 (data frame):  PC modem. Each frame (max 512 bytes) goes over the air in
 *     parts of 64 bytes, in the packet format of the data link firmware, so a radio with
 *     that firmware can be the other end. Frames that come in go to the PC the same way.
 *
 * KISS command 6 (SetHardware):  gateway functions, first byte says what:
 *   PC -> radio   'S' to[7] text          send an SMS (from my callsign)
 *                 'N' to[7] part text     send one part of an Internet answer
 *                 'I'                     ask for callsign and version
 *   radio -> PC   'M' from[7] to[7] text  an SMS came in
 *                 'D' result              'A' delivered, 'S' sent to ALL, 'F' no answer,
 *                                         'L' TX not allowed, 'B' busy / not possible
 *                 'I' call[7] version
 * Callsigns are padded with spaces to 7 characters.
 */
#ifndef PCLINK_H
#define PCLINK_H

#include <stdbool.h>
#include <stdint.h>

#define PCLINK_MAGIC 0x4B44   // "DK", data link packets

void PCLINK_Init(void);
void PCLINK_Poll(void);                                   // UART in and out, every loop
bool PCLINK_Tick(uint32_t now, bool channelBusy);         // true = the radio was transmitting
void PCLINK_OnPacket(const uint16_t *w);                  // data link packet from the air
void PCLINK_OnAx25(uint8_t *frame, int len);              // AX.25 frame (no FCS) from the air, may be changed
void PCLINK_OnSms(const char *from, const char *to, const char *text, int len);
bool PCLINK_PcOnly(uint32_t now);   // the gateway program runs: radio is locked down
void PCLINK_SmsDone(uint8_t smsEvents);                   // result of a PC-started SMS
bool PCLINK_TxPending(void);                              // data frames wait to go out
bool PCLINK_Active(void);                                 // PC has talked to us lately

#endif
