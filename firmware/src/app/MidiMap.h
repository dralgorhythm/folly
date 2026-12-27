#ifndef __APP_MIDI_MAP_H
#define __APP_MIDI_MAP_H

#include "app/Model.h"

// A lane alone on its channel is played by every note on it: a synth lane at the note's pitch, a sampler lane
// transposed from its trigger note. On a shared channel a note plays the lane whose trigger note it is, a synth lane at
// its root, a sampler lane untransposed. Out is the same backwards, but a tune on a lane still on the drums' default
// channel goes out on a free one, or it would be one note over and over. SENDS TO and AS NOTE (LaneOut) win over all of
// it.
namespace app {

struct Transport;

int lanesOnChannel(const Project& pj, int ch);   // ch 1..16

struct MidiRoute {
    int lane = -1;
    int pitch = 0;   // a synth lane: the MIDI note; a sampler lane: semitones from the sample's own pitch
    bool sampler = false;
};
// `ch` 1..16. False: no lane is that note.
bool routeIn(const Project& pj, int pattern, int ch, int note, MidiRoute& out);

// 1..16, 0 off.
int channelOut(const Project& pj, int lane);
bool leavesDrums(const Project& pj, int lane);   // a tune still on the drums' channel

// `pitch`: a synth lane's MIDI note, or a sampler lane's semitone offset.
int noteOut(const Project& pj, int lane, int pitch, bool sampler);

bool laneSends(const Project& pj, const Transport& tp, int lane);

// AS NOTE's default: the note + 1 a drum machine has this kind of drum on; no drum, its trigger note. drumName: null:
// no name
uint8_t drumOf(const Sound& s);
const char* drumName(int note);

}   // namespace app

#endif
