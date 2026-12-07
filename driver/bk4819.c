/* BK4819 transceiver chip: the bare minimum to receive FM
 *
 * Register access is bit-banged over 3 GPIO pins (SCN, SCL, SDA on port C).
 * Functions below the IO part are copied unchanged from the UV-K5 open firmware
 * (DualTachyon / egzumer / F4HWN, Apache 2.0), only comments were removed.
 * Not included: DTMF, DCS, FSK, scrambler, VOX ... (see the original firmware).
 */

#include "bsp/dp32g030/gpio.h"
#include "bsp/dp32g030/portcon.h"
#include "driver/bk4819.h"
#include "driver/gpio.h"
#include "driver/system.h"
#include "driver/systick.h"
#include "misc.h"

static uint16_t gpioOutState;

// ---------------------------------------------------------------- register IO
static void WriteU8(uint8_t data)
{
    GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
    for (int i = 0; i < 8; i++, data <<= 1) {
        if (data & 0x80) GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
        else             GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
        SYSTICK_DelayUs(1);
        GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
        GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
    }
}

static void WriteU16(uint16_t data)
{
    GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
    for (int i = 0; i < 16; i++, data <<= 1) {
        if (data & 0x8000) GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
        else               GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
        SYSTICK_DelayUs(1);
        GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
        GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
    }
}

static uint16_t ReadU16(void)
{
    uint16_t value = 0;

    // SDA becomes an input while the chip answers
    PORTCON_PORTC_IE = (PORTCON_PORTC_IE & ~PORTCON_PORTC_IE_C2_MASK) | PORTCON_PORTC_IE_C2_BITS_ENABLE;
    GPIOC->DIR = (GPIOC->DIR & ~GPIO_DIR_2_MASK) | GPIO_DIR_2_BITS_INPUT;
    SYSTICK_DelayUs(1);
    for (int i = 0; i < 16; i++) {
        value = (value << 1) | GPIO_CheckBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
        GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
        GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
        SYSTICK_DelayUs(1);
    }
    PORTCON_PORTC_IE = (PORTCON_PORTC_IE & ~PORTCON_PORTC_IE_C2_MASK) | PORTCON_PORTC_IE_C2_BITS_DISABLE;
    GPIOC->DIR = (GPIOC->DIR & ~GPIO_DIR_2_MASK) | GPIO_DIR_2_BITS_OUTPUT;
    return value;
}

static void Select(void)
{
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCN);
    GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
    SYSTICK_DelayUs(1);
    GPIO_ClearBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCN);
}

static void Deselect(void)
{
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCN);
    SYSTICK_DelayUs(1);
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);
}

uint16_t BK4819_ReadRegister(BK4819_REGISTER_t reg)
{
    Select();
    WriteU8(reg | 0x80);
    const uint16_t value = ReadU16();
    Deselect();
    return value;
}

void BK4819_WriteRegister(BK4819_REGISTER_t reg, uint16_t data)
{
    Select();
    WriteU8(reg);
    SYSTICK_DelayUs(1);
    WriteU16(data);
    SYSTICK_DelayUs(1);
    Deselect();
}

// ---------------------------------------------------------------- chip setup
void BK4819_ToggleGpioOut(BK4819_GPIO_PIN_t pin, bool on)
{
    if (on) gpioOutState |=  (0x40u >> pin);
    else    gpioOutState &= ~(0x40u >> pin);
    BK4819_WriteRegister(BK4819_REG_33, gpioOutState);
}

// ---------------------------------------------------------------- copied functions
static uint16_t scale_freq(const uint16_t freq)
{
    return (((uint32_t)freq * 1353245u) + (1u << 16)) >> 17;   // with rounding
}

void BK4819_Init(void)
{
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCN);
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SCL);
    GPIO_SetBit(&GPIOC->DATA, GPIOC_PIN_BK4819_SDA);

    BK4819_WriteRegister(BK4819_REG_00, 0x8000);
    BK4819_WriteRegister(BK4819_REG_00, 0x0000);

    BK4819_WriteRegister(BK4819_REG_37, 0x1D0F);
    BK4819_WriteRegister(BK4819_REG_36, 0x0022);

    BK4819_InitAGC(false);
    BK4819_SetAGC(true);

    BK4819_WriteRegister(BK4819_REG_19, 0b0001000001000001);   // <15> MIC AGC  1 = disable  0 = enable

    BK4819_WriteRegister(BK4819_REG_7D, 0xE940);

    BK4819_WriteRegister(BK4819_REG_48, //  0xB3A8);     // 1011 00 111010 1000
        (11u << 12) |     // ??? 0..15
        ( 0u << 10) |     // AF Rx Gain-1
        (58u <<  4) |     // AF Rx Gain-2
        ( 8u <<  0));     // AF DAC Gain (after Gain-1 and Gain-2)

    const uint8_t dtmf_coeffs[] = {111, 107, 103, 98, 80, 71, 58, 44, 65, 55, 37, 23, 228, 203, 181, 159};
    for (unsigned int i = 0; i < ARRAY_SIZE(dtmf_coeffs); i++)
        BK4819_WriteRegister(BK4819_REG_09, (i << 12) | dtmf_coeffs[i]);

    BK4819_WriteRegister(BK4819_REG_1F, 0x5454);
    BK4819_WriteRegister(BK4819_REG_3E, 0xA037);

    gpioOutState = 0x9000;

    BK4819_WriteRegister(BK4819_REG_33, 0x9000);
    BK4819_WriteRegister(BK4819_REG_3F, 0);
}

