// The song without its performers. A card on the table and a held TEMP write what they do into the song itself, so what is in memory can be the
// song plus what is being played on it. What is kept is the song alone:
//   copyClean        a save, the work file and the edit mark take a copy, and on the copy TEMP's values, the cards and the song row's mutes and kit go home. What plays
//                    does not move, and the cards stay down.
//   performersHome   a load, a new song and the undo of a load: here TEMP and the cards go home in memory, the table is cleared and no change
//                    waits for a bar line any more, so nothing of the old song reaches the next one.
// For any value: own is the song's; home is own plus the cards; what plays is home, or what TEMP turned it to. Cards measure what they add at home
// (Cards.h), and TEMP's log holds home (Temp.h, TempOverlay), whichever came first. So TEMP goes home first, then the cards.
#pragma once
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/KitSwap.h"
#include "app/Model.h"
#include "app/Temp.h"
#include "app/Transport.h"
#include "app/roles/EngineControl.h"
#include "core/Cold.h"
#include "core/Probe.h"

namespace app {

// Something is on the song that is not the player's own: a copy of it is cleaned first (copyClean)
inline bool performing(const Transport& tp) { return tp.cards.any() || tp.knobs.n || tempAway(tp.temp) || tp.temp.gliding || tp.songKit.on; }   // (a slot's kit rings on after STOP)

// What a performer may move in a Ground: the one list. A card or TEMP that writes another field of a Ground adds it here (test_performers.cpp
// lands every card in the middle of a copy and says so). Everything before the Grounds in a Project is read again whole.
inline void copyPerformed(Ground& to, const Ground& from) {
    memcpy(to.lanes, from.lanes, sizeof(Ground::lanes));
    memcpy(to.worlds, from.worlds, sizeof(Ground::worlds));
    to.rest = from.rest;
    to.swing = from.swing;
    to.prog = from.prog;   // (the harmony cards: a save as one landed kept its chords for good)
}

DBOY_COLD inline void copyClean(const Project& pj, const Transport& tp, EngineControl& engine, Project& out) {
    const auto grounds = [&tp] {   // the ones a performer can be on
        uint32_t m = tp.pat < kGrounds ? 1u << tp.pat : 0;
        for (int s = 0; s < kTableSlots; ++s) if (tp.cards.idAt((CardSlot)s)) m |= 1u << tp.cards.slot((CardSlot)s).ground;
        for (int i = 0; i < tp.knobs.n; ++i) if (ofGround(tp.knobs.k[i].knob.kind)) m |= 1u << parts::groundOf(tp.knobs.k[i].off);
        return m;
    };
    uint32_t moved = grounds();
    out = pj;
    {
        const AudioHold hold(engine);   // (some 4 KB: a ramp or a landing may have come since the big copy began, so what performers move is read again, with their logs)
        moved |= grounds();
        memcpy((void*)&out, &pj, parts::kSoundsTo);
        out.kit = pj.kit;
        for (; moved; moved &= moved - 1) {
            const int g = __builtin_ctz(moved);
            copyPerformed(out.grounds[g], pj.grounds[g]);
        }
        tempHome(out, tp.temp);
        CardTable t = tp.cards;
        knobsHome(out, tp.knobs, t);
        if (tp.songKit.on) putKitHome(out, *tp.songKit.home);
    }
    for (int g = 0; g < kGrounds; ++g) fitBars(out, g, barsToFit(out, g));   // (what a card or TEMP kept from it: Ui::fitGround does the song's own once they are gone)
}

inline void tempOver(TempLog& t) {   // nothing held, nothing to take home
    t.replaced = (uint8_t)(t.replaced + 1);
    t.n = 0;
    t.worlds = 0;
    t.held = t.pedal = 0;
    t.gliding = 0;
    t.landed = t.posted;
}

// A TEMP hold ends here and now, everything it moved at home. Stopped only.
DBOY_COLD inline void tempEnds(Project& pj, Transport& tp, EngineControl& engine) {
    const AudioHold hold(engine);
    tempHome(pj, tp.temp);
    tempOver(tp.temp);
}

// Another song is in memory, or about to be: no change waits for its bar line any more, and TEMP has nothing to take home. Audio held.
DBOY_COLD inline void landingsGone(Transport& tp) {
    tempOver(tp.temp);
    tp.kit.engineLanes = 0;
    tp.kit.landed = tp.kit.posted;
    tp.kit.settled = tp.kit.posted;
    for (int l = 0; l < kLanes; ++l) tp.muteFlips[l] = tp.muteLanded[l];
    tp.drops = (uint8_t)(tp.drops + 1);
}

// Stopped only: nothing is posted from here to the sequencer's next block, which lets go of what it holds (Transport::drops).
DBOY_COLD inline void performersHome(Project& pj, Transport& tp, EngineControl& engine) {
    settleKitSwap(pj, tp, engine);
    const AudioHold hold(engine);
    tempHome(pj, tp.temp);
    knobsHome(pj, tp.knobs, tp.cards);
    tp.knobs.n = 0;
    songKitHome(pj, tp);
    songMutesHome(tp);
    landingsGone(tp);
}

// ---- the audio interrupt's side: what the sequencer lands and steps
class Performers final : public TempOverlay {
   public:
    Performers(Project& pj, Transport& tp) : TempOverlay(pj, tp.temp, tp.pat), tp_(tp), knobs_(pj, tp.knobs, tp.cards) {}
    int add(void* at, int wide, int d, int lo, int hi) override {
        const int did = TempOverlay::add(at, wide, d, lo, hi);
        if (tp_.knobs.n) knobs_.carded(at, did);
        return did;
    }
    void swapWorlds(Ground& g) override {
        TempOverlay::swapWorlds(g);
        knobs_.worldsSwapped(g);
    }
    void setProbe(core::ProbeSink sink, void* ctx) { probe_ = sink; probeCtx_ = ctx; }

