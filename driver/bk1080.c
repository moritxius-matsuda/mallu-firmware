/* BK1080 FM broadcast receiver. Register table and start-up from the open firmware. */
#include "bsp/dp32g030/gpio.h"
#include "driver/bk1080.h"
#include "driver/gpio.h"
#include "driver/i2c.h"
#include "driver/system.h"

#define REG_02_POWER   0x02
#define REG_03_CHANNEL 0x03
#define REG_05_CONFIG2 0x05
#define REG_10_STATUS  0x0A   // RSSI in bits 7:0 (open firmware: BK1080_REG_10)
#define REG_25         0x19

static const uint16_t TABLE[] = {
    0x0008, 0x1080, 0x0201, 0x0000, 0x40C0, 0x0A1F, 0x002E, 0x02FF,
    0x5B11, 0x0000, 0x411E, 0x0000, 0xCE00, 0x0000, 0x0000, 0x1000,
    0x3197, 0x0000, 0x13FF, 0x9852, 0x0000, 0x0000, 0x0008, 0x0000,
    0x51E1, 0xA8BC, 0x2645, 0x00E4, 0x1CD8, 0x3A50, 0xEAE0, 0x3000,
    0x0200, 0x0000,
};

static bool    initDone;
static uint8_t vol = 15;

static uint16_t Read(uint8_t reg)
{
    uint8_t v[2];
    I2C_Start();
    I2C_Write(0x80);
    I2C_Write((reg << 1) | I2C_READ);
    I2C_ReadBuffer(v, sizeof(v));
    I2C_Stop();
    return (v[0] << 8) | v[1];
}

static void Write(uint8_t reg, uint16_t value)
{
    const uint8_t v[2] = { value >> 8, value & 0xFF };
    I2C_Start();
    I2C_Write(0x80);
    I2C_Write((reg << 1) | I2C_WRITE);
    I2C_WriteBuffer(v, sizeof(v));
    I2C_Stop();
}

void BK1080_Start(uint16_t freq, uint8_t volume)
{
    GPIO_ClearBit(&GPIOB->DATA, GPIOB_PIN_BK1080);   // chip enable (low = on)
    if (!initDone) {
        for (unsigned i = 0; i < sizeof(TABLE) / sizeof(TABLE[0]); i++)
            Write(i, TABLE[i]);
        SYSTEM_DelayMs(250);
        Write(REG_25, 0xA83C);
        Write(REG_25, 0xA8BC);
        SYSTEM_DelayMs(60);
        initDone = true;
    } else {
        Write(REG_02_POWER, 0x0201);
    }
    BK1080_SetVolume(volume);
    BK1080_SetFrequency(freq);
}

void BK1080_Off(void)
{
    Write(REG_02_POWER, 0x0241);   // power down
    GPIO_SetBit(&GPIOB->DATA, GPIOB_PIN_BK1080);
}

void BK1080_SetVolume(uint8_t volume)
{
    vol = volume > 15 ? 15 : volume;
    Write(REG_05_CONFIG2, 0x0A10 | vol);   // band 0 (87.5 - 108 MHz), 100 kHz spacing
}

void BK1080_SetFrequency(uint16_t freq)
{
    const uint16_t ch = freq - BK1080_FREQ_MIN;
    Write(REG_03_CHANNEL, ch);
    SYSTEM_DelayMs(10);
    Write(REG_03_CHANNEL, ch | 0x8000);   // tune
}

void BK1080_Mute(bool mute)
{
    Write(REG_02_POWER, mute ? 0x4201 : 0x0201);
}

uint8_t BK1080_Rssi(void)
{
    return Read(REG_10_STATUS) & 0xFF;
}
