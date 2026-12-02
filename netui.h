/* Internet over a gateway: a second radio with this firmware at a PC (PC Link = ON)
 * running tools/k5gate.py. A request is an SMS to the gateway callsign
 * ("WX Berlin", "NEWS", "WIKI Funk", "TIME", "TG text", "MAIL name text", "HELP"),
 * the answer comes back in up to 8 parts of 50 characters (SMS type NET).
 */
#ifndef NETUI_H
#define NETUI_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/keyboard.h"

void NET_OnPart(const char *from, const char *data, int len);   // from the SMS module

void NETUI_Open(void);                      // Internet menu
void NETUI_OpenAnswer(bool backToCaller);   // show the answer; EXIT goes back to the caller
bool NETUI_Key(KEY_Code_t key, uint32_t now);   // false = closed
void NETUI_SmsEvent(uint8_t ev, uint32_t now);  // result of our request
void NETUI_Draw(uint32_t now);
bool NETUI_Typing(void);
bool NETUI_AnswerCame(void);               // Internet screens open: true = handled, false = show a pop-up
void NETUI_PttBlocked(uint32_t now);       // PTT pressed while waiting
bool NETUI_Waiting(void);                  // waiting for an answer: nothing else allowed
uint32_t NET_GotMask(void);               // parts of the current answer we have
bool NETUI_TakeStarted(void);              // a new answer started (once)

#endif
