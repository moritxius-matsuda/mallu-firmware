/* SMS screens: menu, inbox, sent, reading, writing */
#ifndef SMSUI_H
#define SMSUI_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/keyboard.h"

void SMSUI_Open(void);          // SMS menu
void SMSUI_OpenNewest(void);
void SMSUI_OpenWrite(void);     // new SMS at once (key 9); EXIT goes back    // read the message that just came in; EXIT goes back
bool SMSUI_Key(KEY_Code_t key, uint32_t now);   // false = SMS screens closed
void SMSUI_Note(const char *text, uint32_t now);
void SMSUI_Draw(uint32_t now);
bool SMSUI_Typing(void);        // the write screen is open (no popups then)

#endif