void BK4819_InitAGC(bool amModulation)
{

    BK4819_WriteRegister(BK4819_REG_13, 0x03BE);  // 0x03BE / 000000 11 101 11 110 /  -7dB
    BK4819_WriteRegister(BK4819_REG_12, 0x037B);  // 0x037B / 000000 11 011 11 011 / -24dB
    BK4819_WriteRegister(BK4819_REG_11, 0x027B);  // 0x027B / 000000 10 011 11 011 / -43dB
    BK4819_WriteRegister(BK4819_REG_10, 0x007A);  // 0x007A / 000000 00 011 11 010 / -58dB
    if(amModulation) {
        BK4819_WriteRegister(BK4819_REG_14, 0x0000);
        BK4819_WriteRegister(BK4819_REG_49, (0 << 14) | (50 << 7) | (32 << 0));
    }
    else{
        BK4819_WriteRegister(BK4819_REG_14, 0x0019);  // 0x0019 / 000000 00 000 11 001 / -79dB
        BK4819_WriteRegister(BK4819_REG_49, (0 << 14) | (84 << 7) | (56 << 0)); //0x2A38 / 00 1010100 0111000 / 84, 56
    }

    BK4819_WriteRegister(BK4819_REG_7B, 0x8420);

}

void BK4819_SetAGC(bool enable)
{
    uint16_t regVal = BK4819_ReadRegister(BK4819_REG_7E);
    if(!(regVal & (1 << 15)) == enable)
        return;

    BK4819_WriteRegister(BK4819_REG_7E, (regVal & ~(1 << 15) & ~(0b111 << 12))
        | (!enable << 15)   // 0  AGC fix mode
        | (3u << 12)       // 3  AGC fix index
    );



}

void BK4819_SetFilterBandwidth(const BK4819_FilterBandwidth_t Bandwidth, const bool weak_no_different)
{

    uint16_t val = 0;
    switch (Bandwidth)
    {
        default:
        case BK4819_FILTER_BW_WIDE: // 25kHz
            if (weak_no_different) {
                val = 0x3628; // Old value 0x49a8 < v3.6
            } else {
                val = 0x3428; // Old value 0x45a8 < v3.6
            }
            break;

        case BK4819_FILTER_BW_NARROW:   // 12.5kHz
            if (weak_no_different) {
                val = 0x3648; // Old value 0x4808 < v3.6
            } else {
                val = 0x3448; // Old value 0x4408 < v3.6
            }
            break;

        case BK4819_FILTER_BW_NARROWER: // 6.25kHz
            if (weak_no_different) {
                val = 0x1348; // Old value 0x3658 < v3.6
            } else {
                val = 0x1148; // Old value 0x3658 < v3.6
            }
            break;

        /*
        case BK4819_FILTER_BW_AM:   // 8.33kHz
            if (weak_no_different) {
                val = 0x4858;
            } else {
                val = 0x4458;
            }
            break;
        */
    }

    BK4819_WriteRegister(BK4819_REG_43, val);
}

void BK4819_SetupPowerAmplifier(const uint8_t bias, const uint32_t frequency)
{
    const uint8_t gain   = (frequency < 28000000) ? (1u << 3) | (0u << 0) : (4u << 3) | (2u << 0);
    const uint8_t enable = 1;
    BK4819_WriteRegister(BK4819_REG_36, (bias << 8) | (enable << 7) | (gain << 0));
}

void BK4819_ExitBypass(void)
{
    BK4819_SetAF(BK4819_AF_MUTE);


    uint16_t regVal = BK4819_ReadRegister(BK4819_REG_7E);

    BK4819_WriteRegister(BK4819_REG_7E, (regVal & ~(0b111 << 3))

        | (5u <<  3)       // 5  DC Filter band width for Tx (MIC In)

    );
}

