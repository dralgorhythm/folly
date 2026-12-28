// A kit swap on the bar line. The main loop stages the kit and posts LandKind::KitSwap; the sequencer lands it.
// Stopped, the main loop lands it at once.
// Kept: each lane's MIDI channel, note and mute, the sound of a lane the kit has none for, and the offsets of cards on
// the table. A lane whose engine changes loses its engine locks: the interrupt clears them in the playing and the next
// Ground, the main loop in the rest (settleKitSwap), each under its own AudioHold.
// A row slot's kit (RowSlot::kit) is staged ahead (songKitStage) and lands on the slot's first bar line once ready. The
// player's own sounds wait in SongKitLog::home, for a slot without a kit and for after the song, once the last notes
// have died away. A knob turned on the song's kit reverts with it; saves and UNDO work on the player's own. Meanwhile
// no other kit or preset loads, and the locks of a lane whose engine it changed are not read.
// Header-only: the landing half inlines into the sequencer.
#pragma once
#include <stdint.h>

#include <atomic>

#include "app/FactoryKits.h"
#include "app/Kit.h"
#include "app/Landings.h"
#include "app/Temp.h"
#include "app/Transport.h"
#include "app/roles/EngineControl.h"
#include "core/Cold.h"

namespace app {

// ---- the audio interrupt (Sequencer::kitLand), or the main loop under an AudioHold
// Clears the engine locks of lanes whose engine changes, in the Grounds that can play next, and returns those lanes.
// Bounded: ten sound copies, the effects, two lock-pool passes, the card table's moves.
DBOY_COLD inline LockLoss landKit(Project& pj, Transport& tp, const Kit& k, int lane = -1) {
    LockLoss lanes = kitEngineLanes(pj, k);
    // one lane's sound only (an alternate): other lanes may have been edited since it was staged
    if (lane >= 0) {
        lanes &= laneLoss(lane);
        tempVoid(tp.temp, nullptr, lane);
        knobsVoidLane(tp.knobs, lane);
        tp.cards.unbase(pj);
        putKitSound(pj.sounds[lane], k.sounds[lane]);
        lanes |= dropLaneEffects(pj, lane);   // the lane's last effect may have been added by hand since
    } else {
        // home first, and the cards' offsets off: a lane the kit has no sound for keeps its own
        tempVoid(tp.temp, &pj);
        tp.cards.unbase(pj);
        lanes |= putKitPart(pj, k);
    }
    tp.cards.rebase(pj);
    if (lanes) {
        const int pat = tp.pat < kGrounds ? tp.pat : 0, next = tp.nextPat;
        clearEngineLocks(pj.grounds[pat], lanes);
        if (next >= 0 && next < kGrounds && next != pat) clearEngineLocks(pj.grounds[next], lanes);
    }
    return lanes;
}

// Call under AudioHold before lane `lane` gets another sound by hand: what TEMP and the song would bring home belongs
// to the old one.
DBOY_COLD inline void laneSoundGoes(Transport& tp, int lane) {
    tempVoid(tp.temp, nullptr, lane);
    knobsVoidLane(tp.knobs, lane);
}

DBOY_COLD inline void putKitHome(Project& pj, const Kit& k) {
    for (int l = 0; l < cap::kLanes; ++l) putKitSound(pj.sounds[l], k.sounds[l]);
    copyMix(pj, k);
    pj.kit = k.kit;
}
DBOY_COLD inline void takeKitPart(const Project& pj, Kit& k) {
    memcpy(k.sounds, pj.sounds, sizeof k.sounds);
    copyMix(k, pj);
    k.kit = pj.kit;
}
// Lands the staged kit as slot kit `kit`, first keeping the player's own sounds in `home` if they are on.
DBOY_COLD inline void songKitLand(Project& pj, Transport& tp, uint8_t kit) {
    SongKitLog& s = tp.songKit;
    tempVoid(tp.temp, s.on ? nullptr : &pj);
    if (!s.on) {
        tp.cards.unbase(pj);
        takeKitPart(pj, *s.home);
    }
    const Kit& k = *tp.kit.staged;
    LockLoss lanes = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        if (kitHas(k, l)) lanes |= lockLoss(l, s.home->sounds[l], k.sounds[l]);
    // from home, not from the last slot's kit: a slot sounds the same wherever the song came from
    s.lanes = lanes | putKitPart(pj, k, s.home);
    tp.cards.rebase(pj);
    s.on = kit;
    s.moved = s.moved + 1;
}
// False: the player's own were on. Audio interrupt, or main loop under AudioHold.
DBOY_COLD inline bool songKitHome(Project& pj, Transport& tp) {
    SongKitLog& s = tp.songKit;
    if (!s.on) return false;
    tempVoid(tp.temp);
    putKitHome(pj, *s.home);
    tp.cards.rebase(pj);
    s.lanes = 0;
    s.on = 0;
    s.moved = s.moved + 1;
    return true;
}

// ---- the main loop
// Null: the player's own, or one this build lacks.
inline const char* slotKitName(const Project& pj, uint8_t kit) {
    if (kit >= kSlotKitNamed) return rowKitName(pj, kit);
    const FactoryKitDef* k = kit ? factoryKit(kit - 1) : nullptr;
    return k ? k->name : nullptr;
}
// Null: not a named one, or not on the card.
inline const Kit* slotKitOnCard(const Project& pj, const KitBank* bank, uint8_t kit) {
    const char* name = rowKitName(pj, kit);
    const int i = name && bank ? bank->find(name) : -1;
    return i >= 0 ? &bank->at(i) : nullptr;
}
// Stages the kit the song wants next. Call every pass, and before PLAY with `slot`, the one it will start on.
inline void songKitStage(const Project& pj, Transport& tp, int slot = -1) {
    KitSwapLog& ks = tp.kit;
    SongKitLog& s = tp.songKit;
    if (slot < 0 && !(tp.playing && tp.songPlaying)) return;
    if (!ks.staged || !s.home || !pj.rowLen || kitPending(ks)) return;
    // before the first step, playRow is the last run's
    int at = slot >= 0 ? slot : tp.rowNext == RowNext::Song ? tp.rowNextAt : tp.gstep < 0 ? tp.startRow : tp.playRow;
    if (at < 0) at = 0;
    if (at >= pj.rowLen) return;
    uint8_t was = s.on;
    for (int n = 0; n < pj.rowLen; ++n) {
        const int jump = tp.jumpTo;
        uint8_t want = pj.row[at].kit;
        const Kit* card = nullptr;
        // the sequencer reads the bit at the slot; by then every slot on the way has been looked at here
        if (want >= kSlotKitNamed) {
            card = slotKitOnCard(pj, s.bank, want);
            const uint8_t bit = (uint8_t)(1u << (want - kSlotKitNamed) % cap::kRowKits), m = s.missing;
            // a free name: the sounds go on, as for a kit this build lacks
            if (rowKitName(pj, want)) s.missing = card ? (uint8_t)(m & ~bit) : (uint8_t)(m | bit);
            if (!card) want = 0;
        }
        if (want && want != was) {
            // The same number can mean another kit in another song: compare the staged kit's name too.
            const bool staged = !card || strncmp(ks.staged->name, card->name, sizeof(card->name)) == 0;
            if (want == s.ready && staged) return;
            if (want != s.asked || !staged) {
                s.ready = 0;
                s.asked = 0;
                // the interrupt reads the kit only while it is marked
                std::atomic_signal_fence(std::memory_order_seq_cst);
                if (card) *ks.staged = *card;
                // a kit this build lacks
                else if (!factoryKitInto(want - 1, *ks.staged)) return;
                s.asked = want;
                s.asks = (uint8_t)(s.asks + 1);
            }
            // its samples are still being read
            if (s.feeds && s.fed != s.asks) return;
            std::atomic_signal_fence(std::memory_order_seq_cst);
            s.asked = 0;
            s.ready = want;
            return;
        }
        was = want;
        if (n == 0 && slot < 0 && jump >= 0 && jump < pj.rowLen) at = jump;
        else if (++at >= pj.rowLen) {
            if (!pj.rowLoop) return;
            at = 0;
        }
    }
}

inline void clearKitLocks(Project& pj, EngineControl& engine, LockLoss lanes) {
    if (lanes)
        for (Ground& g : pj.grounds) {
            // the pool shifts under the sequencer. A hold for each Ground: all sixteen in one miss blocks
            const AudioHold hold(engine);
            clearEngineLocks(g, lanes);
        }
}

// Call every tick. Clears, once per landing, the engine locks it left in the other Grounds.
inline void settleKitSwap(Project& pj, Transport& tp, EngineControl& engine) {
    KitSwapLog& k = tp.kit;
    const uint8_t landed = k.landed;
    if (k.settled == landed) return;
    clearKitLocks(pj, engine, k.engineLanes);   // written before `landed`
    k.settled = landed;
}

enum class KitPost : uint8_t {
    Landed,   // stopped
    Posted,
    Waiting,   // another swap has not landed yet
    Full,   // the landing queue is
};

// On the next line of `grid` while playing, at once when stopped. The caller must take the UNDO snapshot first. `lane`:
// only that lane's sound (Landing::a = lane + 1; 0 the whole kit).
inline KitPost postKitSwap(Project& pj, Transport& tp, EngineControl& engine, const Kit& k,
                           core::LandGrid grid = core::LandGrid::Bar, int lane = -1) {
    KitSwapLog& ks = tp.kit;
    if (kitPending(ks)) return KitPost::Waiting;
    settleKitSwap(pj, tp, engine);
    if (!tp.playing || !ks.staged) {
        LockLoss lanes;
        {
            const AudioHold hold(engine);
            lanes = landKit(pj, tp, k);
        }
        clearKitLocks(pj, engine, lanes);
        return KitPost::Landed;
    }
    tp.songKit.ready = 0;   // the song's is staged again after it
    tp.songKit.asked = 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    *ks.staged = k;   // no swap waits: the interrupt does not read it
    bool plays = false;
    for (const Sound& s : k.sounds) plays = plays || core::playsSample(s.engine);
    // where a card reads samples, it lands on the first line of its grid that finds them in memory
    ks.unread = plays && tp.songKit.feeds;
    const uint8_t n = (uint8_t)(ks.posted + 1);
    ks.posted = n;   // counted first: a landing is never seen before its count
    if (!postLanding(tp, core::Landing{core::LandKind::KitSwap, grid, (uint8_t)(lane + 1), 0, n})) {
        ks.posted = (uint8_t)(n - 1);
        return KitPost::Full;
    }
    return KitPost::Posted;
}

}   // namespace app
