// A kit swap on the bar line. The main loop stages the kit and posts LandKind::KitSwap; the sequencer lands it on the downbeat, so all sounds
// and effects change together. Stopped, the main loop lands it at once.
//
// Kept over a landing: each lane's MIDI channel, note and mute, the sound of a lane the kit has none for, and the offsets of cards on the
// table. A lane whose engine changes loses its engine locks: the interrupt clears them in the playing and the next Ground, the main loop in
// the rest (settleKitSwap), each under an AudioHold of its own. TEMP gives up its sounds and effects (tempVoid) but keeps the World knobs, the
// master and the key.
//
// The song's kits: a row slot can name a factory kit, a card kit or a saved one (RowSlot::kit, Project::rowKits). It is staged ahead
// (songKitStage) and lands on the slot's first bar line once ready. A missing kit plays the player's own sounds. Those wait in
// SongKitLog::home and return in a slot without a kit, or after STOP or the song's end once the last notes have died away.
// A knob turned meanwhile was turned on the song's kit, and reverts with it.
// Saves write the player's own, and UNDO reaches them. While a song's kit plays, no other kit or preset loads over it, and the locks of a
// lane whose engine it changed are not read.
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
// Kit `k` onto the project, clearing the engine locks of the lanes it changes the engine of in the Grounds that can play next. Returns
// those lanes. Bounded: ten sound copies, the effects, at most two lock-pool passes, the card table's moves.
DBOY_COLD inline LockLoss landKit(Project& pj, Transport& tp, const Kit& k, int lane = -1) {
    LockLoss lanes = kitEngineLanes(pj, k);
    if (lane >= 0) {   // one lane's sound alone (an alternate): what the hand turned on the others and the effects since it was staged stays
        lanes &= laneLoss(lane);
        tempVoid(tp.temp, nullptr, lane);
        knobsVoidLane(tp.knobs, lane);
        tp.cards.unbase(pj);
        putKitSound(pj.sounds[lane], k.sounds[lane]);
        lanes |= dropLaneEffects(pj, lane);   // (the hand may have put in the last one since)
    } else {
        tempVoid(tp.temp, &pj);   // (home first, and the cards' offsets off: a lane the kit has no sound for keeps its own)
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

// The hand gives lane `lane` another sound, a preset or an instrument: what TEMP and the song would bring home there was the old one's. The caller holds the audio.
DBOY_COLD inline void laneSoundGoes(Transport& tp, int lane) {
    tempVoid(tp.temp, nullptr, lane);
    knobsVoidLane(tp.knobs, lane);
}

// The kit part of the project: what a song's kit replaces, and what waits at home.
DBOY_COLD inline void putKitHome(Project& pj, const Kit& k) {   // (all ten, as they were: a lane that had none has none)
    for (int l = 0; l < cap::kLanes; ++l) putKitSound(pj.sounds[l], k.sounds[l]);
    copyMix(pj, k);
    pj.kit = k.kit;
}
DBOY_COLD inline void takeKitPart(const Project& pj, Kit& k) {
    memcpy(k.sounds, pj.sounds, sizeof k.sounds);
    copyMix(k, pj);
    k.kit = pj.kit;
}
// The staged kit is slot kit `kit` and becomes the song's. The player's own goes to its place if it is what sounds.
DBOY_COLD inline void songKitLand(Project& pj, Transport& tp, uint8_t kit) {
    SongKitLog& s = tp.songKit;
    tempVoid(tp.temp, s.on ? nullptr : &pj);
    if (!s.on) {
        tp.cards.unbase(pj);
        takeKitPart(pj, *s.home);
    }
    const Kit& k = *tp.kit.staged;
    LockLoss lanes = 0;
    for (int l = 0; l < cap::kLanes; ++l) if (kitHas(k, l)) lanes |= lockLoss(l, s.home->sounds[l], k.sounds[l]);
    s.lanes = lanes | putKitPart(pj, k, s.home);   // (not the last slot's kit's: a slot sounds the same wherever the song came from)
    tp.cards.rebase(pj);
    s.on = kit;
    s.moved = s.moved + 1;
}
// The player's own sounds and effects are back. False: they were on. (Or the main loop's, with the audio held)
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
// Slot kit `kit`'s name, null for the player's own or one this build lacks.
inline const char* slotKitName(const Project& pj, uint8_t kit) {
    if (kit >= kSlotKitNamed) return rowKitName(pj, kit);
    const FactoryKitDef* k = kit ? factoryKit(kit - 1) : nullptr;
    return k ? k->name : nullptr;
}
// The kit of the bank that slot kit `kit` names, null: not a named one, or the card has none of that name.
inline const Kit* slotKitOnCard(const Project& pj, const KitBank* bank, uint8_t kit) {
    const char* name = rowKitName(pj, kit);
    const int i = name && bank ? bank->find(name) : -1;
    return i >= 0 ? &bank->at(i) : nullptr;
}
// The kit the song wants next is staged, ahead of its bar line. Every pass, and before PLAY (`slot`: the one it will start on).
inline void songKitStage(const Project& pj, Transport& tp, int slot = -1) {
    KitSwapLog& ks = tp.kit;
    SongKitLog& s = tp.songKit;
    if (slot < 0 && !(tp.playing && tp.songPlaying)) return;
    if (!ks.staged || !s.home || !pj.rowLen || kitPending(ks)) return;
    int at = slot >= 0 ? slot : tp.rowNext == RowNext::Song ? tp.rowNextAt : tp.gstep < 0 ? tp.startRow : tp.playRow;   // (before the first step, playRow is the last run's)
    if (at < 0) at = 0;
    if (at >= pj.rowLen) return;
    uint8_t was = s.on;
    for (int n = 0; n < pj.rowLen; ++n) {   // (the slot playing, if its kit is still to come, else the next one that changes it)
        const int jump = tp.jumpTo;
        uint8_t want = pj.row[at].kit;
        const Kit* card = nullptr;
        if (want >= kSlotKitNamed) {   // (the sequencer reads the bit when it comes to the slot, and this has looked at every slot on the way there)
            card = slotKitOnCard(pj, s.bank, want);
            const uint8_t bit = (uint8_t)(1u << (want - kSlotKitNamed) % cap::kRowKits), m = s.missing;
            if (rowKitName(pj, want)) s.missing = card ? (uint8_t)(m & ~bit) : (uint8_t)(m | bit);   // (no name at all: the sounds go on, as for a kit this build lacks)
            if (!card) want = 0;
        }
        if (want && want != was) {
            // (a place in the list of names says which kit only in its own song: after another song, the staged kit's name does)
            const bool staged = !card || strncmp(ks.staged->name, card->name, sizeof(card->name)) == 0;
            if (want == s.ready && staged) return;
            if (want != s.asked || !staged) {
                s.ready = 0;
                s.asked = 0;
                std::atomic_signal_fence(std::memory_order_seq_cst);   // (the interrupt reads the kit only while it is marked)
                if (card) *ks.staged = *card;
                else if (!factoryKitInto(want - 1, *ks.staged)) return;   // (not a kit of this build's: what sounds goes on)
                s.asked = want;
                s.asks = (uint8_t)(s.asks + 1);
            }
            if (s.feeds && s.fed != s.asks) return;   // (its samples are still being read: it lands on the first bar line that finds them)
            std::atomic_signal_fence(std::memory_order_seq_cst);
            s.asked = 0;
            s.ready = want;
            return;
        }
        was = want;
        if (n == 0 && slot < 0 && jump >= 0 && jump < pj.rowLen) at = jump;
        else if (++at >= pj.rowLen) { if (!pj.rowLoop) return; at = 0; }
    }
}

// The locks that went with `lanes`' engines and effects, out of every Ground. (The two a landing cleared have none left: a skip)
inline void clearKitLocks(Project& pj, EngineControl& engine, LockLoss lanes) {
    if (lanes) for (Ground& g : pj.grounds) {
        const AudioHold hold(engine);   // (its pool shifts under the sequencer. A hold for each Ground: all sixteen in one miss blocks, #1874)
        clearEngineLocks(g, lanes);
    }
}

// The engine locks a landing left in the other Grounds: cleared once per landing. Call every tick (cheap when nothing landed).
inline void settleKitSwap(Project& pj, Transport& tp, EngineControl& engine) {
    KitSwapLog& k = tp.kit;
    const uint8_t landed = k.landed;
    if (k.settled == landed) return;
    clearKitLocks(pj, engine, k.engineLanes);   // (written before `landed`)
    k.settled = landed;
}

enum class KitPost : uint8_t {
    Landed,    // stopped: the kit is on now
    Posted,    // it lands on the grid's next line
    Waiting,   // another swap has not landed yet
    Full,      // the landing queue is full
};

// Kit `k` onto the project: at the next line of `grid` while the sequencer plays, at once when stopped. (Undo is the caller's: one
// snapshot of the project before this.) `lane`: that lane's sound alone lands (Landing::a = lane + 1; 0 the whole kit).
inline KitPost postKitSwap(Project& pj, Transport& tp, EngineControl& engine, const Kit& k, core::LandGrid grid = core::LandGrid::Bar, int lane = -1) {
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
    tp.songKit.ready = 0;   // (the song's is staged again after it)
    tp.songKit.asked = 0;
    std::atomic_signal_fence(std::memory_order_seq_cst);
    *ks.staged = k;   // (no swap waits: the interrupt does not read it)
    bool plays = false;
    for (const Sound& s : k.sounds) plays = plays || core::playsSample(s.engine);
    ks.unread = plays && tp.songKit.feeds;   // (where a card reads samples, it lands on the first line of its grid that finds them in memory)
    const uint8_t n = (uint8_t)(ks.posted + 1);
    ks.posted = n;    // (counted first: a landing is never seen before its count)
    if (!postLanding(tp, core::Landing{core::LandKind::KitSwap, grid, (uint8_t)(lane + 1), 0, n})) {
        ks.posted = (uint8_t)(n - 1);
        return KitPost::Full;
    }
    return KitPost::Posted;
}

}  // namespace app
