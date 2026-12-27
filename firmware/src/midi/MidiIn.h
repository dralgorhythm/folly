#ifndef __MIDI_IN_H
#define __MIDI_IN_H

#include "midi/MidiTypes.h"

// MIDI input on USART1 (the DIN socket's opto-isolator, 31250 baud, half-duplex).
// The UART interrupt parses bytes and pushes events; the audio interrupt pops them at each block's start (AudioRenderer::beginBlock).
// One producer, one consumer, no lock.
namespace midi {

struct Stats {
    volatile uint32_t bytes = 0;
    volatile uint32_t messages = 0;   // complete channel messages that passed the filter
    volatile uint32_t errors = 0;     // framing, overrun and noise
};

extern SpscQueue<64> rxQueue;
extern Stats stats;

void setChannel(uint8_t ch1to16OrOmni);   // 0 = omni (default)
void start();                              // listen; once, after setUpPorts()

}  // namespace midi

#endif