void BK4819_ExitTxMute(void)
{
    BK4819_WriteRegister(BK4819_REG_50, 0x3B20);
}

void BK4819_EnterTxMute(void)
{
    BK4819_WriteRegister(BK4819_REG_50, 0xBB20);
}

void BK4819_TxOn_Beep(void)
{
    BK4819_WriteRegister(BK4819_REG_37, 0x1D0F);
    BK4819_WriteRegister(BK4819_REG_52, 0x028F);
    BK4819_WriteRegister(BK4819_REG_30, 0x0000);
    BK4819_WriteRegister(BK4819_REG_30, 0xC1FE);
}

void BK4819_PrepareTransmit(void)
{
    BK4819_ExitBypass();
    BK4819_ExitTxMute();
    BK4819_TxOn_Beep();
}

void BK4819_SetCTCSSFrequency(uint32_t FreqControlWord)
{

    uint16_t Config;
    if (FreqControlWord == 2625)
    {   // Enables 1050Hz detection mode
        Config = 0x944A;   // 1 0 0 1 0 1 0 0 0 1001010
    }
    else
    {   // Enable TxCTCSS
        Config = 0x904A;   // 1 0 0 1 0 0 0 0 0 1001010
    }
    BK4819_WriteRegister(BK4819_REG_51, Config);

    BK4819_WriteRegister(BK4819_REG_07, BK4819_REG_07_MODE_CTC1 | (((FreqControlWord * 206488u) + 50000u) / 100000u));   // with rounding
}

void BK4819_ExitSubAu(void)
{
    BK4819_WriteRegister(BK4819_REG_51, 0x0000);
}

void BK4819_SetCompander(const unsigned int mode)
{

    const uint16_t r31 = BK4819_ReadRegister(BK4819_REG_31);

    if (mode == 0)
    {   // disable
        BK4819_WriteRegister(BK4819_REG_31, r31 & ~(1u << 3));
        return;
    }

    const uint16_t compress_ratio    = (mode == 1 || mode >= 3) ? 2 : 0;  // 2:1
    const uint16_t compress_0dB      = 86;
    const uint16_t compress_noise_dB = 64;
    BK4819_WriteRegister(BK4819_REG_29, // (BK4819_ReadRegister(BK4819_REG_29) & ~(3u << 14)) | (compress_ratio << 14));
        (compress_ratio    << 14) |
        (compress_0dB      <<  7) |
        (compress_noise_dB <<  0));

    const uint16_t expand_ratio    = (mode >= 2) ? 1 : 0;   // 1:2
    const uint16_t expand_0dB      = 86;
    const uint16_t expand_noise_dB = 56;
    BK4819_WriteRegister(BK4819_REG_28, // (BK4819_ReadRegister(BK4819_REG_28) & ~(3u << 14)) | (expand_ratio << 14));
        (expand_ratio    << 14) |
        (expand_0dB      <<  7) |
        (expand_noise_dB <<  0));

    BK4819_WriteRegister(BK4819_REG_31, r31 | (1u << 3));
}

void BK4819_EnableTXLink(void)
{
    BK4819_WriteRegister(BK4819_REG_30,
        BK4819_REG_30_ENABLE_VCO_CALIB |
        BK4819_REG_30_ENABLE_UNKNOWN   |
        BK4819_REG_30_DISABLE_RX_LINK  |
        BK4819_REG_30_ENABLE_AF_DAC    |
        BK4819_REG_30_ENABLE_DISC_MODE |
        BK4819_REG_30_ENABLE_PLL_VCO   |
        BK4819_REG_30_ENABLE_PA_GAIN   |
        BK4819_REG_30_DISABLE_MIC_ADC  |
        BK4819_REG_30_ENABLE_TX_DSP    |
        BK4819_REG_30_DISABLE_RX_DSP);
}

void BK4819_TransmitTone(bool bLocalLoopback, uint32_t Frequency)
{
    BK4819_EnterTxMute();

    BK4819_WriteRegister(BK4819_REG_70, BK4819_REG_70_MASK_ENABLE_TONE1 | (66u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN));

    BK4819_WriteRegister(BK4819_REG_71, scale_freq(Frequency));

    BK4819_SetAF(bLocalLoopback ? BK4819_AF_BEEP : BK4819_AF_MUTE);

    BK4819_EnableTXLink();

    SYSTEM_DelayMs(50);

    BK4819_ExitTxMute();
}

void BK4819_SetAF(BK4819_AF_Type_t AF)
{
    BK4819_WriteRegister(BK4819_REG_47, (6u << 12) | (AF << 8) | (1u << 6));
}

