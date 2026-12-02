/* FM broadcast radio (key 0): BK1080 chip, 87.5 - 108 MHz.
 * A signal on the amateur channel has priority: the radio is muted while the squelch is open.
 */
#ifndef FMRADIO_H
#define FMRADIO_H

#include <stdbool.h>
#include <stdint.h>
#include "driver/keyboard.h"

void FM_Open(void);
void FM_Close(void);                         // BK1080 off, normal receive again
bool FM_On(void);
bool FM_Key(KEY_Code_t key, uint32_t now);   // false = closed
void FM_Draw(uint32_t now);
void FM_Squelch(bool open);                  // amateur signal: FM pauses
void FM_Refresh(void);
void FM_Seek(int dir, uint32_t now);           // search the next station
void FM_Tick(uint32_t now);                     // every 10 ms while open                       // speaker / audio path back after a beep or packet

#endif
