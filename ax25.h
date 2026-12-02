/* AX.25 packet radio, 1200 baud AFSK (Bell 202: mark 1200 Hz, space 2200 Hz), both directions.
 * Settings > Internet > TNC Mode = AX.25 V1 / V2. Receiving is experimental (see ax25.c).
 */
#ifndef AX25_H
#define AX25_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint16_t ok, bad;     // frames with good / wrong FCS
    int8_t   variant;     // bit order that works (0..3), -1 = not found yet
    char     call[10];    // sender of the last good frame
} Ax25Stats_t;

// frame = AX.25 as in a KISS data frame (addresses, control, PID, info; no flags, no FCS)
// more: puts the next waiting frame into the same buffer and returns its length (0 = none), so several
// frames go out in one transmission (NULL = just this one). false = TX not allowed here
bool AX25_Send(const uint8_t *frame, int len, uint16_t txDelayMs, uint16_t (*more)(void));

bool AX25_SendTest(void);             // test UI frame to TEST (Settings > System > Data Test)

void AX25_RxReset(void);              // the chip found a new sync (flags)
bool AX25_RxWord(uint16_t w);         // 16 raw bits from the chip; false = only noise, restart
const Ax25Stats_t *AX25_Stats(void);
void AX25_ResetStats(void);

#endif
