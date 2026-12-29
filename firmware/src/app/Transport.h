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

// Stamped with the audio block and sample of the key press; the sequencer plays it in the audio interrupt at that
// sample, however late the main loop reads it.
constexpr int8_t kLiveBase = -128;   // LiveHit::notch, RecHit::note: the lane's BASE (a HOME tap)
constexpr int8_t kLiveLost = -127;   // RecHit::note: heard, but no step of the lane can hold it
struct LiveHit {
    uint8_t lane, vel;
    uint16_t frame;
    uint32_t block;
    uint8_t rec;   // the sequencer must also post a RecHit
    int8_t notch = kLiveBase;   // notches over BASE (KEY: scale degrees, CHORD: chord tones)
    static constexpr uint8_t kNoKey = 0xff;
    uint8_t key = kNoKey;   // the lane key held: it sounds until that is up (kNoKey: a step)
    bool up = false;
    bool exact = false;   // KEYS (app/PlayKeys.h): `notch` is semitones over the key note
    uint8_t lit = 0;
    enum : uint8_t { kLights = 1, kGoesOut, kAllOut };
    // `lane`: not a hit but the chord later hits sound in while stopped; `notch` is a degree and core::kChordTapBorrow
    static constexpr uint8_t kChord = 0xef;
    // `lane` from here on: `key` is a World's own (HANDS), in slot lane - kHands
    static constexpr uint8_t kHands = 0xf0;
};
// Where a recorded tap fell, for the main loop to write.
struct RecHit {
    uint8_t lane, vel;
    int8_t micro;   // ticks from the step's start
    uint16_t place;   // steps from the Ground's start
    // as a step stores one (app/Lens.h Spelt), with `marks` and `home`. `marks` 0, which no stored note has: kLiveBase
    // or kLiveLost
    int8_t note = kLiveBase;
    // not 0: the key is up, and the note at `place` was held this long (StepCore::gate); only `place` and `key` count
    uint8_t gate = 0;
    uint8_t ground = 0;
    // the lane key held for it, or just released; from kLanes on, the MIDI key held on lane `key` - kLanes
    uint8_t key = LiveHit::kNoKey;
    uint8_t marks = 0, home = 0;
};
// A change made by hand with REC on in the playing song (core::kLandRec), and what was there before. In landing order.
// e.slot: kNotInSong when the song keeps none.
struct TakeHit {
    static constexpr uint8_t kNotInSong = 0xff;
    RowEvent e;
    uint8_t round;
    // CardLand, CardLift: the lane the card before was played with; MuteSet: 1, the mute before was the song's
    uint8_t wasSel;
    uint16_t was;   // MuteSet: the lane's mute; CardLand, CardLift: the card on that place (kNoCard: none); else 0
    uint32_t landed;   // Transport::landed including this one: its UNDO gesture. 0: in none
};
// The song made by playing with REC on over an empty song page. Not in the project until the take ends (app/Take.h).
// The main loop starts it before PLAY and ends it with the audio held; between, the interrupt writes it.
struct SongDraft {
    volatile uint8_t on = 0;
    volatile uint8_t n = 0;   // with `on` 0, a draft that waits to be written
    volatile uint8_t full = 0;   // the song has no more slots
    volatile uint16_t at = 0;   // steps into the last slot's current repeat (the interrupt's)
    RowSlot slots[cap::kRowSlots] = {};
    uint16_t cards[kTableSlots][2] = {};   // at PLAY: each place's card, and the one it covers
    uint8_t cardSel[kTableSlots][2] = {};
};
// One producer, one consumer (the main loop and the audio interrupt, either way round).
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

// What the next bar line starts after the song changed while it plays. Until then playback goes on, without the old
// song's changes.
enum class RowNext : uint8_t { None, Song, Loop };

