/* Frequency catch ("FC", key 4): finds the frequency of a radio that sends close by
 * (a few metres) and then its CTCSS tone. Same method as the open firmware scanner.
 */
#ifndef FC_H
#define FC_H

#include <stdbool.h>
#include <stdint.h>
#include "driver/keyboard.h"
#include "radio.h"

enum { FC_STAY, FC_CLOSE, FC_TAKE };

void    FC_Open(uint32_t now);
void    FC_Close(void);                          // chip scan off (the caller sets up RX again)
uint8_t FC_Key(KEY_Code_t key, uint32_t now);    // FC_TAKE: FC_Result() goes into the VFO
void    FC_Tick(uint32_t now);
void    FC_Draw(uint32_t now);
void    FC_Result(Vfo_t *v);                     // frequency (on the VFO step) and CTCSS tone

#endif
