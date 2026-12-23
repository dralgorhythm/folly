// The hand on a knob while the song plays (N3b; design 13.1): what a turn changed, told apart from what the song and the cards moved meanwhile, held
// by the song until the next slot, and with REC on kept in the take (app/SongMoves.h MoveTake). The main loop's side of app/SongKnobs.h.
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
    uint8_t round() const { return round_; }   // Transport::songRound the moves are of (moves.count() > 0)

    // Where a change made now is in the song: at the step line that comes next. False: the song is not what plays (a Ground cut in by hand).
    bool place(int& slot, uint32_t& step) const {
        int times, pass, ground;
        if (tp_.draft.on) {
            slot = tp_.draft.n - 1;
            const RowSlot& r = tp_.draft.slots[slot];
            ground = r.ground, times = r.times, pass = times - 1;
        } else {
            slot = tp_.playRow;
            if (!tp_.songPlaying || tp_.songAside || tp_.rowNext != RowNext::None || slot >= pj_.rowLen) return false;
            ground = pj_.row[slot].ground, times = pj_.row[slot].times, pass = times - tp_.repLeft;
        }
        const uint32_t len = (uint32_t)pj_.grounds[ground].bars * cap::kStepsPerBar;
        step = (uint32_t)(pass > 0 ? pass : 0) * len + tp_.pstep;
        return step < (uint32_t)times * len;
    }

    // Round a turn: `before` it, and `after` it with the audio held. Between them the song moves no knob.
    // `when`: the gesture (Undo::opened).
    DBOY_COLD void before(uint32_t when) {
        when_ = when;
        tp_.knobs.turning = 1;
        __atomic_thread_fence(__ATOMIC_SEQ_CST);
        ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
        samplers_ = tempSamplers(pj_);
        rest_ = pj_.grounds[ground_].rest;
        guard_ = Temp::guardHash(pj_, ground_, samplers_);
        carded_ = tp_.cards.moved;
        kits_ = kits();
        const uint8_t* p = reinterpret_cast<const uint8_t*>(&pj_);
        size_t k = 0;
        tempScope(ground_, samplers_, [&](size_t off, size_t len, int, bool) { memcpy(was_ + k, p + off, len); k += len; });
    }
    // The turn is made, the audio not held yet. `temp`: a held TEMP took it (its values go home by themselves). `rec`: the take keeps it. TEMP's alone is
    // nothing to look for here. Did it leave the guard alone? That is a pass over most of a Ground, so not one to make the audio wait for.
    DBOY_COLD void turned(bool temp, bool rec) {
        temp_ = temp;
        rec_ = rec;
        looked_ = tp_.cards.moved;
        setup_ = (!temp || rec) && Temp::guardHash(pj_, ground_, samplers_) != guard_;
    }
    // Then, with the audio held
    DBOY_COLD What after() {
        const bool temp = temp_, rec = rec_;
        What w = Fine;
        uint8_t* p = reinterpret_cast<uint8_t*>(&pj_);
        const auto one = [&](size_t off, int wide, int was) {
            if (w == NotKept) return;   // (what follows from it, such as AUTO's CURVE, stays with it)
            if (tp_.cards.moved != carded_ && tp_.cards.added(pj_, p + off)) return;   // (a card came in the middle of it: whose change it is, nobody can say)
            SongKnob k;
            if (!knobAt(pj_, ground_, off, k)) { if (rec) w = NotKept; return; }
            if (!temp && tp_.temp.pedal)   // (taken from a pedal: home is where the pedal had it from)
                for (int i = 0; i < tp_.temp.n; ++i) if (tp_.temp.e[i].off == off && tp_.temp.e[i].put == was) was = tp_.temp.e[i].home;
            if (!temp && !knobs_.turned(k, (uint32_t)off, was, rec)) { w = Full; return; }
            if (rec) keep(k, valueAt(p + off, wide) - tp_.cards.added(pj_, p + off));
        };
        if (tp_.cards.moved != looked_) turned(temp, rec);   // (a card came between the look and the hold, and may have moved the guard)
        const size_t rest = parts::groundAt(ground_) + offsetof(Ground, rest);
        if ((!temp || rec) && tp_.pat == ground_ && kits_ == kits() && (tp_.songPlaying || tp_.draft.on)) {
            if (p[rest] != rest_) one(rest, 1, rest_);
            else if (!setup_) {   // (a setup turn, such as a MODEL, stays, and what follows from it too)
                size_t k = 0;
                tempScope(ground_, samplers_, [&](size_t off, size_t len, int wide, bool) {
                    eachChanged(was_ + k, p + off, len, wide, [&](size_t b) { one(off + b, wide, valueAt(was_ + k + b, wide)); });
                    k += len;
                });
            }
        }
        tempKept_ = tempKept_ || (temp && rec);
        tp_.knobs.turning = 0;
        return w;
    }
    // The last gesture of turns in the take goes, or comes back (`again`): each of its knobs is where the take has it now, else the song's or home. A knob
    // TEMP turned is home by itself. Audio held. Returns the knob it was of.
    DBOY_COLD SongKnob turnBack(bool again, Overlay& over) {
        if (again) moves.again();
        else moves.back();
        SongKnob name{};
        SongKnob done{core::kNoUnit, MoveKind::Energy, 0xff, 0xff};   // (no knob's)
        int slot;
        uint32_t step;
        const bool in = place(slot, step), song = in && !tp_.draft.on;
        moves.eachMoved([&](const SongMove& m) {
            name = knobOf(m);
            if (name == done) return;
            done = name;
            SongMove last;   // (a slot before this one: it is still there, but for a Ground's knob and one the song has set since)
            const bool has = in && moves.now(name, last) && (last.slot == slot || !(ofGround(name.kind) || (song && knobNow(pj_.moves, slot, name, step, true).moved)));
            knobs_.returned(name, tp_.pat, has ? &last.value : nullptr, song ? slot : -1, over);
        });
        return name;
    }
    // A TEMP hold the take has turns of has landed: they go home in the song too, at once or, a listen's DEPTH that glides, over a beat.
    DBOY_COLD void tempWatch() {
        if (tp_.temp.landed == landed_) return;
        landed_ = tp_.temp.landed;
        homes(true, 1);   // (the line it landed on has been read)
    }
    // A pedal is about to let go of what it holds, at once.
    DBOY_COLD void pedalRests(bool rec) { homes(rec, 0); }

   private:
    void homes(bool rec, uint32_t read) {   // what TEMP holds goes home in the take, if the take has it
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

    uint32_t kits() const { return tp_.songKit.moved + tp_.kit.landed; }   // (one that came in the middle of a turn: every knob is another's)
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
    bool temp_ = false, rec_ = false, setup_ = false;   // turned(): what it was told, and whether the turn moved the guard
    uint32_t samplers_ = 0, guard_ = 0, kits_ = 0, when_ = 0;
    uint8_t rest_ = 0, carded_ = 0, looked_ = 0, round_ = 0, landed_ = 0;
    bool tempKept_ = false;
    alignas(2) uint8_t was_[kTempScopeBytes];   // count-ok: an alignment. The scope as the turn found it
};

}  // namespace app
