#ifndef __MIDI_PORT_H
#define __MIDI_PORT_H

// The two DIN sockets' serial ports at 31250 baud, each on one open-drain pin (half-duplex): in on USART1 (PA9), out on
// USART6 (PC6). midi::start() and midi::startOut() turn each to its direction.
namespace midi {

void setUpPorts();   // once, after the clocks are up

}   // namespace midi

#endif