struct Transport {
    volatile uint8_t playing = 0;
    volatile uint8_t songPlaying = 0;
    volatile uint8_t pat = 0;
    volatile int8_t nextPat = -1;   // queued: starts at the end of the current pattern
    // the break: a bit per lane sent out by hand (app/UiBand.cpp). The main loop's
    volatile uint16_t breakWant = 0;
    volatile uint16_t breakOut = 0;   // who is out now. The audio interrupt's
    volatile uint8_t fill = 0;   // for the screen's preview; the sequencer acts on fillLanded
    volatile uint8_t songIdx = 0;
    // 0 the internal clock, 1 MIDI, 2 the SYNC socket. Stopped: what PLAY would follow. The interrupt's
    volatile uint8_t clockExt = 0;
    volatile uint8_t mayBeLed = 0;   // a START from outside may come at any moment
    // the next step's tempo during a slide, else 0. The interrupt's
    volatile uint16_t slideBpm = 0;
    volatile uint16_t extBpm = 0;   // the outside clock's (tempoHeard); 0: none yet. The interrupt's
    volatile uint16_t extSteps = 0;   // given by the clock and not yet played
    volatile int8_t startRow = -1;   // with the SONG screen open, the row a START from outside plays from. The UI's
    volatile uint8_t playRow = 0, repLeft = 0;
    volatile int8_t jumpTo = -1;
    // the main loop sets it, audio held, as it writes the row; the sequencer clears it
    volatile RowNext rowNext = RowNext::None;
    volatile uint8_t rowNextAt = 0;   // from which slot, or on which Ground
    volatile uint16_t pstep = 0;   // in the pattern
    volatile int32_t gstep = -1;   // since PLAY
    volatile int16_t shownStep = -1;   // the playhead
    // 0 or 1 by turns (a lane at half time takes two, stepSounding)
    volatile uint8_t shownPass = 0;
    // rideAsked (Model.h) for the line shown, a byte a slot. The audio interrupt's
    volatile uint32_t rideAway = 0;
    // runsWorld() of each slot, 0: nothing yet. The audio interrupt's
    volatile uint32_t worldRuns[cap::kWorldSlots] = {};
    static constexpr uint32_t runsWorld(int ground, core::UnitId type) { return (uint32_t)(ground + 1) << 16 | type; }
    // Which World plays each lane now (seatOf), changed on a bar line; LaneHead::over is what was asked. The audio
    // interrupt's
    volatile uint8_t seat[kLanes] = {};
    // kSeatsSet: the coming bar line's changes are settled, a bit per lane that changes; later requests wait for the
    // line after
    volatile uint16_t seatsSet = 0;
    // a bit per lane whose World the main loop changed, to be heard at once
    volatile uint16_t reseat = 0;
    // 1 while a hand sends lanes in and out: all go on the first bar line after it lets go. The main loop's
    volatile uint8_t seatsHeld = 0;
    volatile uint32_t patChanges = 0;
    volatile uint32_t songEnds = 0;   // songs that ended by themselves
    // a bit per lane the main loop rewrote between two step lines: the sequencer must read its next step again
    volatile uint16_t reread = 0;
    // PLAY presses: a STOP + PLAY between two audio blocks is still a new start
    volatile uint32_t playGen = 0;
    volatile uint32_t hitAtMs[kLanes] = {};
    // equal to hitAtMs: the last hit was by hand (NoteStart::hand)
    volatile uint32_t handAtMs[kLanes] = {};
    volatile uint8_t hitSlice[kLanes] = {};   // + 0x80: reversed. The audio interrupt's
    // The chord now, written by the sequencer at the step line. WANDER may have swapped the degree. chordFlags:
    // kChordBorrow | kChordWandered. chordBar: from where its Ground's progression began
    volatile uint8_t chordSlot = 0, chordDegree = 0, chordFlags = 0;   // chordDegree: as it sounds, MOVE and all
    volatile uint8_t chordWritten = 0;   // before MOVE
    volatile uint16_t chordBar = 0;
    // The main loop posts, the sequencer lands each on its step line. Each side writes only its own counter: muteFlips
    // the UI, muteLanded the sequencer.
    core::LandingRing landings;
    core::Landings due;   // taken from the queue, not landed yet. The sequencer's
    // changes posted since nextPat was queued (UNDO calls off the newest first). The main loop's
    uint8_t sinceNext = 0;
    // counted by the main loop when a song goes: changes waiting for a bar line are dropped with it
    volatile uint8_t drops = 0;
    volatile uint8_t muteFlips[kLanes] = {};
    volatile uint8_t muteLanded[kLanes] = {};
    volatile uint16_t rests = 0;   // KEYS: lanes played by hand, whose own notes wait. The main loop's
    TapRing<LiveHit> live;   // main loop to sequencer
    volatile uint8_t recKeys = 0;   // MIDI notes are recorded as lane keys are
    TapRing<RecHit> recorded;   // sequencer to main loop
    TapRing<TakeHit> taken;   // sequencer to main loop (app/Take.h)
    SongDraft draft;
    volatile uint8_t songAside = 0;   // a Ground queued by hand plays; the song waits
    KnobLog knobs;
    volatile uint8_t songRound = 0;   // counted when the song starts, or goes back to a slot it has passed
    volatile uint8_t fillLanded = 0;   // app/Energy.h FillHold. The sequencer's
    volatile uint8_t energy = 1;   // EnergyLevel. The sequencer's, at each step line
    TempLog temp;   // the main loop writes it while held, the sequencer lands it
    CardTable cards;   // the sequencer writes it; the main loop must only read it
    volatile uint16_t cardRefused = 0;   // the last card that landed with nothing to change
    volatile uint32_t cardRefusals = 0;
    KitSwapLog kit;
    SongKitLog songKit;
    // the main loop posts, the sequencer lands the first half on the bar line, the main loop the rest
    SongSwapLog song;
    uint32_t soundsLanded() const { return song.landed * 65536u + songKit.moved * 256u + kit.landed; }
    // A change by the player landed and wrote the project (app/Undo.h).
    volatile uint32_t landed = 0;
    volatile uint32_t landedAtMs = 0;   // of any landing, a chord or a queued Ground too
    // The song row's mutes: a bit per lane it decides now (songMutes) and what it says (songMuted). Never write them to
    // Sound::mute, the player's own: a save would keep a lane silenced that nobody muted.
    volatile uint16_t songMutes = 0, songMuted = 0;
    static_assert(cap::kLanes <= 16, "a bit per lane");
    // where an outside clock enters the song, in steps from its first slot; the run that starts takes it. (A step reads
    // nothing from here on, so what it reads stays close together.)
    volatile int32_t startAt = -1;
    Wires wires;   // the main loop's
    // MIDI OUT is cabled into MIDI IN (midi/Echo.h). This and the clocks below are the audio interrupt's
    volatile uint8_t midiLoops = 0;
    // followed or not (app/Arrivals.h)
    volatile uint32_t ticksIn = 0, pulsesIn = 0, ticksOut = 0, pulsesOut = 0;
    // a count: another machine's START that does nothing (CLOCK IN ignores it, or Folly leads)
    volatile uint8_t startsIgnored = 0;
    // The last from MIDI IN, in one word: channel (1..16) << 16 | lane + 1 (0: none) << 8 | note. notesHeard counts,
    // for the same key again. The audio interrupt's
    volatile uint32_t heardNote = 0;
    volatile uint8_t notesHeard = 0;
    volatile uint8_t hush = 0;   // a count: STOP while nothing plays ends held keys. The main loop's
    // a lane's PATCH is being turned: it goes out once that rests. The main loop's
    volatile uint8_t patchWaits = 0;
    // a bit a lane that stays open for what comes in (engines::Open), muted or not. The audio interrupt's
    volatile uint16_t staysOpen = 0;
    volatile uint16_t shut = 0;   // of those, what STOP while nothing plays shut: until PLAY or M. The main loop's
    volatile uint8_t ranSong = 0;   // so a CONTINUE from outside is the song's too
};

