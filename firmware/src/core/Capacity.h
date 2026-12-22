// Every count in the redesign, in one place (research contract §0, "Capacities"). A literal count in a contract, a loop
// or a file section anywhere else fails review: name it here and use cap::k... . Raising a value is a one-line change;
// each consumer static_asserts that its own storage fits.
#pragma once

namespace cap {

constexpr int kTicksPerStep   = 24;    // C1: musical time inside a step (design decision 9)
constexpr int kStepsPerBeat   = 4;     // 4/4; core/Tick.h derives kTicksPerBeat/kTicksPerBar from these
constexpr int kStepsPerBar    = 16;
// Sound slots: one per lane since the cutover (X04; phase A kept today's seven parts, lane -> sound = Lane.part).
constexpr int kSounds         = 10;
constexpr int kLanes          = 10;    // lanes on home; from the cutover, one sound per lane (the v10 model sizes its sounds by this)
constexpr int kVoices         = 24;    // shared voice pool: as many as a block has time for
constexpr int kLaneVoices     = 16;    // most of them one lane sounds: twice the most VOICES gives it (8), a chord and the last one's tails
constexpr int kSamplerVoices  = 16;    // shared sampler voice pool (the samplers and the audition)
constexpr int kAmpSlots       = 2;     // amp inserts: a part with its amp on takes one while it plays (design: slots with defaults)
constexpr int kSendSlots      = 2;     // send slots A and B (design 12.1): each holds one shared effect (DELAY, REVERB or CHORUS)
constexpr int kColourFades    = 2;     // lanes whose COLOUR fades to moved values at once (2.9 ms each): a hand turns one; past these a card's lanes step
constexpr int kStealFades     = 2;     // per pool: voices taken from another part that fade out (1.5 ms) instead of stopping dead
constexpr int kVoiceBytes     = 1024;  // per-voice engine state, DTCM (PRISM's is 1016)
constexpr int kPatchBytes     = 320;   // compiled patch per lane (CATHODE's Params is 284 today)
constexpr int kWorldSlots     = 2;
constexpr int kWorldBytes     = 128;   // state per world slot
constexpr int kWorldChannels  = 8;
constexpr int kHitsPerChannelPerStep = 4;   // enforced by worlds/WorldHost; sizes the event queue
constexpr int kWorldKnobs     = 4;     // a world's own knobs (L5); CYCLE, MISCHIEF, QUANTIZE are the host's
constexpr int kReadings       = 3;     // world readings a LISTEN can route
constexpr int kListenPoints   = 4;
constexpr int kMaxSteps       = 64;    // per lane, from the sparse step pool (today's app::kMaxSteps = 32 until the cutover)
constexpr int kGrounds        = 16;    // Grounds in a project (v10 model; today's 16 patterns)
constexpr int kGroundSteps    = kLanes * kMaxSteps;   // a Ground's step pool: lane i's steps start at i * kMaxSteps
constexpr int kGroundLocks    = 512;   // a Ground's lock pool, shared by its lanes, sorted by step (design-audit 05 3.2)
constexpr int kLocksPerStep   = 8;     // locks on one step (today's app::kLocksPerStep)
constexpr int kChordSlots     = 8;     // chords in a Ground's progression (design section 14.3); 1 in use is a drone
constexpr int kGroundBars     = 16;    // longest Ground, in bars (its wrap is always a bar line); also the longest world CYCLE
constexpr int kRatchets       = 8;     // most hits a ratchet splits one step into (3 bits of StepCore)
constexpr int kCondCycle      = 8;     // longest A-of-B condition cycle (3 bits each of StepCore's condition)
constexpr int kSoundParams    = 72;    // an engine's own parameters held per sound: Cathode's nine pages of eight, the largest
constexpr int kColourParams   = 16;    // the shared COLOUR stage's parameters held per sound (11 today; DRIFT and later appends fit)
constexpr int kEventQueue     = 256;   // note events in flight
constexpr int kLandings       = 16;    // changes waiting for their step line (core/Landing.h); a power of two
constexpr int kTempEdits      = 32;    // values one TEMP hold can move (app/Temp.h): a knob is one, a 16-bit knob counts once
constexpr int kLearned        = 32;    // controllers that have learned a knob (app/Learned.h): the instrument's, across songs
constexpr int kCardFx         = 3;     // effects on one card (app/Cards.h): the factory deck's most is 2
constexpr int kCardMoves      = 24;    // values one card on the table has moved (a lane or a world slot each): two effects on all ten lanes, and room
constexpr int kPhraseSteps    = 64;    // the longest phrase (design section 15): a lane's worth of steps, kMaxSteps
constexpr int kProjectPhrases = 16;    // phrases a project holds (app/Model.h Project::phrases, F01): what its lanes play, embedded so it plays without the card (528 B each)
constexpr int kOwnPhrases     = 8;     // of those, the most made from the player's own steps (they stay while no lane plays them, so half the table is left to scroll with)
constexpr int kPhraseBank     = 128;   // phrases held in SDRAM to scroll through (app/PhraseBank.h): factory, packs and the card's (66 KB)
constexpr int kPhraseFileBytes = 16384; // the largest .mid file the card's /PHRASES gives a phrase from (read whole, at start-up only)
constexpr int kKitBank        = 16;    // kits held in RAM (app/Kit.h, C07): read from the card at start-up, 2,468 B each (39 KB)
constexpr int kKitAlts        = 4;     // a kit's alternates for one role (design 16.7a: 3 to 4; content/kits/factory.json "alts")
constexpr int kKitAltRows     = 128;   // kit and role pairs the card's /CATHODE/KITS/ALTS.TXT may name (the twelve factory kits use 76; 1.3 KB SDRAM)
constexpr int kHotSet         = 40;    // alternate sounds held ready for the project's kit (app/HotSet.h): ten roles x kKitAlts (216 B each, 8.6 KB SDRAM)
constexpr int kStarters       = 12;    // the deck's Starters (app/Starters.h): a row each on PROJECTS, after DEMO
constexpr int kRowSlots       = 32;    // slots in the song row (app/Model.h Project::row): a Ground and how many times (4 B each)
constexpr int kRowEvents      = 128;   // changes the song row holds, placed in its slots (Project::rowEvents; 10 B each)
constexpr int kSongMoves      = 1024;  // knob moves the song holds (app/SongMoves.h Project::moves; 10 B each): a sweep is two or three
constexpr int kSongKnobs      = 16;    // knobs the song can hold at once (app/SongKnobs.h)
constexpr int kHandSlots      = 10;    // cards in the hand: one per lane key (design L15)
constexpr int kMintedCards    = 8;     // cards of its own a project holds (Project::minted, app/Mint.h): minted from what TEMP held
constexpr int kMintFx         = 6;     // moves one minted card keeps (8 B each): a TEMP hold's first six a card can make
constexpr int kInputEvents    = 32;    // key/knob InputEvents waiting for the main loop (S07's queue)
constexpr int kUndoGestures   = 256;   // presses and turns UNDO can take back (app/Undo.h, design L20); the oldest goes
constexpr int kUndoRing       = 208 * 1024;   // bytes of what they changed: at least a whole project's
constexpr int kUndoName       = 32;    // a gesture's name in UNDONE: @, with its end
constexpr int kHitRing        = 256;   // per lane
constexpr int kViewStateBytes = 512;
constexpr int kRanks          = 4;     // NoteEvent::rank 0..kRanks-1 (design L4)
constexpr int kPageKnobs      = 8;     // knobs on one sound page (8 encoders); C3
constexpr int kBackdrops     = 16;    // world backdrops resident in SDRAM at once (gfx::BackdropShelf): a capacity, not the world count; a pack with more worlds raises it
constexpr int kFacesPerKey    = 3;     // pages behind one sound key (design section 11): a soft ceiling, no storage is sized by it

}  // namespace cap
