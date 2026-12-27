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

// A lane key played on HOME (design L9): the main loop posts it with the audio block and sample its press was stamped in (S07), the
// sequencer plays it in the audio interrupt at that sample of a block, so taps keep their spacing however late the main loop reads them.
constexpr int8_t kLiveBase = -128;   // LiveHit::notch, RecHit::note: the lane's BASE (a HOME tap), no note of its own
constexpr int8_t kLiveLost = -127;   // RecHit::note: heard, and no step of the lane can hold it (KEYS on a sliced lane: its steps are slices)
struct LiveHit {
    uint8_t lane, vel;
    uint16_t frame;
    uint32_t block;
    uint8_t rec;   // REC is held or latched: the sequencer also says where in the Ground it fell (RecHit)
    int8_t notch = kLiveBase;   // a note key on STEP (H04c): notches over BASE (KEY: scale degrees, CHORD: chord tones)
    static constexpr uint8_t kNoKey = 0xff;
    uint8_t key = kNoKey;       // the lane key that plays it, on a lane that follows the key or the chord: it sounds until the key is up (kNoKey: a step)
    bool up = false;            // that key is up
    bool exact = false;         // KEYS (app/PlayKeys.h): `notch` is semitones over the key note, on every lane
    uint8_t lit = 0;            // KEYS' lit notes (app/PlayKeys.h Lit): one of them lights, goes out, or all do
    enum : uint8_t { kLights = 1, kGoesOut, kAllOut };
    static constexpr uint8_t kChord = 0xef;   // `lane`: no hit, the chord the hits after it sound in while the music is stopped; `notch` = degree | core::kChordTapBorrow (HARMONY: a chord written is heard)
    static constexpr uint8_t kHands = 0xf0;   // `lane` from here on: `key` is a World's own (worlds/World.h HANDS), the one in slot lane - kHands
};
// Where a recorded tap fell (the sequencer's answer, for the main loop to write): the step of the Ground's lane and its timing offset.
struct RecHit {
    uint8_t lane, vel;
    int8_t micro;    // ticks from the step's start, lim::kMicro
    uint16_t place;  // steps from the Ground's start (the lane's step is place % its length)
    int8_t note = kLiveBase;    // the note heard as a step stores one (app/Lens.h Spelt), with `marks` and the `home` it is counted from (`marks` 0, which no stored note has: kLiveBase, the step keeps its note, or kLiveLost)
    uint8_t gate = 0;           // not 0: the key is up, and this is how long the note at `place` was held (StepCore::gate); nothing else is said
    uint8_t ground = 0;         // the Ground it was played over
    uint8_t key = LiveHit::kNoKey;   // the lane key that is held for it, or that has just gone up; from kLanes on, the MIDI key held on lane `key` - kLanes
    uint8_t marks = 0, home = 0;
};
// What became of a change the hand made with REC on while the song plays (core::kLandRec): `e` as the song row stores it, where it landed, and
// what was there before it. One for every such change, in the order they landed; e.slot is kNotInSong when it is not one the song keeps (the song
// had stopped or was waiting for a Ground of the hand's, a card that changed nothing, a kind a row cannot hold).
struct TakeHit {
    static constexpr uint8_t kNotInSong = 0xff;
    RowEvent e;
    uint8_t round;    // Transport::songRound when it landed
    uint8_t wasSel;   // CardLand, CardLift: the lane the card before was played with; MuteSet: 1, the mute before was the song's
    uint16_t was;     // MuteSet: the lane's mute; CardLand, CardLift: the card on that place of the table (kNoCard: none); the others: 0
    uint32_t landed;  // Transport::landed with this one counted: which gesture of UNDO's it is in. 0: in none (a chord, FILL)
};
// The song the hand makes by playing (design 13.1): PLAY with REC on over an empty song page. The Grounds loop and change as they do without a song,
// and each one played is a slot, as many times over as it went round; the last is the one playing, this time round counted. It is not in the
// project until the take ends (app/Take.h). The main loop starts it before PLAY and ends it with the audio held; between, the interrupt writes it.
struct SongDraft {
    volatile uint8_t on = 0;
    volatile uint8_t n = 0;       // slots so far; with `on` gone, a draft that waits to be written
    volatile uint8_t full = 0;    // it ended because the song has no more slots
    volatile uint16_t at = 0;     // steps into this time round of the last slot (the interrupt's: it goes with the slot's times)
    RowSlot slots[cap::kRowSlots] = {};
    uint16_t cards[kTableSlots][2] = {};   // the table at PLAY: on each place the card, and the one it covers (count-ok)
    uint8_t cardSel[kTableSlots][2] = {};  // ... and the lane each was played with (count-ok)
};
// One producer, one consumer (the main loop and the audio interrupt, either way round). A full ring refuses: the tap is counted as
// dropped, never half-posted.
template <class T>
class TapRing {
    static constexpr uint32_t N = 16;   // count-ok: taps waiting for the other side, a power of two (ten fingers, with room)
    static_assert((N & (N - 1)) == 0, "a power of two");

