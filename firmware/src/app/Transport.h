#ifndef __APP_TRANSPORT_H
#define __APP_TRANSPORT_H

#include <stdint.h>

#include <atomic>

#include "app/Wires.h"
#include "app/Model.h"   // kLanes
#include "app/Cards.h"
#include "app/Kit.h"
#include "app/SongKnobs.h"
#include "app/SongSwap.h"
#include "app/Temp.h"
#include "core/Cold.h"
#include "core/Landing.h"

namespace app {

// A lane key played: the main loop posts it with the audio block and sample its press was stamped in; the sequencer
// plays it in the audio interrupt at that sample, so taps keep their spacing however late the main loop reads them.
constexpr int8_t kLiveBase = -128;   // LiveHit::notch, RecHit::note: the lane's BASE (a HOME tap)
constexpr int8_t kLiveLost = -127;   // RecHit::note: heard, and no step of the lane can hold it
struct LiveHit {
    uint8_t lane, vel;
    uint16_t frame;
    uint32_t block;
    uint8_t rec;   // REC is on: the sequencer must also say where in the Ground it fell (RecHit)
    int8_t notch = kLiveBase;   // notches over BASE (KEY: scale degrees, CHORD: chord tones)
    static constexpr uint8_t kNoKey = 0xff;
    uint8_t key = kNoKey;   // the lane key held for it: it sounds until that is up (kNoKey: a step)
    bool up = false;   // that key is up
    bool exact = false;   // KEYS (app/PlayKeys.h): `notch` is semitones over the key note
    uint8_t lit = 0;   // KEYS' lit notes (app/PlayKeys.h Lit)
    enum : uint8_t { kLights = 1, kGoesOut, kAllOut };
    // `lane`: no hit, the chord the hits after it sound in while stopped; `notch` = degree | core::kChordTapBorrow
    static constexpr uint8_t kChord = 0xef;
    // `lane` from here on: `key` is a World's own (HANDS), the one in slot lane - kHands
    static constexpr uint8_t kHands = 0xf0;
};
// Where a recorded tap fell, for the main loop to write.
struct RecHit {
    uint8_t lane, vel;
    int8_t micro;   // ticks from the step's start
    uint16_t place;   // steps from the Ground's start (the lane's step is place % its length)
    // as a step stores one (app/Lens.h Spelt), with `marks` and `home`; `marks` 0, which no stored note has: kLiveBase
    // or kLiveLost
    int8_t note = kLiveBase;
    // not 0: the key is up, and this is how long the note at `place` was held (StepCore::gate); nothing else is said
    uint8_t gate = 0;
    uint8_t ground = 0;   // the Ground it was played over
    // the lane key held for it, or just gone up; from kLanes on, the MIDI key held on lane `key` - kLanes
    uint8_t key = LiveHit::kNoKey;
    uint8_t marks = 0, home = 0;
};
// What became of a change the hand made with REC on while the song plays (core::kLandRec): where it landed, and what
// was there before. One for each, in the order they landed. e.slot: kNotInSong when the song keeps none.
struct TakeHit {
    static constexpr uint8_t kNotInSong = 0xff;
    RowEvent e;
    uint8_t round;   // Transport::songRound when it landed
    // CardLand, CardLift: the lane the card before was played with; MuteSet: 1, the mute before was the song's
    uint8_t wasSel;
    uint16_t was;   // MuteSet: the lane's mute; CardLand, CardLift: the card on that place (kNoCard: none); else 0
    uint32_t landed;   // Transport::landed with this one counted: its gesture of UNDO's. 0: in none
};
// The song the hand makes by playing: PLAY with REC on over an empty song page. Each Ground played is a slot, as many
// times over as it went round. Not in the project until the take ends (app/Take.h). The main loop starts it before PLAY
// and ends it with the audio held; between, the interrupt writes it.
struct SongDraft {
    volatile uint8_t on = 0;
    volatile uint8_t n = 0;   // with `on` gone, a draft that waits to be written
    volatile uint8_t full = 0;   // it ended because the song has no more slots
    volatile uint16_t at = 0;   // steps into this time round of the last slot (the interrupt's)
    RowSlot slots[cap::kRowSlots] = {};
    uint16_t cards[kTableSlots][2] = {};   // the table at PLAY: on each place the card, and the one it covers
    uint8_t cardSel[kTableSlots][2] = {};   // the lane each was played with
};
// One producer, one consumer (the main loop and the audio interrupt, either way round). A full ring refuses and counts
// the tap as dropped.
template <class T>
class TapRing {
    static constexpr uint32_t N = 16;
    static_assert((N & (N - 1)) == 0, "a power of two");

