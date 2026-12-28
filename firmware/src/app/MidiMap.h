#ifndef __APP_MIDI_MAP_H
#define __APP_MIDI_MAP_H

#include "app/Model.h"

// In: a lane alone on its channel plays every note, a synth at its pitch, a sample transposed from the lane's trigger
// note. On a shared channel a note plays the lane whose trigger note it is, untransposed. Out is the reverse, but a
// tune still on the drums' default channel goes out on a free one, or it would be one note over and over. SENDS TO and
// AS NOTE (LaneOut) win over all this.
namespace app {

struct Transport;

int lanesOnChannel(const Project& pj, int ch);   // ch 1..16

struct MidiRoute {
    int lane = -1;
    int pitch = 0;   // a synth lane: the MIDI note; a sampler lane: semitones from the sample's pitch
    bool sampler = false;
};
// `ch` 1..16. False: no lane plays that note.
bool routeIn(const Project& pj, int pattern, int ch, int note, MidiRoute& out);

// 1..16, 0 off.
int channelOut(const Project& pj, int lane);
bool leavesDrums(const Project& pj, int lane);   // a tune still on the drums' channel

// `pitch` as MidiRoute::pitch.
int noteOut(const Project& pj, int lane, int pitch, bool sampler);

bool laneSends(const Project& pj, const Transport& tp, int lane);

// AS NOTE's default: 1 + the General MIDI note of this kind of drum, else its trigger note. drumName: null if it has
// none
uint8_t drumOf(const Sound& s);
const char* drumName(int note);

}   // namespace app

#endif
