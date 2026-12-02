/* BK1080 FM broadcast receiver (87.5 - 108 MHz), on the I2C bus at address 0x80.
 * Register values and start-up order from the open firmware (driver/bk1080.c).
 */
#ifndef DRIVER_BK1080_H
#define DRIVER_BK1080_H

#include <stdbool.h>
#include <stdint.h>

#define BK1080_FREQ_MIN  875   // 0.1 MHz units
#define BK1080_FREQ_MAX 1080

void     BK1080_Start(uint16_t freq, uint8_t volume);   // power on and tune; volume 0..15
void     BK1080_Off(void);                              // power down (chip enable high)
void     BK1080_SetFrequency(uint16_t freq);
void     BK1080_SetVolume(uint8_t volume);
void     BK1080_Mute(bool mute);
uint8_t  BK1080_Rssi(void);                             // signal strength, 0..~75

#endif
