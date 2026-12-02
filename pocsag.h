/* POCSAG 1200 receiver (pagers, DAPNET on 439.9875 MHz). The chip's FSK modem finds the
 * sync word and hands over 3 batches (16 codewords each); this decodes them for my RICs.
 * Experimental: BCH errors are not corrected, codewords with bad parity are skipped.
 */
#ifndef POCSAG_H
#define POCSAG_H

#include <stdbool.h>
#include <stdint.h>

void POCSAG_Batch(const uint16_t *words, int n);   // n words from the chip FIFO after the sync word
// Send an alphanumeric page (max POCSAG_TEXT characters) on the active channel. false = TX not allowed
#define POCSAG_TEXT 40
bool POCSAG_Send(uint32_t ric, const char *text);

#endif
