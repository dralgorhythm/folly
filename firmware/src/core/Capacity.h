// Every count a project's layout, the clock or a contract is made of. Name a count here, not as a literal; each user static_asserts it fits.
// A capacity few files use goes in core/capacity/, so raising it doesn't rebuild everything.
#pragma once

namespace cap {

constexpr int kTicksPerStep   = 24;    // C1: musical time inside a step
constexpr int kStepsPerBeat   = 4;     // 4/4; core/Tick.h derives kTicksPerBeat/kTicksPerBar from these
constexpr int kStepsPerBar    = 16;
constexpr int kSounds         = 10;    // one per lane
constexpr int kLanes          = 10;    // a sound each
constexpr int kLaneVoices     = 16;    // twice VOICES' top (8), for a chord and the last one's tails
constexpr int kSendSlots      = 2;     // A and B, one shared effect each
constexpr int kVoiceBytes     = 1024;  // per-voice engine state, DTCM (PRISM's is 1016)
constexpr int kPatchBytes     = 320;   // compiled patch per lane
constexpr int kWorldSlots     = 4;     // Worlds a Ground holds (app/WorldSlots.h shares the audio blocks among them)
constexpr int kWorldBytes     = 128;   // state per world slot
constexpr int kWorldChannels  = 8;
constexpr int kHitsPerChannelPerStep = 4;   // enforced by worlds/WorldHost; sizes the event queue
constexpr int kWorldKnobs     = 4;     // a world's own; CYCLE, MISCHIEF and QUANTIZE are the host's
constexpr int kReadings       = 3;     // world readings a LISTEN can route
constexpr int kListenPoints   = 6;
constexpr int kMaxSteps       = 64;    // per lane
constexpr int kGrounds        = 16;
constexpr int kGroundSteps    = kLanes * kMaxSteps;   // lane i's steps start at i * kMaxSteps
constexpr int kGroundLocks    = 512;   // shared by a Ground's lanes, sorted by step
constexpr int kLocksPerStep   = 8;     // locks on one step
constexpr int kChordSlots     = 16;    // chords in a Ground's progression; 1 in use is a drone
constexpr int kPhraseChords   = 8;     // chords a Starter or a Phrase carries, one a bar
constexpr int kChordBeats     = 16;    // the longest chord, in beats: four bars
constexpr int kGroundBars     = 16;    // also the longest world CYCLE
constexpr int kRatchets       = 8;     // 3 bits of StepCore
constexpr int kCondCycle      = 8;     // 3 bits each of StepCore's condition
constexpr int kSoundParams    = 72;    // an engine's own parameters: nine pages of eight, the retired Cathode's
constexpr int kColourParams   = 24;    // COLOUR and the lane's EQ, COMP and SLIDE (an even number, for whole words)
constexpr int kEventQueue     = 256;
constexpr int kLandings       = 16;    // changes waiting for their step line; a power of two
constexpr int kCardFx         = 3;
constexpr int kPhraseSteps    = 64;    // at most kMaxSteps
constexpr int kProjectPhrases = 16;    // held whole so they play without the card (528 B each)
constexpr int kOwnPhrases     = 8;     // of those, the most made from the player's own steps: they stay when no lane plays them, so half is left to scroll with
constexpr int kRowSlots       = 32;    // 4 B each
constexpr int kRowKits        = 8;     // card and own kits one song row names (16 B each; a bit each in SongKitLog::missing)
constexpr int kRowEvents      = 128;   // 10 B each
constexpr int kSongMoves      = 1024;  // 10 B each; a sweep takes two or three
constexpr int kHandSlots      = 10;    // one per lane key
constexpr int kMintedCards    = 8;     // minted from what TEMP held
constexpr int kMintFx         = 6;     // 8 B each
constexpr int kRanks          = 4;     // NoteEvent::rank 0..kRanks-1
constexpr int kPageKnobs      = 8;     // the encoders; C3
constexpr int kFacesPerKey    = 3;     // pages behind one sound key: a soft ceiling, no storage is sized by it

}  // namespace cap
