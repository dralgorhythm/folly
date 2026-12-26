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

// The harmony the band hears (H03, design 14.3): the progression's chord sounding and the one dealt for the next bar line, and what a KEY or
// CHORD lane plays in them (degrees, chord tones, led voicings, STRAY). The Sequencer owns one and calls it from the step block and the world
// host (sequencer cut 2, architecture 2026-12-21); it never queues an event, reads the clock or touches the sink. Integer maths and table reads.
namespace app {

constexpr uint8_t kChordTurn = 4;   // with Transport.h's ChordFlag bits: TURNAROUND plays this chord (the V under a held FILL, or the I it drops to)

// A chord as it is dealt, with its tones worked out once, so a note reads a table and a lane's voicing is led once per chord.
struct HeardChord {
    core::Tick at = 0;         // the bar line it sounds from (PLAY's step, for the first)
    core::Tick wanderAt = 0;   // the bar line its slot began on: WANDER's dice hold for the whole slot
    uint16_t bar = 0;          // bars into its Ground's progression
    uint16_t serial = 0;       // counts deals: a lane's led voicing is good while its chord's serial holds
    uint8_t ground = 0, slot = 0, degree = 0, flags = 0;   // flags: ChordFlag (Transport.h)
    bool stays = false;        // tapped, and it sounds until its slot ends (core::kChordStays)
    uint8_t scale = 0;         // the scale its quality comes from: the project's, or its parallel when the slot borrows
    uint8_t pscale = 0xff;     // the project scale its tones were worked out under; 0xff: not yet (worked out on a pitched lane's first note)
    int root = 0;              // its root, semitones above the tonic
    int iv[kMaxChordNotes] = {};   // its tones above the root, stacked to a ninth (a triad reads the first three)
    // What its slot has of its own (app/Model.h ChordOwn), read when it is dealt:
    uint32_t pos = 0;          // steps into its Ground's progression
    uint8_t kind = 0;          // 0: the Ground's STACK; else a ChordKind + 1, and `n` is its notes
    uint8_t n = 0, tri = kTriad, all = kTriad;   // tri: the tones a single note counts round; all: the notes it sounds with (n, or the Ground's STACK)
    uint8_t inv = 0, spread = 0;   // 0: led from the chord before, the Ground's SPREAD; else + 1
    int8_t oct = 0;
    uint8_t bassOf = 0;        // ChordOwn::bass
    int8_t held = -1;          // the pitch class a bass had under the chord before (kBassHold); -1: none
    int bass = 0;              // what a bass plays under it, semitones above the tonic (its root, unless the slot says)
    uint8_t tag = 0;           // what a note written over it is marked with (app/Lens.h tagOf)
    lens::Chord lens() const { return {root, bass, iv, tri, tag, all}; }
};

class Harmony {
   public:
    Harmony(Project& pj, Transport& tp) : pj_(pj), tp_(tp) {}
    void setProbe(core::ProbeSink sink, void* ctx) { probe_ = sink; probeCtx_ = ctx; }

    // PLAY: the playing Ground's progression starts on the bar of the step at `at`; `seed` is the run's (WANDER and STRAY draw from it)
    void start(core::Tick at, uint32_t seed);
    void begins(core::Tick at);                 // another song starts on the bar line at `at`
    // A step line (after its landings, so a Ground that landed on it starts its progression). (inline: most lines are neither a bar line nor
    // the step before one, two compares in the step block; FILL held or just let go is the third, for TURNAROUND)
    void step(core::Tick tick, int ps) {
        if ((ps % cap::kStepsPerBar == 0 && tick != chord_.at) || (ps + 1) % cap::kStepsPerBar == 0 || tick == lineAt_ || tick + (core::Tick)cap::kTicksPerStep == lineAt_ || turn_ != TurnOff || five_ || tp_.fillLanded == FH_FILL) barStep(tick, ps);
    }
    // A tapped chord lands (H04b, design 14.5)
    void tap(core::Tick t, const core::Landing& l);
    void hear(int a, int slot = cap::kChordSlots);   // `slot`: the one it was written in (its own stack, voicing and bass), or none. Stopped: the chord a lane key's note sounds in from now (LiveHit::kChord); `a` as a Chord landing's
    // ADV_WORLD: slot `s` proposed a hit on `channel`, placed at `at` on Ground `gi`; the progression moves on the bar line after it
    void worldHit(int gi, int s, int channel, core::Tick at) {
        const Progression& pg = pj_.grounds[gi].prog;
        if (pg.advance == ADV_WORLD && pg.world == s && pg.channel == channel && at >= advanceSpent_ && at < advanceAt_) advanceAt_ = at;
    }