   public:
    bool push(const T& h) {
        const uint32_t i = head_.load(std::memory_order_relaxed);
        if (i - tail_.load(std::memory_order_acquire) == N) { dropped_.fetch_add(1, std::memory_order_relaxed); return false; }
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
    bool waiting() const { return head_.load(std::memory_order_relaxed) != tail_.load(std::memory_order_relaxed); }   // a cheap look (the consumer's)
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

   private:
    T buf_[N] = {};
    std::atomic<uint32_t> head_{0}, tail_{0}, dropped_{0};
};

enum ChordFlag : uint8_t { kChordBorrow = 1, kChordWandered = 2 };   // Transport::chordFlags

// The song was changed under a run (a Round dealt, or its UNDO): what the next bar line starts. Until then what plays plays on, but for the changes
// of the song that went.
enum class RowNext : uint8_t { None, Song, Loop };

struct Transport {
    volatile uint8_t playing = 0;
    volatile uint8_t songPlaying = 0;
    volatile uint8_t pat = 0;          // the pattern playing (and on screen)
    volatile int8_t nextPat = -1;      // queued: switches at the end of the current pattern
    volatile uint16_t breakWant = 0;   // the break: the lanes a hand has sent out, a bit each (app/UiBand.cpp). The main loop's
    volatile uint16_t breakOut = 0;    // ... and who is out, from the last bar line on. The audio interrupt's
    volatile uint8_t fill = 0;         // FILL held (not SHIFT + FILL): what the screen previews. The sequencer acts on fillLanded
    volatile uint8_t songIdx = 0;
    volatile uint8_t clockExt = 0;     // the steps come from outside: 1 a MIDI clock, 2 the SYNC socket's pulses. Stopped: what PLAY would follow. The interrupt's
    volatile uint8_t mayBeLed = 0;     // a clock from outside is listened to, so a START may come at any moment
    volatile uint16_t slideBpm = 0;    // the next step's tempo while the Ground's is on its way to its own, 0: it is there. The interrupt's
    volatile uint16_t extBpm = 0;      // the tempo of that clock as it is heard (tempoHeard), never the song's own; 0: none heard yet. The interrupt's
    volatile uint16_t extSteps = 0;    // steps the clock has given and the sequencer has not played
    volatile int8_t startRow = -1;     // the SONG screen is open: a START from outside plays the song from this row (the UI keeps it up to date)
    volatile uint8_t playRow = 0, repLeft = 0;
    volatile int8_t jumpTo = -1;       // a song row picked with OK while the song plays
    volatile RowNext rowNext = RowNext::None;   // the main loop asks, with the audio held as it writes the row; the sequencer clears it
    volatile uint8_t rowNextAt = 0;    // ... from which slot, or on which Ground
    volatile uint16_t pstep = 0;       // step within the pattern
    volatile int32_t gstep = -1;       // steps since PLAY (swing alternates on it)
    volatile int16_t shownStep = -1;   // the step sounding now (the playhead)
    volatile uint8_t shownPass = 0;    // and which pass of its Ground it is in: 0 or 1, by turns (a lane at half time takes two, stepSounding)
    volatile uint32_t rideAway = 0;    // what the lanes that ride a slot's world were asked on the line shown (Model.h rideAsked), a byte a slot. The audio interrupt's
    // What each world slot runs, as runsWorld() says it: another World chosen, it goes on until the bar line. The audio interrupt's
    volatile uint32_t worldRuns[cap::kWorldSlots] = {};
    static constexpr uint32_t runsWorld(int ground, core::UnitId type) { return (uint32_t)(ground + 1) << 16 | type; }   // (0: nothing yet)
    // Which World plays each lane now (Model.h seatOf). A lane goes into a World, or comes out, on a bar line: LaneHead::over is what was asked, and where the
    // two differ it waits (seatWaits). The audio interrupt's
    volatile uint8_t seat[kLanes] = {};
    volatile uint16_t seatsSet = 0;    // kSeatsSet: what the coming bar line brings is settled, a bit a lane that changes there. What is asked from then on waits for the line after it
    volatile uint16_t reseat = 0;      // a bit per lane the main loop has taken out of its World, or put into one, to be heard at once (PRINT, CLEAR, the sine key held with nine dots)
    volatile uint8_t seatsHeld = 0;    // 1 while a hand sends lanes in and out (the sine key held): they wait for it, and all go on the first bar line after it lets go
    volatile uint32_t patChanges = 0;  // pattern switches made by the sequencer (the UI drops an open lock on each)
    volatile uint32_t songEnds = 0;    // a song that stops has ended
    volatile uint16_t reread = 0;      // a bit per lane the main loop rewrote between two step lines (PRINT): the sequencer reads its next step again
    volatile uint32_t playGen = 0;     // counts PLAY presses: a STOP + PLAY between two audio blocks is still a new start
    volatile uint32_t hitAtMs[kLanes] = {};   // when each lane last played (the layer LED flash)
    volatile uint32_t handAtMs[kLanes] = {};  // ... and when it was last played by hand: the same as hitAtMs, the last hit was (its dice go by this: NoteStart::hand)
    volatile uint8_t hitSlice[kLanes] = {};   // ... and, a lane that plays slices, which one it was (+ 0x80: the other way round). The audio interrupt's
    // The chord the band hears (design 14.3, H03): the sequencer writes it at the step line, the HARMONY page reads it. The slot of the
    // Ground's progression and the degree it plays (WANDER may have swapped it).
    // flags: kChordBorrow (the slot's BORROW) | kChordWandered.
    volatile uint8_t chordSlot = 0, chordDegree = 0, chordFlags = 0;
    volatile uint16_t chordBar = 0;    // the bar it sounds in, counted from where its Ground's progression began
    // Landings (core/Landing.h): the main loop posts, the sequencer lands each on its step line. A lane's mute flips are counted on both sides,
    // each side writing only its own counter: flips posted (the UI) and flips landed (the sequencer, from the landing's count).
    core::LandingRing landings;
    core::Landings due;       // taken from the queue, not landed yet (app/Landings.h)
    uint8_t sinceNext = 0;    // the main loop's: how many changes were posted after the Ground in nextPat was queued (UNDO calls off the newest first)
    volatile uint8_t drops = 0;   // counted by the main loop when a song goes (app/Performers.h): the changes that waited for a bar line go with it
    volatile uint8_t muteFlips[kLanes] = {};
    volatile uint8_t muteLanded[kLanes] = {};
    volatile uint16_t rests = 0;   // KEYS: the lanes a hand plays, whose own notes wait (their followers and the worlds go on). The main loop's
    TapRing<LiveHit> live;     // lane keys played on HOME (L9): main loop to sequencer
    volatile uint8_t recKeys = 0;   // REC is on and the music plays: a MIDI keyboard's notes are written as the lane keys' are
    TapRing<RecHit> recorded;  // the ones REC was on for, placed in the Ground: sequencer to main loop
    TapRing<TakeHit> taken;    // the changes REC was on for while the song played, placed in it: sequencer to main loop (app/Take.h)
    SongDraft draft;
    volatile uint8_t songAside = 0;   // a Ground the hand queued plays, and the song waits
    KnobLog knobs;                    // the knobs the song holds (app/SongKnobs.h)
    volatile uint8_t songRound = 0;   // counted each time the song goes back to a slot it has passed, or starts
    volatile uint8_t fillLanded = 0;   // the FILL key as the sequencer has it (app/Energy.h FillHold), from LandKind::Fill. The sequencer's
    volatile uint8_t energy = 1;       // and the Energy level playing now (EnergyLevel), written by the sequencer at each step line
    TempLog temp;   // TEMP's edit log (app/Temp.h): the main loop writes it while held, the sequencer lands it
    CardTable cards;   // the cards on the table (app/Cards.h): the sequencer writes it (landings, LIFE, ramps); the main loop only reads it
    volatile uint16_t cardRefused = 0;   // the last card that landed and had nothing to change (CardTable::land): the panel says so
    volatile uint32_t cardRefusals = 0;  // how many have been: the panel speaks when it moves
    KitSwapLog kit;    // a kit swap on the bar (app/KitSwap.h): the main loop stages and posts, the sequencer lands
    SongKitLog songKit;   // the kit the song plays on (app/KitSwap.h, songKitLand)
    SongSwapLog song;     // another song on the bar line (app/SongSwap.h): the main loop posts, the sequencer lands the first half, the main loop the rest
    uint32_t soundsLanded() const { return song.landed * 65536u + songKit.moved * 256u + kit.landed; }   // another number: a song or a kit has landed since
    // Counted when a change the player made lands and writes the project (a mute, a card, a kit): UNDO (app/Undo.h) looks for what it changed.
    volatile uint32_t landed = 0;
    volatile uint32_t landedAtMs = 0;   // when one last landed on its line while playing, a chord or a Ground queued by hand too (the right bar flashes)
    // The song row's mutes: a bit per lane the song decides now (songMutes) and what it says (songMuted). Never written to Sound::mute, which
    // is the player's alone, so a song cannot be saved with a lane silenced that nobody muted. A flip by hand takes the lane back from the
    // song; the song's end forgets them all (songMutesHome).
    volatile uint16_t songMutes = 0, songMuted = 0;
    static_assert(cap::kLanes <= 16, "a bit per lane");
    // (last: a step reads none of it, and what it reads stays near)
    volatile int32_t startAt = -1;     // the song is entered here instead, in steps from its first slot (a clock outside that says where it is, or goes on). The run that starts takes it
    Wires wires;                       // how the sockets are used: the instrument's, not the song's (app/Wires.h). The main loop's
    volatile uint8_t midiLoops = 0;    // MIDI OUT is cabled into MIDI IN (midi/Echo.h). These two are the audio interrupt's
    volatile uint32_t ticksIn = 0, pulsesIn = 0, ticksOut = 0, pulsesOut = 0;   // the clocks on the four cables, followed or not: a count and the last one's time (app/Arrivals.h more)
    volatile uint8_t startsIgnored = 0;   // counted: another machine's START that does nothing: CLOCK IN ignores it, or Folly plays and leads
    // The last note MIDI IN brought: its channel (1..16) << 16, its lane + 1 (0: no lane is that note) << 8, and the note, in one word; and a count, for the
    // same key again. The audio interrupt's
    volatile uint32_t heardNote = 0;
    volatile uint8_t notesHeard = 0;
    volatile uint8_t hush = 0;         // counted: STOP while nothing plays, so held keys end (the main loop's)
    volatile uint8_t patchWaits = 0;   // a hand is turning what a lane sends: its PATCH is told once that rests (the main loop's)
    volatile uint8_t ranSong = 0;      // the last run was the song's, so a CONTINUE from outside is too
};

// THE one place that says whether a lane is muted. Three may say so and only the first is stored in the song: the player's hand
// (Sound::mute), the song row while it plays (Transport::songMutes: it decides for the lanes it has set), and a card on the table
// (CardTable::mutes), which silences a lane until the hand or the song next says otherwise.
inline bool laneMuteSet(const Project& pj, const Transport& tp, int lane) {   // the hand's or the song's: what a flip by hand flips
    return tp.songMutes >> lane & 1 ? (tp.songMuted >> lane & 1) != 0 : pj.sounds[lane].mute != 0;
}
inline bool laneMuted(const Project& pj, const Transport& tp, int lane) {
    if (!(tp.cards.muted | tp.songMutes)) return pj.sounds[lane].mute != 0;   // (nearly always: nobody but the hand has a say)
    return tp.cards.mutes(lane) || laneMuteSet(pj, tp, lane);
}
// Muted, or out in the break: nothing the song has plays it. (What a mute is stays laneMuted's: a break is nobody's mute.)
inline bool laneOut(const Project& pj, const Transport& tp, int lane) { return (tp.breakOut >> lane & 1) != 0 || laneMuted(pj, tp, lane); }
// The hand flips lane `lane`'s mute: what is heard turns over, and that is the player's now (the interrupt's while playing; the main loop's,
// stopped).
inline void handFlipsMute(Project& pj, Transport& tp, int lane) {
    pj.sounds[lane].mute = laneMuted(pj, tp, lane) ? 0 : 1;
    tp.songMutes = (uint16_t)(tp.songMutes & ~(1u << lane));
    tp.cards.lastWord(lane);
}
// The song is over: its mutes are forgotten. The interrupt's when a song stops; the main loop's, audio held, when the project goes.
inline void songMutesHome(Transport& tp) { tp.songMutes = 0; }

// The tempo heard: an outside clock's while one is followed, else a Ground's slide to its own (TempoSlide), else the Ground's own or the project's (`own`: Ground::bpm).
inline int tempoHeard(const Project& pj, const Transport& tp, uint16_t own) { return tp.clockExt && tp.extBpm ? tp.extBpm : tp.slideBpm ? tp.slideBpm : bpmOf(pj, own); }

// Lane `lane` of the Ground on show goes into a World, or comes out, at the bar line to come
constexpr uint16_t kSeatsSet = 0x8000;
static_assert(cap::kLanes < 16, "Transport::seatsSet has a bit a lane under kSeatsSet");
// ... and it lands on the bar line after the coming one
inline bool seatLate(const Transport& tp, int lane) { return (tp.seatsSet & kSeatsSet) && !(tp.seatsSet >> lane & 1); }
inline bool seatWaits(const Project& pj, const Transport& tp, int lane) { return tp.playing && tp.gstep >= 0 && tp.seat[lane] != seatOf(pj.grounds[tp.pat < kGrounds ? tp.pat : 0].lanes[lane]); }

// A mute flip (or an odd number of them) on lane `lane` is posted and has not landed: the lane will change at its step line.
inline bool mutePending(const Transport& tp, int lane) { return ((uint8_t)(tp.muteFlips[lane] - tp.muteLanded[lane]) & 1) != 0; }

}  // namespace app

#endif