void BK4819_RX_TurnOn(void)
{
    BK4819_WriteRegister(BK4819_REG_37, 0x1F0F);  // 0001111100001111

    BK4819_WriteRegister(BK4819_REG_30, 0);


    BK4819_WriteRegister(BK4819_REG_30,
        BK4819_REG_30_ENABLE_VCO_CALIB |
        BK4819_REG_30_DISABLE_UNKNOWN |
        BK4819_REG_30_ENABLE_RX_LINK |
        BK4819_REG_30_ENABLE_AF_DAC |
        BK4819_REG_30_ENABLE_DISC_MODE |
        BK4819_REG_30_ENABLE_PLL_VCO |
        BK4819_REG_30_DISABLE_PA_GAIN |
        BK4819_REG_30_DISABLE_MIC_ADC |
        BK4819_REG_30_DISABLE_TX_DSP |
        BK4819_REG_30_ENABLE_RX_DSP );
}

void BK4819_PickRXFilterPathBasedOnFrequency(uint32_t Frequency)
{
    if (Frequency < 28000000)
    {   // VHF
        BK4819_ToggleGpioOut(BK4819_GPIO4_PIN32_VHF_LNA, true);
        BK4819_ToggleGpioOut(BK4819_GPIO3_PIN31_UHF_LNA, false);
    }
    else
    if (Frequency == 0xFFFFFFFF)
    {   // OFF
        BK4819_ToggleGpioOut(BK4819_GPIO4_PIN32_VHF_LNA, false);
        BK4819_ToggleGpioOut(BK4819_GPIO3_PIN31_UHF_LNA, false);
    }
    else
    {   // UHF
        BK4819_ToggleGpioOut(BK4819_GPIO4_PIN32_VHF_LNA, false);
        BK4819_ToggleGpioOut(BK4819_GPIO3_PIN31_UHF_LNA, true);
    }
}

void BK4819_SetFrequency(uint32_t Frequency)
{
    BK4819_WriteRegister(BK4819_REG_38, (Frequency >>  0) & 0xFFFF);
    BK4819_WriteRegister(BK4819_REG_39, (Frequency >> 16) & 0xFFFF);
}

uint16_t BK4819_GetRSSI(void)
{
    return BK4819_ReadRegister(BK4819_REG_67) & 0x01FF;
}

int16_t BK4819_GetRSSI_dBm(void)
{
    return (BK4819_GetRSSI() / 2) - 160;
}

// ------------------------------------------------------------------ tones
// beep in the speaker (open firmware: BK4819_PlayTone)
void BK4819_PlayTone(uint16_t Frequency, bool bTuningGainSwitch)
{
    uint16_t ToneConfig = BK4819_REG_70_ENABLE_TONE1;

    BK4819_EnterTxMute();
    BK4819_SetAF(BK4819_AF_BEEP);

    if (bTuningGainSwitch == 0)
        ToneConfig |= 96u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN;
    else
        ToneConfig |= 28u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN;
    BK4819_WriteRegister(BK4819_REG_70, ToneConfig);

    BK4819_WriteRegister(BK4819_REG_30, 0);
    BK4819_WriteRegister(BK4819_REG_30, BK4819_REG_30_ENABLE_AF_DAC | BK4819_REG_30_ENABLE_DISC_MODE | BK4819_REG_30_ENABLE_TX_DSP);

    BK4819_WriteRegister(BK4819_REG_71, scale_freq(Frequency));
}

void BK4819_TurnsOffTones_TurnsOnRX(void)
{
    BK4819_WriteRegister(BK4819_REG_70, 0);
    BK4819_SetAF(BK4819_AF_MUTE);
    BK4819_ExitTxMute();
    BK4819_WriteRegister(BK4819_REG_30, 0);
    BK4819_WriteRegister(BK4819_REG_30,
        BK4819_REG_30_ENABLE_VCO_CALIB |
        BK4819_REG_30_ENABLE_RX_LINK   |
        BK4819_REG_30_ENABLE_AF_DAC    |
        BK4819_REG_30_ENABLE_DISC_MODE |
        BK4819_REG_30_ENABLE_PLL_VCO   |
        BK4819_REG_30_ENABLE_RX_DSP);
}

