#pragma once
// A lane's own amp in songs, kits and presets from before the three slots: it becomes the AMP effect in one of them,
// first in the chain, with its step locks and the song's moves. GAIN at OWN keeps the amp's level and marks it as the
// sound's: another preset takes it out, SAVE puts it in the preset. The insert still plays for a lane whose slots are
// all taken, or in a song that holds all the effects it can.
#include "app/FxSettings.h"
#include "app/Kit.h"
#include "app/Model.h"
#include "app/SongMoves.h"
#include "core/Cold.h"

namespace app {

namespace old_amp {
constexpr int kWet = 0, kGain = 9, kOwnGain = 1;
constexpr int slotValue(int i) { return i + 1; }   // in the insert's order (fx/lane/Amp.cpp)

// Between the insert's 0..127 or choice and the slot's tenths of a percent or dB. The slot's MODEL has no OFF.
struct Span {
    int lo, wide;
};
inline Span span(const FxParamDef& d) { return {10 * (int)d.a, 10 * (int)(d.b - d.a)}; }
inline int16_t toSlot(int i, int v) {
    const FxParamDef& d = fxDef(FX_AMP, i);
    if (d.list) return (int16_t)(i == 0 ? v - 1 : v);
    const Span s = span(d);
    return (int16_t)(s.lo + (s.wide * v + 63) / 127);
}
inline int16_t fromSlot(int i, int v) {
    const FxParamDef& d = fxDef(FX_AMP, i);
    if (d.list) return (int16_t)(i == 0 ? v + 1 : v);
    const Span s = span(d);
    return (int16_t)(((v - s.lo) * 127 + s.wide / 2) / s.wide);
}
}   // namespace old_amp

// The record with the amp that came with the sound, not one chosen for the lane. -1: none.
inline int soundsAmp(const fx::lane::Settings& s) {
    for (int k = 0; k < cap::kLaneFx; ++k)
        if (s.rec[k].effect == core::unit::LaneAmp && s.rec[k].v[old_amp::kGain] == old_amp::kOwnGain) return k;
    return -1;
}

// Moves insert `amp` (kFxParams values) into `s` as the sound's amp and turns the insert off: where the sound's amp is,
// else first, in an empty record. An insert that is off takes the sound's amp out. Returns the record; -1: none (off,
// all three taken, or no `room` for one more effect: it stays an insert).
int ampToSlot(fx::lane::Settings& s, int16_t* amp, bool room = true);

// For a preset file. False: it has none.
inline bool ampFromSlot(const fx::lane::Settings& s, int16_t* amp) {
    const int at = soundsAmp(s);
    if (at < 0) return false;
    for (int i = 0; i < kFxParams; ++i) amp[i] = old_amp::fromSlot(i, s.rec[at].v[old_amp::slotValue(i)]);
    return true;
}

DBOY_COLD inline void oldAmpsMove(Project& pj) {
    for (int l = 0; l < cap::kLanes; ++l) {
        if (pj.fx.amp[l][0] == 0) continue;
        const int at = ampToSlot(pj.sounds[l].slots, pj.fx.amp[l], laneEffects(pj) < cap::kLaneFxRunning);
        if (at < 0) continue;
        for (Ground& g : pj.grounds)
            for (int i = 0; i < g.nLocks; ++i) {
                StepLock k = g.locks[i];
                const int row = k.key - kLockFx;
                if (k.pos / cap::kMaxSteps != l || row < 0 || row >= kFxLockRows || kFxLocks.view[row] != FX_AMP)
                    continue;
                const int value = kFxLocks.index[row];
                k.key = slotLockKey(at, old_amp::slotValue(value));
                k.value = old_amp::toSlot(value, k.value);
                int to = i;   // a step's locks stay in key order
                for (; to + 1 < g.nLocks && g.locks[to + 1].pos == k.pos && g.locks[to + 1].key < k.key; ++to)
                    g.locks[to] = g.locks[to + 1];
                g.locks[to] = k;
                if (to != i) --i;
            }
        for (int i = 0; i < pj.moves.n; ++i) {
            SongMove m = pj.moves.v[i];
            if (m.kind != MoveKind::Fx || m.unit != core::unit::FxAmp || m.at != l) continue;
            m.kind = MoveKind::Slot;
            m.unit = core::unit::LaneAmp;
            m.value = old_amp::toSlot(m.index, m.value);
            m.index = (uint8_t)(at * kSlotStride + old_amp::slotValue(m.index));
            movesCut(pj.moves, i, i + 1);
            moveSet(pj.moves, m);
            --i;
        }
    }
}

}   // namespace app
