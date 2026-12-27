#ifndef __APP_MIDI_MAP_H
#define __APP_MIDI_MAP_H

#include "app/Model.h"

// Which lane a MIDI note is, in and out. A lane has a channel (or none) and a
// trigger note. A lane alone on its channel is played by every note on it: a synth lane at the note's pitch, a sampler lane transposed
// by the note's distance from its trigger note. On a channel several lanes share (drum lanes on 10), a note plays the lane whose trigger
// note it is: a synth lane at its root, a sampler lane untransposed. Going out, a lane's notes are the same rule backwards,
// but for a tune on one of the lanes that start on the drums' channel: a lead there would be one note over and over, so while the lane is still on
// that channel its own notes go out on a free one. A channel the player chose is left as it is. SENDS TO and AS NOTE (LaneOut) win over all of it.
namespace app {

struct Transport;

int lanesOnChannel(const Project& pj, int ch);   // ch 1..16

struct MidiRoute {
    int lane = -1;
    int pitch = 0;      // a synth lane: the MIDI note to play; a sampler lane: semitones from the sample's own pitch
    bool sampler = false;
};
// An incoming note on `ch` (1..16) on the pattern playing: which lane it plays and how. False: no lane is that note.
bool routeIn(const Project& pj, int pattern, int ch, int note, MidiRoute& out);

// The channel a lane sends on, the socket and the MIDI file alike: 1..16, 0 off.
int channelOut(const Project& pj, int lane);
bool leavesDrums(const Project& pj, int lane);   // it is such a tune

// The note a lane sends for what it plays: `pitch` is the MIDI note of a synth lane, or a sampler lane's semitone offset.
int noteOut(const Project& pj, int lane, int pitch, bool sampler);

// Whether what the lane plays goes out of MIDI OUT at all: SENDS, its channel, PLAYS, and that it is heard
bool laneSends(const Project& pj, const Transport& tp, int lane);

// AS NOTE for a lane that has none yet: the note + 1 a drum machine has its kind of drum on; no drum, its trigger note. And what such a machine plays on a note, null: no name
uint8_t drumOf(const Sound& s);
const char* drumName(int note);

}  // namespace app

#endif