// Everything that asks must read laneMuted: a lane is muted by the player (Sound::mute, the only one stored), by the
// song row while it plays, or by a card on the table.
inline bool laneMuteSet(const Project& pj, const Transport& tp, int lane) {   // what a flip by hand flips
    return tp.songMutes >> lane & 1 ? (tp.songMuted >> lane & 1) != 0 : pj.sounds[lane].mute != 0;
}
inline bool laneMuted(const Project& pj, const Transport& tp, int lane) {
    if (!(tp.cards.muted | tp.songMutes)) return pj.sounds[lane].mute != 0;
    return tp.cards.mutes(lane) || laneMuteSet(pj, tp, lane);
}
// A break is not a mute.
inline bool laneOut(const Project& pj, const Transport& tp, int lane) {
    return (tp.breakOut >> lane & 1) != 0 || laneMuted(pj, tp, lane);
}
// Turns over what is heard; it is the player's mute now. The interrupt's while playing; the main loop's, stopped.
inline void handFlipsMute(Project& pj, Transport& tp, int lane) {
    pj.sounds[lane].mute = laneMuted(pj, tp, lane) ? 0 : 1;
    tp.songMutes = (uint16_t)(tp.songMutes & ~(1u << lane));
    tp.cards.lastWord(lane);
}
// The interrupt's when a song stops; the main loop's, audio held, when the project goes.
inline void songMutesHome(Transport& tp) { tp.songMutes = 0; }

// `own`: Ground::bpm.
inline int tempoHeard(const Project& pj, const Transport& tp, uint16_t own) {
    return tp.clockExt && tp.extBpm ? tp.extBpm : tp.slideBpm ? tp.slideBpm : bpmOf(pj, own);
}

constexpr uint16_t kSeatsSet = 0x8000;
static_assert(cap::kLanes < 16, "Transport::seatsSet has a bit a lane under kSeatsSet");
// Asked now, a change lands on the bar line after the coming one
inline bool seatLate(const Transport& tp, int lane) { return (tp.seatsSet & kSeatsSet) && !(tp.seatsSet >> lane & 1); }
inline bool seatWaits(const Project& pj, const Transport& tp, int lane) {
    return tp.playing && tp.gstep >= 0 &&
        tp.seat[lane] != seatOf(pj.grounds[tp.pat < kGrounds ? tp.pat : 0].lanes[lane]);
}

inline bool mutePending(const Transport& tp, int lane) {
    return ((uint8_t)(tp.muteFlips[lane] - tp.muteLanded[lane]) & 1) != 0;
}

}   // namespace app

#endif