// roger beep on air at the end of a transmission (open firmware: BK4819_PlayRogerNormal)
// tone2_Hz = 0: one tone only
void BK4819_SendRoger(uint16_t tone1_Hz, uint16_t tone2_Hz)
{
    BK4819_EnterTxMute();
    BK4819_SetAF(BK4819_AF_MUTE);
    BK4819_WriteRegister(BK4819_REG_70, BK4819_REG_70_ENABLE_TONE1 | (66u << BK4819_REG_70_SHIFT_TONE1_TUNING_GAIN));
    BK4819_EnableTXLink();
    SYSTEM_DelayMs(50);

    BK4819_WriteRegister(BK4819_REG_71, scale_freq(tone1_Hz));
    BK4819_ExitTxMute();
    SYSTEM_DelayMs(tone2_Hz ? 80 : 150);
    BK4819_EnterTxMute();

    if (tone2_Hz) {
        BK4819_WriteRegister(BK4819_REG_71, scale_freq(tone2_Hz));
        BK4819_ExitTxMute();
        SYSTEM_DelayMs(80);
        BK4819_EnterTxMute();
    }

    BK4819_WriteRegister(BK4819_REG_70, 0);
    BK4819_WriteRegister(BK4819_REG_30, 0xC1FE);
}

// ---- VOX, frequency catch and tone scan (from the open firmware driver)
void BK4819_EnableVox(uint16_t VoxEnableThreshold, uint16_t VoxDisableThreshold)
{
    const uint16_t REG_31_Value = BK4819_ReadRegister(BK4819_REG_31);
    BK4819_WriteRegister(BK4819_REG_46, 0xA000 | (VoxEnableThreshold & 0x07FF));
    BK4819_WriteRegister(BK4819_REG_79, 0x1800 | (VoxDisableThreshold & 0x07FF));
    BK4819_WriteRegister(BK4819_REG_7A, 0x289A);   // VOX off delay 640 ms
    BK4819_WriteRegister(BK4819_REG_31, REG_31_Value | (1u << 2));   // VOX on
}
void BK4819_DisableVox(void)
{
    const uint16_t Value = BK4819_ReadRegister(BK4819_REG_31);
    BK4819_WriteRegister(BK4819_REG_31, Value & 0xFFFB);
}
void BK4819_StopScan(void)
{
    BK4819_DisableFrequencyScan();
    BK4819_WriteRegister(BK4819_REG_30, 0);   // chip idle (open firmware: BK4819_Disable)
}
void BK4819_EnableFrequencyScan(void)
{
    BK4819_WriteRegister(BK4819_REG_32, 
        (0u << 14) | (290u << 1) | 1u);   // 0.2 s per measurement, scan on          
}
void BK4819_DisableFrequencyScan(void)
{
    BK4819_WriteRegister(BK4819_REG_32, 
        (0u << 14) | (290u << 1));        // scan off          
}
bool BK4819_GetFrequencyScanResult(uint32_t *pFrequency)
{
    const uint16_t High     = BK4819_ReadRegister(BK4819_REG_0D);
    const bool     Finished = (High & 0x8000) == 0;
    if (Finished)
    {
        const uint16_t Low = BK4819_ReadRegister(BK4819_REG_0E);
        *pFrequency = (uint32_t)((High & 0x7FF) << 16) | Low;
    }
    return Finished;
}
void BK4819_SetScanFrequency(uint32_t Frequency)
{
    BK4819_SetFrequency(Frequency);
    BK4819_WriteRegister(BK4819_REG_51,
        BK4819_REG_51_DISABLE_CxCSS         |
        BK4819_REG_51_GPIO6_PIN2_NORMAL     |
        BK4819_REG_51_TX_CDCSS_POSITIVE     |
        BK4819_REG_51_MODE_CDCSS            |
        BK4819_REG_51_CDCSS_23_BIT          |
        BK4819_REG_51_1050HZ_NO_DETECTION   |
        BK4819_REG_51_AUTO_CDCSS_BW_DISABLE |
        BK4819_REG_51_AUTO_CTCSS_BW_DISABLE);
    BK4819_RX_TurnOn();
}
BK4819_CssScanResult_t BK4819_GetCxCSSScanResult(uint32_t *pCdcssFreq, uint16_t *pCtcssFreq)
{
    uint16_t Low;
    uint16_t High = BK4819_ReadRegister(BK4819_REG_69);
    if ((High & 0x8000) == 0)
    {
        Low         = BK4819_ReadRegister(BK4819_REG_6A);
        *pCdcssFreq = ((High & 0xFFF) << 12) | (Low & 0xFFF);
        return BK4819_CSS_RESULT_CDCSS;
    }
    Low = BK4819_ReadRegister(BK4819_REG_68);
    if ((Low & 0x8000) == 0)
    {
        *pCtcssFreq = ((Low & 0x1FFFu) * 4843) / 10000;
        return BK4819_CSS_RESULT_CTCSS;
    }
    return BK4819_CSS_RESULT_NOT_FOUND;
}
