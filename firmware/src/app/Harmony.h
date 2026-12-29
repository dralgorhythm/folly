#ifndef __APP_HARMONY_H
#define __APP_HARMONY_H

#include <stdint.h>

#include "app/Energy.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "app/Spelling.h"
#include "app/Theory.h"
#include "app/Transport.h"
#include "core/Landing.h"
#include "core/Probe.h"
#include "core/Tick.h"

// The harmony the band hears, and what a KEY or CHORD lane plays in it. The Sequencer calls it in the audio interrupt
// (step block, world host); it must never queue an event, read the clock or touch the sink.
namespace app {

// beside Transport.h's ChordFlag bits: TURNAROUND plays this chord (the V under a held FILL, or the I it drops to)
constexpr uint8_t kChordTurn = 4;

struct HeardChord {
    core::Tick at = 0;   // the bar line it sounds from
    core::Tick wanderAt = 0;   // the bar line its slot began on: WANDER's dice hold for the whole slot
    uint16_t bar = 0;   // bars into its Ground's progression
    uint16_t serial = 0;   // counts deals: a led voicing is good while its chord's serial holds
    uint8_t ground = 0, slot = 0, degree = 0, flags = 0;   // flags: ChordFlag
    bool stays = false;   // tapped: it sounds until its slot ends
    uint8_t scale = 0;   // the one its quality comes from
    uint8_t pscale = 0xff;   // the project scale its tones were worked out under; 0xff: not yet
    int root = 0;   // semitones above the tonic
    int iv[kMaxChordNotes] = {};   // its tones above the root, stacked to a ninth
    uint32_t pos = 0;   // steps into its Ground's progression
    uint8_t kind = 0;   // 0: the Ground's STACK; else a ChordKind + 1, and `n` is its notes
    // tri: the tones a single note counts round; all: the notes it sounds with
    uint8_t n = 0, tri = kTriad, all = kTriad;
    uint8_t inv = 0, spread = 0;   // 0: led from the chord before, the Ground's SPREAD; else + 1
    int8_t oct = 0;
    uint8_t bassOf = 0;
    int8_t held = -1;   // the pitch class a bass had under the chord before (kBassHold); -1: none
    int bass = 0;   // what a bass plays under it, semitones above the tonic
    uint8_t tag = 0;   // what a note written over it is marked with (tagOf)
    lens::Chord lens() const { return {root, bass, iv, tri, tag, all}; }
};

class Harmony {
   public:
    Harmony(Project& pj, Transport& tp) : pj_(pj), tp_(tp) {}
    void setProbe(core::ProbeSink sink, void* ctx) {
        probe_ = sink;
        probeCtx_ = ctx;
    }

    // PLAY; `seed` is the run's
    void start(core::Tick at, uint32_t seed);
    void begins(core::Tick at);   // another song starts, on the bar line at `at`
    // A step line. Call after its landings. Inline: most lines pay two or three compares in the step block.
    void step(core::Tick tick, int ps) {
        if ((ps % cap::kStepsPerBar == 0 && tick != chord_.at) || (ps + 1) % cap::kStepsPerBar == 0 ||
            tick == lineAt_ || tick + (core::Tick)cap::kTicksPerStep == lineAt_ || turn_ != TurnOff || five_ ||
            tp_.fillLanded == FH_FILL)
            barStep(tick, ps);
    }
    void tap(core::Tick t, const core::Landing& l);
    // stopped: the chord lane keys sound in from now; `a` as a Chord landing's. `slot`: where it was written, or none
    void hear(int a, int slot = cap::kChordSlots);
    // Slot `s` proposed a hit on `channel` at `at`: with ADV_WORLD the progression moves on the next bar line
    void worldHit(int gi, int s, int channel, core::Tick at) {
        const Progression& pg = pj_.grounds[gi].prog;
        if (pg.advance == ADV_WORLD && pg.world == s && pg.channel == channel && at >= advanceSpent_ && at < advanceAt_)
            advanceAt_ = at;
    }

