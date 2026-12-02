/* Typing text with the number keys, like on an old mobile phone:
 * press 2 once = A, twice = B, three times = C, four times = 2.
 * After 1 s (or another key) the letter is fixed.
 *   *  delete the last character
 *   #  switch ABC / abc / 123
 */
#ifndef TEXTIN_H
#define TEXTIN_H

#include <stdbool.h>
#include <stdint.h>

#include "driver/keyboard.h"

enum { TEXT_UPPER = 0, TEXT_LOWER, TEXT_DIGITS };

typedef struct {
    char      *buf;
    uint8_t    max;        // characters without the 0 at the end
    uint8_t    len;
    uint8_t    mode;       // TEXT_UPPER / LOWER / DIGITS
    bool       callsign;   // only A-Z, 0-9 and /, no mode switch
    bool       pending;    // last character may still change
    KEY_Code_t lastKey;
    uint8_t    tap;
    uint32_t   lastAt;
} TextIn_t;

void TEXTIN_Start(TextIn_t *t, char *buf, uint8_t max, bool callsign);
bool TEXTIN_Key(TextIn_t *t, KEY_Code_t key, uint32_t now);   // false = key not used
void TEXTIN_Tick(TextIn_t *t, uint32_t now);                  // fixes the letter after 1 s
const char *TEXTIN_ModeName(const TextIn_t *t);

#endif