    // A card lands and lifts on its step line, like any change; a ramp steps and a spent LIFE lifts at each step line, before that line's
    // landings, so a card's steps count from the line after it landed and a lift plays from the line it falls on. `hits`: each lane's in the last bar.
    // `song`: the row's card, nobody's gesture (UNDO takes what it moves with the last one, as a spent LIFE). False: nothing changed.
    DBOY_COLD bool cardLand(core::Tick t, const core::Landing& l, const uint16_t* hits, bool song) {
        CardTable& c = tp_.cards;
        if (l.kind == core::LandKind::CardLand) {
            CardDef own;
            const CardDef* d = cardOf(pj_, l.v, own);
            if (!d) return false;
            if (c.land(pj_, l.v, ctx(song ? l.a | kSongsCard : l.a, hits))) {
                if (!song) tp_.landed = tp_.landed + 1;
                probe(core::ProbeKind::CardLand, t, (int)d->slot, l.v >> 8, l.v & 0xff);
                return true;
            }
            // nothing for it to change here: the table is as it was, and the panel says so (the card stays in the hand)
            if (song) return false;
            tp_.cardRefused = l.v;
            tp_.cardRefusals = tp_.cardRefusals + 1;
            return false;
        }
        if (l.a >= kTableSlots) return false;
        if (song && !c.isSongs((CardSlot)l.a)) { c.songForget((CardSlot)l.a); return false; }   // (a card a hand put down is not the song's to lift)
        const uint16_t id = l.v ? l.v : c.idAt((CardSlot)l.a);
        if (id != c.idAt((CardSlot)l.a)) {   // the card it names is not the one on top by now: under another it goes from there, gone it is nobody's
            if (!c.uncover((CardSlot)l.a, id)) return false;
        } else if (!c.lift(pj_, (CardSlot)l.a, ctx(c.slot((CardSlot)l.a).coveredSel, hits))) return false;
        if (!song) tp_.landed = tp_.landed + 1;
        probe(core::ProbeKind::CardLift, t, l.a, id >> 8, id & 0xff);
        return true;
    }
    // The knobs the song holds (app/SongKnobs.h)
    SongKnobs& knobs() { return knobs_; }
    // The song stops: its cards, its mutes and its knobs go home.
    DBOY_COLD void songGoes(core::Tick t, const uint16_t* hits) {
        tp_.cards.songGoes(pj_, ctx(0, hits), [&](int s, uint16_t id) { probe(core::ProbeKind::CardLift, t, s, id >> 8, id & 0xff); });
        songMutesHome(tp_);
        knobs_.leave(*this);
    }
    __attribute__((noinline)) void cardsMove(core::Tick t, uint32_t place, const uint16_t* hits) {
        CardTable& c = tp_.cards;
        uint16_t was[kTableSlots];
        for (int s = 0; s < kTableSlots; ++s) was[s] = c.idAt((CardSlot)s);
        for (uint32_t b = c.step(pj_, place, ctx(0, hits)); b; b &= b - 1) {
            const int s = __builtin_ctz(b);
            probe(core::ProbeKind::CardLift, t, s, was[s] >> 8, was[s] & 0xff);
        }
    }