    // AUTO taken from the sound's role.
    static Follow followOf(const LaneHead& h, uint8_t role) { return gridOf(lensOf(h, role, false)); }
    // semitones above the lane's tonic
    __attribute__((always_inline)) int heard(int li, const LaneHead& lh, Follow lens, int note, uint8_t marks,
                                             core::Tick at) {
        const int y = note + lens::homeOver(lh.home);
        // at home it is itself (a step no hand wrote: the long way, lens::rests)
        if (__builtin_expect(
                lens == Follow::Key && lh.home >> lens::kHomeScaleAt == pj_.scale && !lh.base && lens::written(marks),
                1))
            return y;
        return moved(li, lh, lens, note, marks, at);
    }
    // Worked out at the first call per chord and SCALE: a Ground of FREE lanes never pays for it.
    const HeardChord& chordAt(core::Tick t) {
        HeardChord& c = queued_.at > chord_.at && t >= queued_.at ? queued_ : chord_;
        if (c.pscale != pj_.scale) dealTones(c);
        return c;
    }
    const HeardChord& sounding() { return chordAt(chord_.at); }
    // For `notch`: KEY counts the project scale from the lane's tonic, CHORD the tones of `c`'s triad.
    int note(int root, Follow f, int notch, const HeardChord& c) const {
        const int tonic = laneTonic(root, pj_.key);
        return f == Follow::Key ? degreeNote(tonic, pj_.scale, notch) : tonic + c.root + chordTone(c.iv, c.tri, notch);
    }
    // The same, but a bass plays the chord's BASS note in place of the root
    int laneNote(int li, int root, Follow f, int notch, const HeardChord& c) const {
        if (f == Follow::Chord && c.bass != c.root && pj_.sounds[li].role == (uint8_t)Role::Bass &&
            mod(notch, c.tri) == 0)
            return laneTonic(root, pj_.key) + c.bass + 12 * floorDiv(notch, c.tri);
        return note(root, f, notch, c);
    }
    int stepNotes(int li, const LaneHead& lh, Follow f, int stepNote, int chord, int inv, int spread,
                  const HeardChord& c, int* out);
    // `moves`: MOVE has moved the notes (carryNotes). Which note is the root: the lowest of that pitch class. `above`:
    // lens::stackedOn's
    int rootAmong(const LaneHead& lh, Follow f, bool sampler, int stepNote, int above, core::Tick at, const int* notes,
                  int n, bool moves);
    // `notch` gets what PRINT keeps
    int worldNote(int li, int gi, const LaneHead& lh, int value, core::Tick at, int& notch);
    int worldNoteAtHome(int li, int gi, const LaneHead& lh, int value, core::Tick at, int& notch);
    // with chance `pct` the note moves one notch off the harmony (traced)
    int strayed(int li, int pct, Follow f, int note, core::Tick t, uint32_t k) const;
    // heard(), the long way
    int moved(int li, const LaneHead& lh, Follow lens, int note, uint8_t marks, core::Tick at);
    int toChord(int pitch, core::Tick at);
    // ---- MOVE: a song's part some scale steps up or down. Everything above works as if it weren't: only what sounds,
    // and is told to a lane that follows it, is moved, last. What is written, kept for PRINT or recorded is not.
    // `now` this step and until `turn`, `next` from there. Out of a song: none.
    void carry(int now, int next, core::Tick turn) {
        carry_ = (int8_t)now;
        carryNext_ = (int8_t)next;
        carryTurn_ = turn;
        const bool was = carries_;
        carries_ = (now | next) != 0;
        if (was || carries_) publish();
    }
    bool carries() const { return carries_; }
    int carried(int pitch, core::Tick at, int way = 1) const;   // a MIDI note. `way` -1: back
    // A step's notes, fitted first as its lens would (emit's scale and toChord): a moved chord is another chord
    void carryNotes(int li, Follow lens, bool fits, core::Tick at, int* notes, int n);

   private:
    static constexpr core::Tick kNoAdvance = 0xffffffffu;
    // TURNAROUND's place in a FILL, in step with EnergyRamp: rising to the bar line, held past it, let go
    enum Turn : uint8_t { TurnOff, TurnRise, TurnHeld, TurnFinish };
    void turnStep(int ps);
    void resolve();
    void barStep(core::Tick tick, int ps);
    void deal(HeardChord& c, int gi, core::Tick at, const HeardChord* from, uint32_t startPos);
    void own(HeardChord& c, const Progression& p, int slot, const HeardChord* from);
    void five(HeardChord& c);
    void lineAfter(const HeardChord& c);
    void dealTones(HeardChord& c);
    // False: queued_ was the chord of that line already
    bool dealLine(core::Tick at, int gi);
    void dealQueued(core::Tick at, int gi);
    void publish();
    // a chord's degree as it sounds in a moved part; `way` -1: the one that will sound as `degree`
    uint8_t degreeIn(int degree, core::Tick at, int way) const;
    int carryAt(core::Tick at) const { return at >= carryTurn_ ? carryNext_ : five_ ? 0 : carry_; }
    int chordVoicing(int li, const HeardChord& c, int tonic, int notch, int* out);
    uint16_t nextSerial() { return ++serial_ ? serial_ : ++serial_; }   // 0 is no chord: a lane's voicing starts unled
    int playing() const { return tp_.pat < kGrounds ? tp_.pat : 0; }
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Project& pj_;
    Transport& tp_;
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    uint32_t seed_ = 0;
    // sounding, and dealt for the next bar line (queued_.at > chord_.at while one waits)
    HeardChord chord_, queued_;
    // ADV_WORLD: the earliest hit not yet spent on a change
    core::Tick advanceAt_ = kNoAdvance;
    // a hit before it is spent
    core::Tick advanceSpent_ = 0;
    // the next change inside a bar (a chord shorter than a bar, or pushed)
    core::Tick lineAt_ = kNoAdvance;
    uint16_t serial_ = 0;
    uint8_t turn_ = TurnOff;
    bool five_ = false;   // the V sounds in chord_; under it, the chord it replaced:
    uint8_t underDegree_ = 0, underFlags_ = 0;
    int8_t carry_ = 0, carryNext_ = 0;
    bool carries_ = false;   // one byte to read: the step block asks for every step
    core::Tick carryTurn_ = 0;
    int voice_[kLanes][kMaxChordNotes] = {};   // each CHORD lane's last led voicing, before SPREAD
    uint8_t voiceN_[kLanes] = {};
    uint16_t voiceSerial_[kLanes] = {}, voiceKey_[kLanes] = {};   // the chord and (notch, stack, spread) it was led for
};

}   // namespace app

#endif
