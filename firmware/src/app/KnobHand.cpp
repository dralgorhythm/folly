#include "app/KnobHand.h"

#include <algorithm>

// What runs with the audio held: this file runs from flash, not from SDRAM with the panel's code (tools/pack_image.py,
// HELD_MOST).
namespace app {

bool KnobHand::place(int& slot, uint32_t& step) const {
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

KnobHand::What KnobHand::after() {
    const bool temp = temp_, rec = rec_;
    What w = Fine;
    uint8_t* p = reinterpret_cast<uint8_t*>(&pj_);
    const auto byPedal = [&](size_t off) {
        for (int i = 0; i < tp_.temp.n; ++i)
            if (tp_.temp.e[i].off == off) return true;
        return false;
    };
    const auto one = [&](size_t off, int wide, int was) {
        if (pedal_ && !byPedal(off)) return;   // the song's own write, in the middle
        if (w == NotKept) return;   // what follows from it, such as AUTO's CURVE, stays with it
        // a card came in the middle
        if (tp_.cards.moved != carded_ && tp_.cards.added(pj_, p + off)) return;
        SongKnob k;
        if (!knobAt(pj_, ground_, off, k)) {
            if (rec) w = NotKept;
            return;
        }
        if (!temp && tp_.temp.pedal)
            for (int i = 0; i < tp_.temp.n; ++i)
                if (tp_.temp.e[i].off == off && tp_.temp.e[i].put == was) was = tp_.temp.e[i].home;
        if (!temp && !knobs_.turned(k, (uint32_t)off, was, rec)) {
            w = Full;
            return;
        }
        if (rec) keep(k, valueAt(p + off, wide) - tp_.cards.added(pj_, p + off));
    };
    // a card may have moved the guard since the look
    if (tp_.cards.moved != looked_) turned(temp, rec);
    const size_t rest = parts::groundAt(ground_) + offsetof(Ground, rest);
    if ((!temp || rec) && tp_.pat == ground_ && kits_ == kits() && (tp_.songPlaying || tp_.draft.on)) {
        if (p[rest] != rest_) one(rest, 1, rest_);
        else if (!setup_) {   // a setup turn (a MODEL) stays, with what follows from it
            size_t k = 0;
            tempScope(ground_, kinds_, [&](size_t off, size_t len, int wide, bool) {
                eachChanged(was_ + k, p + off, len, wide,
                            [&](size_t b) { one(off + b, wide, valueAt(was_ + k + b, wide)); });
                k += len;
            });
        }
    }
    tempKept_ = tempKept_ || (temp && rec);
    tp_.knobs.turning = 0;
    return w;
}

SongKnob KnobHand::turnBack(bool again, Overlay& over) {
    if (again) moves.again();
    else moves.back();
    SongKnob name{};
    SongKnob done{core::kNoUnit, MoveKind::Energy, 0xff, 0xff};
    int slot;
    uint32_t step;
    const bool in = place(slot, step), song = in && !tp_.draft.on;
    moves.eachMoved([&](const SongMove& m) {
        name = knobOf(m);
        if (name == done) return;
        done = name;
        SongMove last;   // an earlier slot's stands, except a Ground's knob or one the song has set since
        const bool has = in && moves.now(name, last) &&
            (last.slot == slot || !(ofGround(name.kind) || (song && knobNow(pj_.moves, slot, name, step, true).moved)));
        knobs_.returned(name, tp_.pat, has ? &last.value : nullptr, song ? slot : -1, over);
    });
    return name;
}

void MoveTake::back() {
    const uint32_t w = lastWhen();
    int k = n_;
    for (int i = n_ - 1; i >= 0; --i)   // a knob turned again keeps its place
        if (when_[i] == w) {
            --k;
            std::rotate(s_ + i, s_ + i + 1, s_ + k + 1);
            std::rotate(when_ + i, when_ + i + 1, when_ + k + 1);
        }
    moved_ = n_ - k;
    n_ = k;
    gone_ += moved_;
    at_ = n_;
}

void MoveTake::again() {
    const uint32_t w = nextWhen();
    at_ = n_;
    while (gone_ && when_[n_] == w) {
        ++n_;
        --gone_;
    }
    moved_ = n_ - at_;
}

}   // namespace app