    // What a lane counts positions in: semitones over its ROOT (FREE), degrees of the scale (KEY) or tones of the chord (CHORD). By its PITCH, with
    // AUTO taken from the role of the sound on it (design 14.2, app/Roles.h). What its stored notes are read through is lensOf (app/Spelling.h).
    static Follow followOf(const LaneHead& h, uint8_t role) { return gridOf(lensOf(h, role, false)); }
    // What a stored note of lane li plays on a lane that follows the key or the chord (issue 1935, app/Lens.h): semitones above the lane's tonic
    __attribute__((always_inline)) int heard(int li, const LaneHead& lh, Follow lens, int note, uint8_t marks, core::Tick at) {
        const int y = note + lens::homeOver(lh.home);
        if (__builtin_expect(lens == Follow::Key && lh.home >> lens::kHomeScaleAt == pj_.scale && !lh.base && lens::written(marks), 1)) return y;   // at home it is itself (a step no hand wrote: the long way, lens::rests)
        return moved(li, lh, lens, note, marks, at);
    }
    // The chord sounding at tick t, its tones worked out (once per chord and SCALE: a Ground of FREE lanes never pays for them)
    const HeardChord& chordAt(core::Tick t) {
        HeardChord& c = queued_.at > chord_.at && t >= queued_.at ? queued_ : chord_;
        if (c.pscale != pj_.scale) dealTones(c);
        return c;
    }
    const HeardChord& sounding() { return chordAt(chord_.at); }   // the chord sounding now (a lane key's note)
    // A KEY or CHORD lane's note for `notch`: KEY counts the project scale from the lane's tonic, CHORD counts tones of `c`'s triad
    int note(int root, Follow f, int notch, const HeardChord& c) const {
        const int tonic = laneTonic(root, pj_.key);
        return f == Follow::Key ? degreeNote(tonic, pj_.scale, notch) : tonic + c.root + chordTone(c.iv, c.tri, notch);
    }
    // The same on lane `li`: a bass (app/Roles.h) plays the chord's BASS note where it would play the root
    int laneNote(int li, int root, Follow f, int notch, const HeardChord& c) const {
        if (f == Follow::Chord && c.bass != c.root && pj_.sounds[li].role == (uint8_t)Role::Bass && mod(notch, c.tri) == 0) return laneTonic(root, pj_.key) + c.bass + 12 * floorDiv(notch, c.tri);
        return note(root, f, notch, c);
    }
    // A step on a KEY or CHORD lane li (head `lh`): its notes in `c` for the step's note, chord type, inversion and spread
    int stepNotes(int li, const LaneHead& lh, Follow f, int stepNote, int chord, int inv, int spread, const HeardChord& c, int* out);
    // Which of a chord step's n notes (stepNotes', or a FREE lane's) is its root: the lowest one of the root's pitch class. `above`: what a KEY
    // lane's chord was moved by over its degree (lens::stackedOn)
    int rootAmong(const LaneHead& lh, Follow f, bool sampler, int stepNote, int above, core::Tick at, const int* notes, int n);
    // A world hit's note on lane li (design 14.4); `notch` gets what PRINT keeps
    int worldNote(int li, int gi, const LaneHead& lh, int value, core::Tick at, bool raised, int& notch);
    // STRAY (design 14.2): with chance `pct` the note moves one notch off the harmony (traced)
    int strayed(int li, int pct, Follow f, int note, core::Tick t, uint32_t k) const;
    int moved(int li, const LaneHead& lh, Follow lens, int note, uint8_t marks, core::Tick at);   // heard(), the long way
    int toChord(int pitch, core::Tick at);   // TO CHORD: the nearest note to `pitch` of the chord sounding at `at`

   private:
    static constexpr core::Tick kNoAdvance = 0xffffffffu;
    // TURNAROUND's place in a FILL, step for step with EnergyRamp (Energy.h): rising to the bar line, held past it, let go and running out to one
    enum Turn : uint8_t { TurnOff, TurnRise, TurnHeld, TurnFinish };
    void turnStep(int ps);
    void resolve();
    void barStep(core::Tick tick, int ps);
    void deal(HeardChord& c, int gi, core::Tick at, const HeardChord* from, uint32_t startPos);
    void own(HeardChord& c, const Progression& p, int slot, const HeardChord* from);
    void five(HeardChord& c);
    void lineAfter(const HeardChord& c);
    void dealTones(HeardChord& c);
    bool dealLine(core::Tick at, int gi);   // queued_ is the chord of the bar line at `at` on Ground `gi`. False: it was already
    void dealQueued(core::Tick at, int gi);
    void publish();
    int chordVoicing(int li, const HeardChord& c, int tonic, int notch, int* out);
    uint16_t nextSerial() { return ++serial_ ? serial_ : ++serial_; }   // (0 is no chord: a lane's voicing starts unled)
    int playing() const { return tp_.pat < kGrounds ? tp_.pat : 0; }
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Project& pj_;
    Transport& tp_;
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    uint32_t seed_ = 0;                   // the run's (Sequencer::runSeed)
    HeardChord chord_, queued_;           // sounding, and dealt for the next bar line (queued_.at > chord_.at while one waits)
    core::Tick advanceAt_ = kNoAdvance;   // ADV_WORLD: the earliest hit on the progression's channel not yet spent on a change
    core::Tick advanceSpent_ = 0;
    core::Tick lineAt_ = kNoAdvance;      // the next change inside a bar (a chord shorter than a bar, or pushed): dealt a step before, as a bar line's is         // the bar line of the last world-driven change: a hit before it (one burst) is spent
    uint16_t serial_ = 0;
    uint8_t turn_ = TurnOff;              // Turn
    bool five_ = false;                   // the V sounds in chord_ now; under it, the chord it replaced:
    uint8_t underDegree_ = 0, underFlags_ = 0;
    int voice_[kLanes][kMaxChordNotes] = {};   // each CHORD lane's last led voicing, before SPREAD (voiceLead's prev)
    uint8_t voiceN_[kLanes] = {};
    uint16_t voiceSerial_[kLanes] = {}, voiceKey_[kLanes] = {};   // the chord and (notch, stack, spread) it was led for
};

}  // namespace app

#endif
