#ifndef BOARD_H
#define BOARD_H

#include <stdbool.h>
#include <stdint.h>

void BOARD_Init(void);                 // pins, clocks, backlight, display
void BOARD_Backlight(uint16_t level);  // 0 = off ... 1023 = full
void BOARD_Speaker(bool on);           // audio amplifier on/off
void BOARD_Flashlight(bool on);        // LED on top of the radio
bool BOARD_PttPressed(void);           // true while PTT is held
uint16_t BOARD_BatteryRaw(void);       // raw ADC value, see RADIO_BatteryVoltage()

#endif