   public:
    bool push(const T& h) {
        const uint32_t i = head_.load(std::memory_order_relaxed);
        if (i - tail_.load(std::memory_order_acquire) == N) {
            dropped_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        buf_[i & (N - 1)] = h;
        head_.store(i + 1, std::memory_order_release);
        return true;
    }
    bool pop(T& h) {
        const uint32_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        h = buf_[t & (N - 1)];
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }
    // the consumer's
    bool waiting() const { return head_.load(std::memory_order_relaxed) != tail_.load(std::memory_order_relaxed); }
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

   private:
    T buf_[N] = {};
    std::atomic<uint32_t> head_{0}, tail_{0}, dropped_{0};
};

enum ChordFlag : uint8_t { kChordBorrow = 1, kChordWandered = 2 };   // Transport::chordFlags

// The song was changed under a run (a Round dealt, or its UNDO): what the next bar line starts. Until then what plays
// plays on, without the old song's changes.
enum class RowNext : uint8_t { None, Song, Loop };

struct Transport {
    volatile uint8_t playing = 0;
    volatile uint8_t songPlaying = 0;
    volatile uint8_t pat = 0;
    volatile int8_t nextPat = -1;   // queued: switches at the end of the current pattern
    // the break: the lanes a hand has sent out, a bit each (app/UiBand.cpp). The main loop's
    volatile uint16_t breakWant = 0;
    volatile uint16_t breakOut = 0;   // ... and who is out, from the last bar line on. The audio interrupt's
    volatile uint8_t fill = 0;   // FILL held, for the screen's preview. The sequencer acts on fillLanded
    volatile uint8_t songIdx = 0;
    // what the steps come from: 0 inside, 1 a MIDI clock, 2 the SYNC socket's pulses. Stopped: what PLAY would follow.
    // The interrupt's
    volatile uint8_t clockExt = 0;
    volatile uint8_t mayBeLed = 0;   // a START from outside may come at any moment
    // the next step's tempo while the Ground's slides to its own, 0: it is there. The interrupt's
    volatile uint16_t slideBpm = 0;
    volatile uint16_t extBpm = 0;   // the outside clock's tempo as heard (tempoHeard); 0: none yet. The interrupt's
    volatile uint16_t extSteps = 0;   // steps the clock has given and the sequencer has not played
    volatile int8_t startRow = -1;   // the SONG screen is open: a START from outside plays from this row. The UI's
    volatile uint8_t playRow = 0, repLeft = 0;
    volatile int8_t jumpTo = -1;
    // the main loop asks, audio held, as it writes the row; the sequencer clears it
    volatile RowNext rowNext = RowNext::None;
    volatile uint8_t rowNextAt = 0;   // from which slot, or on which Ground
    volatile uint16_t pstep = 0;   // step within the pattern
    volatile int32_t gstep = -1;   // steps since PLAY
    volatile int16_t shownStep = -1;   // the step sounding now (the playhead)
    // which pass of its Ground, 0 or 1 by turns (a lane at half time takes two, stepSounding)
    volatile uint8_t shownPass = 0;
    // what the lanes that ride a slot's world were asked on the line shown (Model.h rideAsked), a byte a slot. The
    // audio interrupt's
    volatile uint32_t rideAway = 0;
    // What each world slot runs, as runsWorld() says it; another World chosen, until the bar line. The audio
    // interrupt's
    volatile uint32_t worldRuns[cap::kWorldSlots] = {};
    // 0: nothing yet
    static constexpr uint32_t runsWorld(int ground, core::UnitId type) { return (uint32_t)(ground + 1) << 16 | type; }
    // Which World plays each lane now (Model.h seatOf). It changes on a bar line: LaneHead::over is what was asked, and
    // where the two differ it waits (seatWaits). The audio interrupt's
    volatile uint8_t seat[kLanes] = {};
    // kSeatsSet: what the coming bar line brings is settled, a bit a lane that changes there; what is asked from then
    // on waits for the line after
    volatile uint16_t seatsSet = 0;
    // a bit per lane the main loop has taken out of its World, or put into one, to be heard at once
    volatile uint16_t reseat = 0;
    // 1 while a hand sends lanes in and out: all go on the first bar line after it lets go
    volatile uint8_t seatsHeld = 0;
    volatile uint32_t patChanges = 0;   // pattern switches made by the sequencer
    volatile uint32_t songEnds = 0;   // a song that stops has ended
    // a bit per lane the main loop rewrote between two step lines: the sequencer must read its next step again
    volatile uint16_t reread = 0;
    // counts PLAY presses: a STOP + PLAY between two audio blocks is still a new start
    volatile uint32_t playGen = 0;
    volatile uint32_t hitAtMs[kLanes] = {};
    // the same as hitAtMs: the last hit was by hand (its dice go by this: NoteStart::hand)
    volatile uint32_t handAtMs[kLanes] = {};
    volatile uint8_t hitSlice[kLanes] = {};   // which slice it was (+ 0x80: the other way round). The audio interrupt's
    // The chord the band hears: the sequencer writes it at the step line, the HARMONY page reads it. The slot of the
    // Ground's progression and the degree it plays (WANDER may have swapped it).
    // flags: kChordBorrow (the slot's BORROW) | kChordWandered.
    volatile uint8_t chordSlot = 0, chordDegree = 0, chordFlags = 0;
    volatile uint16_t chordBar = 0;   // counted from where its Ground's progression began
    // Landings (core/Landing.h): the main loop posts, the sequencer lands each on its step line. A lane's mute flips
    // are counted on both sides, each writing only its own counter: posted (muteFlips, the UI), landed (muteLanded, the
    // sequencer).
    core::LandingRing landings;
    core::Landings due;   // taken from the queue, not landed yet. The sequencer's
    // changes posted after the Ground in nextPat was queued (UNDO calls off the newest first). The main loop's
    uint8_t sinceNext = 0;
    // counted by the main loop when a song goes: the changes that waited for a bar line go with it
    volatile uint8_t drops = 0;
    volatile uint8_t muteFlips[kLanes] = {};
    volatile uint8_t muteLanded[kLanes] = {};
    volatile uint16_t rests = 0;   // KEYS: the lanes a hand plays, whose own notes wait. The main loop's
    TapRing<LiveHit> live;   // main loop to sequencer
    volatile uint8_t recKeys = 0;   // REC is on and the music plays: MIDI notes are written as the lane keys' are
    TapRing<RecHit> recorded;   // sequencer to main loop
    TapRing<TakeHit> taken;   // sequencer to main loop (app/Take.h)
    SongDraft draft;
    volatile uint8_t songAside = 0;   // a Ground the hand queued plays, and the song waits
    KnobLog knobs;
    volatile uint8_t songRound = 0;   // counted each time the song starts, or goes back to a slot it has passed
    volatile uint8_t fillLanded = 0;   // the FILL key as landed (app/Energy.h FillHold). The sequencer's
    volatile uint8_t energy = 1;   // the level playing now (EnergyLevel). The sequencer's, at each step line
    TempLog temp;   // the main loop writes it while held, the sequencer lands it
    CardTable cards;   // the sequencer writes it; the main loop must only read it
    volatile uint16_t cardRefused = 0;   // the last card that landed and had nothing to change: the panel says so
    volatile uint32_t cardRefusals = 0;   // counts them
    KitSwapLog kit;   // the main loop stages and posts, the sequencer lands
    SongKitLog songKit;   // songKitLand (app/KitSwap.h)
    // another song on the bar line: the main loop posts, the sequencer lands the first half, the main loop the rest
    SongSwapLog song;
    // another number: a song or a kit has landed since
    uint32_t soundsLanded() const { return song.landed * 65536u + songKit.moved * 256u + kit.landed; }
    // Counted when a change the player made lands and writes the project: UNDO (app/Undo.h) looks for what it changed.
    volatile uint32_t landed = 0;
    volatile uint32_t landedAtMs = 0;   // when one last landed on its line, a chord or a queued Ground too
    // The song row's mutes: a bit per lane the song decides now (songMutes) and what it says (songMuted). Never write
    // them to Sound::mute, the player's alone: a song would be saved with a lane silenced that nobody muted.
    volatile uint16_t songMutes = 0, songMuted = 0;
    static_assert(cap::kLanes <= 16, "a bit per lane");
    // (last: a step reads none of it, and what it reads stays near)
    // an outside clock enters the song here, in steps from its first slot. The run that starts takes it
    volatile int32_t startAt = -1;
    Wires wires;   // the instrument's, not the song's. The main loop's
    // MIDI OUT is cabled into MIDI IN (midi/Echo.h). This and the clocks below are the audio interrupt's
    volatile uint8_t midiLoops = 0;
    // followed or not: a count, and the last one's time (app/Arrivals.h more)
    volatile uint32_t ticksIn = 0, pulsesIn = 0, ticksOut = 0, pulsesOut = 0;
    // counted: another machine's START that does nothing (CLOCK IN ignores it, or Folly leads)
    volatile uint8_t startsIgnored = 0;
    // The last note MIDI IN brought: its channel (1..16) << 16, its lane + 1 (0: none) << 8, and the note, in one word;
    // and a count, for the same key again. The audio interrupt's
    volatile uint32_t heardNote = 0;
    volatile uint8_t notesHeard = 0;
    volatile uint8_t hush = 0;   // counted: STOP while nothing plays, so held keys end. The main loop's
    // a hand is turning what a lane sends: its PATCH is told once that rests. The main loop's
    volatile uint8_t patchWaits = 0;
    volatile uint8_t ranSong = 0;   // so a CONTINUE from outside is the song's too
};

// THE one place that says whether a lane is muted: by the player's hand (Sound::mute, the only one stored), the song
// row while it plays (Transport::songMutes), or a card on the table (CardTable::mutes).
inline bool laneMuteSet(const Project& pj, const Transport& tp, int lane) {   // what a flip by hand flips
    return tp.songMutes >> lane & 1 ? (tp.songMuted >> lane & 1) != 0 : pj.sounds[lane].mute != 0;
}
inline bool laneMuted(const Project& pj, const Transport& tp, int lane) {
    if (!(tp.cards.muted | tp.songMutes)) return pj.sounds[lane].mute != 0;
    return tp.cards.mutes(lane) || laneMuteSet(pj, tp, lane);
}
// Muted, or out in the break: nothing the song has plays it. (What a mute is stays laneMuted's: a break is nobody's
// mute.)
inline bool laneOut(const Project& pj, const Transport& tp, int lane) {
    return (tp.breakOut >> lane & 1) != 0 || laneMuted(pj, tp, lane);
}
// The hand flips a lane's mute: what is heard turns over, and is the player's now. The interrupt's while playing; the
// main loop's, stopped.
inline void handFlipsMute(Project& pj, Transport& tp, int lane) {
    pj.sounds[lane].mute = laneMuted(pj, tp, lane) ? 0 : 1;
    tp.songMutes = (uint16_t)(tp.songMutes & ~(1u << lane));
    tp.cards.lastWord(lane);
}
// The interrupt's when a song stops; the main loop's, audio held, when the project goes.
inline void songMutesHome(Transport& tp) { tp.songMutes = 0; }

// The tempo heard: an outside clock's, else a Ground's slide to its own, else the Ground's (`own`: Ground::bpm) or the
// project's.
inline int tempoHeard(const Project& pj, const Transport& tp, uint16_t own) {
    return tp.clockExt && tp.extBpm ? tp.extBpm : tp.slideBpm ? tp.slideBpm : bpmOf(pj, own);
}

constexpr uint16_t kSeatsSet = 0x8000;
static_assert(cap::kLanes < 16, "Transport::seatsSet has a bit a lane under kSeatsSet");
// A change asked now lands on the bar line after the coming one
inline bool seatLate(const Transport& tp, int lane) { return (tp.seatsSet & kSeatsSet) && !(tp.seatsSet >> lane & 1); }
inline bool seatWaits(const Project& pj, const Transport& tp, int lane) {
    return tp.playing && tp.gstep >= 0 &&
        tp.seat[lane] != seatOf(pj.grounds[tp.pat < kGrounds ? tp.pat : 0].lanes[lane]);
}

// An odd number of mute flips is posted and not landed: the lane will change at its step line.
inline bool mutePending(const Transport& tp, int lane) {
    return ((uint8_t)(tp.muteFlips[lane] - tp.muteLanded[lane]) & 1) != 0;
}

}   // namespace app

#endif