    // A TEMP release lands on tick t: the log's values home. GLIDE (l.a): the listen points take `beat` samples from `clock` (0: not running, all jump).
    // False: taken back, TEMP was pressed again before it landed and the hold goes on. The caller hands the shadowed worlds back, then tempLanded.
    DBOY_COLD bool tempLand(core::Tick t, const core::Landing& l, uint64_t clock, double beat) {
        TempLog& lg = tp_.temp;
        if (l.v == lg.cancelled) return false;
        if (nGlide_) glidesEnd();
        const bool glides = l.a && beat > 0;
        for (int i = 0, n = lg.n; i < n; ++i) {
            const TempEdit& e = lg.e[i];
            if (!tempMine(pj_, lg, e)) continue;   // (written since TEMP was let go: it stays)
            if (glides && e.glide && e.wide == 2) {
                const int16_t now = (int16_t)tempGet(pj_, e);
                glides_[nGlide_++] = Glide{e.off, now, e.home, now};
            } else {
                tempPut(pj_, e, e.home);
            }
        }
        lg.gliding = nGlide_ > 0;
        glideFrom_ = clock;
        glideLen_ = (uint32_t)beat;   // (at the tempo it lands in)
        if (!glideLen_) glideLen_ = 1;
        probe(core::ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
        return true;
    }
    void tempLanded(const core::Landing& l) {
        __atomic_thread_fence(__ATOMIC_SEQ_CST);   // (the log is read before the main loop may take it back)
        tp_.temp.landed = (uint8_t)l.v;
    }

    bool gliding() const { return nGlide_ != 0; }
    DBOY_COLD void glide(uint64_t clock) {   // the gliding values, one more block of their way home
        if (tp_.temp.held) { glidesEnd(); return; }   // a new hold starts from home
        const double p = (double)(clock - glideFrom_) / (double)glideLen_;
        int k = 0;
        for (int i = 0; i < nGlide_; ++i) {
            Glide& g = glides_[i];
            const TempEdit e{g.off, 0, 2, 0};
            if (tempGet(pj_, e) != g.last) continue;   // the player turned it on the way: theirs now
            const int v = p >= 1.0 ? g.to : g.from + (int)((g.to - g.from) * p);
            tempPut(pj_, e, v);
            g.last = (int16_t)v;
            if (p < 1.0) glides_[k++] = g;
        }
        nGlide_ = k;
        tp_.temp.gliding = k > 0;
    }
    DBOY_COLD void glidesEnd() {   // every glide at home now (STOP, a new TEMP)
        for (int i = 0; i < nGlide_; ++i) {
            const TempEdit e{glides_[i].off, 0, 2, 0};
            if (tempGet(pj_, e) == glides_[i].last) tempPut(pj_, e, glides_[i].to);
        }
        drop();
    }
    void drop() { nGlide_ = 0; tp_.temp.gliding = 0; }   // (they were another song's, or another kit's)

   private:
    CardCtx ctx(int sel, const uint16_t* hits) { return CardCtx{(uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), (uint8_t)sel, hits, this, tp_.songMutes, tp_.songMuted}; }
    void probe(core::ProbeKind kind, core::Tick t, int a, int b, int c) const {
        if (probe_) probe_(probeCtx_, core::ProbeEvent{t, kind, (uint8_t)a, (uint8_t)b, (uint8_t)c});
    }

    Transport& tp_;
    SongKnobs knobs_;
    core::ProbeSink probe_ = nullptr;
    void* probeCtx_ = nullptr;
    // GLIDE: the listen points on their way home, over a beat from the landing
    struct Glide { uint32_t off; int16_t from, to, last; };
    Glide glides_[cap::kTempEdits];
    int nGlide_ = 0;
    uint64_t glideFrom_ = 0;
    uint32_t glideLen_ = 1;   // samples
};

}  // namespace app
