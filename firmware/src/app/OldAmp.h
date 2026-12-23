#pragma once
// The amp a lane had of its own before it had three slots (FxSettings::amp), in songs, kits and presets from then: it becomes the AMP effect in one of
// them (#1240), first in the chain as it was, set to do what it did, with its step locks. GAIN at OWN keeps the amp's own level and marks it as the
// sound's: another preset takes it out again, and SAVE puts it in the preset. The insert still plays for a lane whose three slots are taken, and
// for one whose amp the song itself turns.
#include "app/FxParams.h"
#include "app/Model.h"
#include "core/Cold.h"

namespace app {

namespace old_amp {
constexpr int kWet = 0, kGain = 9, kOwnGain = 1;
constexpr int slotValue(int i) { return i + 1; }   // the insert's MODEL, DRIVE ... LEVEL are the slot's values 1..8, in the same order (fx/lane/Amp.cpp)

// Value `i` of the insert, stored as 0..127 or a choice, in the slot's units: tenths of a percent or of a dB (MODEL has no OFF there).
inline int16_t toSlot(int i, int v) {
    const FxParamDef& d = fxDef(FX_AMP, i);
    if (d.list) return (int16_t)(i == 0 ? v - 1 : v);
    const double x = fxReal(d, v) * 10.0;
    return (int16_t)(x < 0.0 ? x - 0.5 : x + 0.5);
}
inline int16_t fromSlot(int i, int v) {
    const FxParamDef& d = fxDef(FX_AMP, i);
    if (d.list) return (int16_t)(i == 0 ? v + 1 : v);
    return (int16_t)(((double)v * 0.1 - d.a) / (d.b - d.a) * 127.0 + 0.5);
}
}  // namespace old_amp

// The record that holds the amp that came with the sound, not one chosen for the lane. -1: none.
inline int soundsAmp(const fx::lane::Settings& s) {
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (s.rec[k].effect == core::unit::LaneAmp && s.rec[k].v[old_amp::kGain] == old_amp::kOwnGain) return k;
    return -1;
}

// Insert `amp` (kFxParams values) as the sound's amp among `s`, and off as an insert: where the sound's amp is already, else first of all, in an
// empty record. An insert that is off takes the sound's amp out. The record it went to; -1: none (off, or all three hold something: then it stays an insert).
DBOY_COLD inline int ampToSlot(fx::lane::Settings& s, int16_t* amp) {
    int at = soundsAmp(s);
    if (amp[0] == 0) {
        if (at >= 0) s.rec[at] = {};
        return -1;
    }
    if (at < 0) {
        for (at = 0; at < cap::kLaneFx && s.rec[at].effect != core::kNoUnit;) ++at;
        if (at == cap::kLaneFx) return -1;
        int place = 0;
        while (s.places()[place] != at) ++place;
        for (; place > 0; --place) s.swap(place, place - 1);
    }
    fx::lane::Record r = {};
    r.effect = core::unit::LaneAmp;
    r.v[old_amp::kWet] = 1000;   // count-ok: thousandths
    r.v[old_amp::kGain] = old_amp::kOwnGain;
    for (int i = 0; i < kFxParams; ++i) {
        r.v[old_amp::slotValue(i)] = old_amp::toSlot(i, amp[i]);
        amp[i] = (int16_t)fxDefault(FX_AMP, i);
    }
    s.rec[at] = r;
    return at;
}

// The sound's amp in the insert's values, for a preset file. False: it has none.
inline bool ampFromSlot(const fx::lane::Settings& s, int16_t* amp) {
    const int at = soundsAmp(s);
    if (at < 0) return false;
    for (int i = 0; i < kFxParams; ++i) amp[i] = old_amp::fromSlot(i, s.rec[at].v[old_amp::slotValue(i)]);
    return true;
}

// Every lane of a song or a kit, as it loads.
DBOY_COLD inline void oldAmpsMove(Project& pj) {
    for (int l = 0; l < cap::kLanes; ++l) {
        if (pj.fx.amp[l][0] == 0) continue;
        bool turned = false;
        for (int i = 0; i < pj.moves.n; ++i) turned = turned || (pj.moves.v[i].kind == MoveKind::Fx && pj.moves.v[i].unit == core::unit::FxAmp && pj.moves.v[i].at == l);
        const int at = turned ? -1 : ampToSlot(pj.sounds[l].slots, pj.fx.amp[l]);
        if (at < 0) continue;
        for (Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                StepLock k = g.locks[i];
                const int row = k.key - kLockFx;
                if (k.pos / cap::kMaxSteps != l || row < 0 || row >= kFxLockRows || kFxLocks.view[row] != FX_AMP) continue;
                const int value = kFxLocks.index[row];
                k.key = slotLockKey(at, old_amp::slotValue(value));
                k.value = old_amp::toSlot(value, k.value);
                int to = i;   // in key order among its step's: a slot's keys come last
                for (; to + 1 < g.nLocks && g.locks[to + 1].pos == k.pos && g.locks[to + 1].key < k.key; ++to) g.locks[to] = g.locks[to + 1];
                g.locks[to] = k;
                if (to != i) --i;   // (another lock stands here now)
            }
    }
}

}  // namespace app
