/* Main screen: VFO A | VFO B on top, S-meter and info below */
#ifndef MAINSCREEN_H
#define MAINSCREEN_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int16_t     rssi;        // dBm
    bool        rxOpen;      // squelch open
    bool        txOn;
    bool        tx1750;      // sending the 1750 Hz tone
    uint16_t    txSeconds;
    uint16_t    battery;     // 10 mV units
    const char *entry;       // digits being typed, NULL = none
    const char *message;     // short note in the info line, NULL = none
    uint8_t     unread;      // new SMS
    bool        locked;      // keys locked
    bool        smsBusy;     // an SMS is being sent
    bool        pcLink;      // PC link on (gateway / modem)
    bool        pcOnly;      // k5gate.py runs: only frequency and power can be changed
    bool        fn;          // F pressed: the next key does what is printed on it
    bool        scanning;
    bool        quad;          // 4-VFO scan (A..D)
    bool        vox;
    bool        dw;            // dual watch on (voice or gateway/packet)
    uint8_t     home;          // VFO shown as selected (dual watch: the user's, while the receiver takes turns)
    int16_t     saveCh;        // saving the VFO: target channel 0..199, -1 = not saving
    const char *saveName;      // name being typed, NULL = still choosing the channel
} MainView_t;

void MAIN_Draw(const MainView_t *mv);
void MAIN_FormatFreq(char *out, uint32_t f);   // 43917500 -> "439.175"
void MAIN_DrawBoot(const char *call, const char *version);

#endif
