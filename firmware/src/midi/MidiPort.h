#ifndef __MIDI_PORT_H
#define __MIDI_PORT_H

// The two DIN sockets' serial ports, at 31250 baud, each on one open-drain pin (half-duplex): in on USART1 (PA9), out on USART6 (PC6).
// midi::start() and midi::startOut() then turn each to its own direction.
namespace midi {

void setUpPorts();   // once, at start-up, after the clocks

}  // namespace midi

#endif
