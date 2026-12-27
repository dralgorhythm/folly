#ifndef __MIDI_OUT_H
#define __MIDI_OUT_H

#include <stdint.h>

// MIDI output on USART6 (the DIN out socket, 31250 baud, transmitter only).
// The audio interrupt queues whole messages; the USART6 interrupt sends them a byte at a time from a ring (midi/MidiOutRing.h). No lock.
// A 3-byte note takes ~1 ms. When the socket can't keep up, note-ons are dropped (and counted) but their note-offs always fit.
namespace midi {

struct OutStats {
    volatile uint32_t bytes = 0;
};
extern OutStats outStats;

void startOut();                                    // the transmitter on; once, after the HAL is up and before the audio starts
bool send(const uint8_t* bytes, int n);   // whole 3-byte channel messages, all or none (audio interrupt)

// With the audio rendered ahead (DBOY_AUDIO_AHEAD) a block's messages wait for the block: after holdOut(), send() only queues, outMark() says how far the
// queue reaches after a block, and releaseOut() lets it go up to there.
void holdOut();
uint32_t outMark();
void releaseOut(uint32_t mark);

}  // namespace midi

#endif
