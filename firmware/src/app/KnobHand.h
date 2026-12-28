// The hand on a knob while the song plays: tells a turn from what the song and the cards moved, holds it until the next
// slot, and with REC on keeps it in the take (MoveTake). The main loop's side of app/SongKnobs.h.
#pragma once
#include <stdint.h>
#include <string.h>

#include "app/SongKnobs.h"
#include "app/SongMoves.h"
#include "app/Temp.h"
#include "app/Transport.h"
#include "core/Capacity.h"
#include "core/Cold.h"

namespace app {

class KnobHand {
   public:
    enum What : uint8_t { Fine, NotKept, Full };
    KnobHand(Project& pj, Transport& tp) : pj_(pj), tp_(tp), knobs_(pj, tp.knobs, tp.cards) {}

    MoveTake moves;
    SongKnobs& knobs() { return knobs_; }
    uint8_t round() const { return round_; }   // the Transport::songRound the moves are of; needs moves.count() > 0

    // The next step line. False: the song is not what plays (a Ground cut in by hand).
    bool place(int& slot, uint32_t& step) const;

    // Around a turn call before(), turned(), then after() under AudioHold: until then the song moves no knob.
    // `when`: the gesture (Undo::opened). `pedal`: MORPH's own move: only knobs, so the guard is not checked.
    DBOY_COLD void before(uint32_t when, bool pedal) {
        when_ = when;
        tp_.knobs.turning = 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
        kinds_ = tempKinds(pj_);
        rest_ = pj_.grounds[ground_].rest;
        pedal_ = pedal;
        guard_ = pedal ? 0 : Temp::guardHash(pj_, ground_, kinds_);
        carded_ = tp_.cards.moved;
        kits_ = kits();
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj_);
        size_t k = 0;
        tempScope(ground_, kinds_, [&](size_t off, size_t len, int, bool) {
            memcpy(was_ + k, p + off, len);
            k += len;
        });
    }
    // Call without AudioHold: the guard check is too long to hold the audio. `temp`: a held TEMP took the turn (its
    // values go home by themselves). `rec`: the take keeps it.
    DBOY_COLD void turned(bool temp, bool rec) {
        temp_ = temp;
        rec_ = rec;
        looked_ = tp_.cards.moved;
        setup_ = !pedal_ && (!temp || rec) && Temp::guardHash(pj_, ground_, kinds_) != guard_;
    }
    // Call under AudioHold.
    What after();
    // Takes the take's last gesture away, or brings it back (`again`): each knob goes where the take has it now, else
    // to the song's value or home. Call under AudioHold. Returns the knob it was of.
    SongKnob turnBack(bool again, Overlay& over);
    // Call every pass: a TEMP hold's turns, once it has landed, go home in the song too, at once or, a gliding DEPTH,
    // over a beat.
    DBOY_COLD void tempWatch() {
        if (tp_.temp.landed == landed_) return;
        landed_ = tp_.temp.landed;
        homes(true, 1);   // the line it landed on has been read
    }
    // Call before a pedal lets go of what it holds.
    DBOY_COLD void pedalRests(bool rec) { homes(rec, 0); }

   private:
    void homes(bool rec, uint32_t read) {   // what TEMP holds goes home in the take
        if (!tempKept_) return;
        tempKept_ = false;
        if (!rec) return;
        int slot;
        uint32_t step;
        if (!place(slot, step)) return;
        step = step > read ? step - read : 0;
        for (int i = 0; i < tp_.temp.n; ++i) {
            const TempEdit& e = tp_.temp.e[i];
            SongKnob k;
            if (!tempMine(pj_, tp_.temp, e) || !knobAt(pj_, ground_, e.off, k)) continue;
            const void* at = reinterpret_cast<const uint8_t*>(&pj_) + e.off;
            const int add = tp_.cards.added(pj_, at);
            if (e.glide && tp_.temp.gliding) put(slot, step, k, valueAt(at, e.wide) - add);
            const bool glides = e.glide && tp_.temp.gliding;
            put(slot, glides ? step + cap::kStepsPerBeat : step, k, e.home - add, !glides);
        }
    }

    // a kit in the middle of a turn: every knob is another's
    uint32_t kits() const { return tp_.songKit.moved + tp_.kit.landed; }
    void keep(const SongKnob& k, int value) {
        int slot;
        uint32_t step;
        if (place(slot, step)) put(slot, step, k, value);
    }
    void put(int slot, uint32_t step, const SongKnob& k, int value, bool jump = false) {
        round_ = tp_.songRound;
        moves.turned(slot, step, k, value, when_, jump);
    }

    Project& pj_;
    Transport& tp_;
    SongKnobs knobs_;
    int ground_ = 0;
    // what turned() was told; setup_: the turn moved the guard
    bool temp_ = false, rec_ = false, setup_ = false, pedal_ = false;
    uint32_t kinds_ = 0, guard_ = 0, kits_ = 0, when_ = 0;
    uint8_t rest_ = 0, carded_ = 0, looked_ = 0, round_ = 0, landed_ = 0;
    bool tempKept_ = false;
    alignas(2) uint8_t was_[kTempScopeBytes];   // the scope as the turn found it
};

}   // namespace app
