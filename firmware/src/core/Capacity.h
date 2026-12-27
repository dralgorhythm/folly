// Every count in the redesign, in one place (research contract §0, "Capacities"). A literal count in a contract, a loop
// or a file section anywhere else fails review: name it here and use cap::k... . Raising a value is a one-line change;
// each consumer static_asserts that its own storage fits.
//
// Here: the counts a project's layout, the clock or a contract is made of, which nearly every file is built on. A capacity that few files
// size themselves by lives in core/capacity/ beside its neighbours (Voices.h, Kits.h, Phrases.h, Undo.h, Screen.h, Hand.h), still as cap::k...,
// so that raising it rebuilds its users and not everything. A new one goes there unless Model.h, Tick.h or a contract header needs it.
#pragma once

namespace cap {

constexpr int kTicksPerStep   = 24;    // C1: musical time inside a step (design decision 9)
constexpr int kStepsPerBeat   = 4;     // 4/4; core/Tick.h derives kTicksPerBeat/kTicksPerBar from these
constexpr int kStepsPerBar    = 16;
// Sound slots: one per lane since the cutover (X04; phase A kept today's seven parts, lane -> sound = Lane.part).
constexpr int kSounds         = 10;
constexpr int kLanes          = 10;    // lanes on home; from the cutover, one sound per lane (the v10 model sizes its sounds by this)
constexpr int kLaneVoices     = 16;    // most of them one lane sounds: twice the most VOICES gives it (8), a chord and the last one's tails
constexpr int kSendSlots      = 2;     // send slots A and B (design 12.1): each holds one shared effect (DELAY, REVERB or CHORUS)
constexpr int kVoiceBytes     = 1024;  // per-voice engine state, DTCM (PRISM's is 1016)
constexpr int kPatchBytes     = 320;   // compiled patch per lane (CATHODE's Params is 284 today)
#ifdef DBOY_FOUR_WORLDS
constexpr int kWorldSlots     = 4;     // (staged: docs/board_checks/four-worlds.md)
#else
constexpr int kWorldSlots     = 2;
#endif
constexpr int kWorldBytes     = 128;   // state per world slot
constexpr int kWorldChannels  = 8;
constexpr int kHitsPerChannelPerStep = 4;   // enforced by worlds/WorldHost; sizes the event queue
constexpr int kWorldKnobs     = 4;     // a world's own knobs (L5); CYCLE, MISCHIEF, QUANTIZE are the host's
constexpr int kReadings       = 3;     // world readings a LISTEN can route
constexpr int kListenPoints   = 6;
constexpr int kMaxSteps       = 64;    // per lane, from the sparse step pool (today's app::kMaxSteps = 32 until the cutover)
constexpr int kGrounds        = 16;    // Grounds in a project (v10 model; today's 16 patterns)
constexpr int kGroundSteps    = kLanes * kMaxSteps;   // a Ground's step pool: lane i's steps start at i * kMaxSteps
constexpr int kGroundLocks    = 512;   // a Ground's lock pool, shared by its lanes, sorted by step (design-audit 05 3.2)
constexpr int kLocksPerStep   = 8;     // locks on one step (today's app::kLocksPerStep)
constexpr int kChordSlots     = 16;    // chords in a Ground's progression (design section 14.3); 1 in use is a drone
constexpr int kPhraseChords   = 8;     // chords a Starter or a Phrase carries, one a bar (and a MIDI file read as one)
constexpr int kChordBeats     = 16;    // the longest chord, in beats: four bars
constexpr int kGroundBars     = 16;    // longest Ground, in bars (its wrap is always a bar line); also the longest world CYCLE
constexpr int kRatchets       = 8;     // most hits a ratchet splits one step into (3 bits of StepCore)
constexpr int kCondCycle      = 8;     // longest A-of-B condition cycle (3 bits each of StepCore's condition)
constexpr int kSoundParams    = 72;    // an engine's own parameters held per sound: Cathode's nine pages of eight, the largest
constexpr int kColourParams   = 24;    // the shared COLOUR stage's parameters held per sound, and its lane's LOW, MID, HIGH, COMP, SLIDE and the rest of its EQ (24 today; an even number, for whole words)
constexpr int kEventQueue     = 256;   // note events in flight
constexpr int kLandings       = 16;    // changes waiting for their step line (core/Landing.h); a power of two
constexpr int kCardFx         = 3;     // effects on one card (app/Cards.h): the factory deck's most is 2
constexpr int kPhraseSteps    = 64;    // the longest phrase (design section 15): a lane's worth of steps, kMaxSteps
constexpr int kProjectPhrases = 16;    // phrases a project holds (app/Model.h Project::phrases, F01): what its lanes play, embedded so it plays without the card (528 B each)
constexpr int kOwnPhrases     = 8;     // of those, the most made from the player's own steps (they stay while no lane plays them, so half the table is left to scroll with)
constexpr int kRowSlots       = 32;    // slots in the song row (app/Model.h Project::row): a Ground and how many times (4 B each)
constexpr int kRowKits        = 8;     // kits of the card's and the player's own one song row names (Project::rowKits, 16 B each; a bit each in SongKitLog::missing)
constexpr int kRowEvents      = 128;   // changes the song row holds, placed in its slots (Project::rowEvents; 10 B each)
constexpr int kSongMoves      = 1024;  // knob moves the song holds (app/SongMoves.h Project::moves; 10 B each): a sweep is two or three
constexpr int kHandSlots      = 10;    // cards in the hand: one per lane key (design L15)
constexpr int kMintedCards    = 8;     // cards of its own a project holds (Project::minted, app/Mint.h): minted from what TEMP held
constexpr int kMintFx         = 6;     // moves one minted card keeps (8 B each): a TEMP hold's first six a card can make
constexpr int kRanks          = 4;     // NoteEvent::rank 0..kRanks-1 (design L4)
constexpr int kPageKnobs      = 8;     // knobs on one sound page (8 encoders); C3
constexpr int kFacesPerKey    = 3;     // pages behind one sound key (design section 11): a soft ceiling, no storage is sized by it

}  // namespace cap
