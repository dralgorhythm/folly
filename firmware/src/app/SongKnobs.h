// The song's hand on the knobs (N3b; design 13.1): the moves a slot holds (app/SongMoves.h) played on the project's own values, and everything they
// moved home again when the song stops. The song never changes the stored sound.
//
// A knob the song has moved, or the hand while it records, is held here (KnobLog): where its value is, the project's own to go home to, and what it
// was last set to. The value is set at the song's own level, under the cards and under TEMP (Overlay), as a card's is: a card's offset stays on it
// and a held TEMP stays over it. A glide goes on between the step lines, a few knobs a block; an engine's own
// knobs and a Ground's move for the step lines alone (a voice keeps the patch it started with, so what is between them nobody would hear).
//
// The hand wins: a knob turned while the song plays is the hand's until the next slot. Anything else that writes a held value (a preset, a kit, UNDO's
// own way back) makes it the project's again, and the song lets go of it.
//
// A world's knobs, ENERGY and THIN belong to a Ground, so they go home when the slot ends; the lanes' and the effects' stay where the slot left them.
//
// Threads: the audio interrupt writes the log. The main loop writes it with the audio held, and says when it is in the middle of a turn (`turning`):
// until then nothing here touches a value, so what the turn found changed is the hand's.
#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/capacity/Hand.h"
#include "app/Cards.h"
#include "app/Model.h"
#include "app/ProjectParts.h"
#include "app/SongMoves.h"
#include "core/Capacity.h"
#include "core/Cold.h"
#include "engines/Registry.h"

namespace app {

struct HeldKnob {
    SongKnob knob;
    uint32_t off;     // its value: bytes from the project's start
    int16_t home;     // the project's own value (without the cards)
    int16_t last;     // what the value was set to, the cards' offsets with it. Another value there: someone else wrote it
    int16_t lo, hi;
    int16_t from, to; // the line it is on, over this step
    uint8_t wide;
    uint8_t jumps;
    uint8_t hand;     // the hand's, until the next slot
    uint8_t moves;    // the song has set it by now, and it is not the hand's
    uint8_t leaps;    // it goes from `from` to `to` on the next line, not before (KnobNow)
};
struct KnobLog {   // Transport::knobs
    volatile uint8_t n = 0;
    volatile uint8_t turning = 0;   // the main loop is in the middle of a turn
    volatile uint8_t moved = 0;     // counted when the song moves a value: the panel draws it
    volatile uint32_t touched = 0;  // the sounds it moved one of (a bit each), and kSounds the effects: whoever plays them looks there, and clears it
    volatile uint8_t full = 0;      // counted when the song had a knob more than cap::kSongKnobs
    HeldKnob k[cap::kSongKnobs] = {};
};

inline void* heldAt(Project& pj, const HeldKnob& h) { return reinterpret_cast<uint8_t*>(&pj) + h.off; }
inline void putAt(void* at, int wide, int v) {
    if (wide == 2) *(int16_t*)at = (int16_t)v;
    else *(uint8_t*)at = (uint8_t)v;
}
// What a held knob is without the song: its home, and what the cards add there.
inline int atHome(Project& pj, const HeldKnob& h, const CardTable& cards) {
    return clampTo(h.home + cards.added(pj, heldAt(pj, h)), h.lo, h.hi);
}
constexpr bool ofGround(MoveKind k) { return k == MoveKind::World || k == MoveKind::Energy || k == MoveKind::Thin; }

// Lane `lane` has another sound now: what the song would bring home there was the old one's. The caller holds the audio.
DBOY_COLD inline void knobsVoidLane(KnobLog& log, int lane) {
    for (int i = 0; i < log.n; ++i) {
        if (!ofLaneSound(log.k[i].off, lane)) continue;
        log.k[i--] = log.k[log.n - 1];
        log.n = (uint8_t)(log.n - 1);
    }
}

// Every held value home in `pj`, a copy or the project itself, TEMP home already; the cards go home with it. A value someone else wrote stays.
DBOY_COLD inline void knobsHome(Project& pj, const KnobLog& log, CardTable& cards) {
    for (int i = 0; i < log.n; ++i) {
        const HeldKnob& h = log.k[i];
        void* at = heldAt(pj, h);
        if (valueAt(at, h.wide) == h.last) cards.setUnder(pj, at, h.wide, h.home, h.lo, h.hi, nullptr);
    }
    cards.home(pj);
}

// The audio interrupt's side, and the main loop's with the audio held.
class SongKnobs {
   public:
    SongKnobs(Project& pj, KnobLog& log, CardTable& cards) : pj_(pj), log_(log), cards_(cards) {}
    int held() const { return log_.n; }

    // A card moved the value at `at` by `did`: it is still ours.
    void carded(const void* at, int did) {
        if (did) if (HeldKnob* h = find((uint32_t)((const uint8_t*)at - (const uint8_t*)&pj_))) h->last = (int16_t)(h->last + did);
    }

    // The song goes on into slot `slot`. `fresh`: it is entered there, not played into (PLAY, a jump, round again): as if it had played up to there.
    DBOY_COLD void enter(int slot, bool fresh, Overlay& over) {
        const MoveList& l = pj_.moves;
        if (!l.n && !log_.n) return;
        if (fresh) leave(over);
        else {
            groundOver(over);
            for (int i = 0; i < log_.n; ++i) { log_.k[i].from = log_.k[i].to; log_.k[i].hand = 0; }   // (what the slot before set stays)
        }
        takeUp(slot, fresh, over);
    }
    // The slot's kit comes, or the player's own again: what the lanes and the effects had goes home to the sounds that go (`kitGoes`), and the new ones are
    // as the slots of that kit have set them by now (`replay`).
    DBOY_COLD void kitGoes(Overlay& over) { letGo(Part::Kit, over); }
    DBOY_COLD void replay(int slot, Overlay& over) { if (pj_.moves.n) takeUp(slot, true, over); }
    // A step line, `step` steps into slot `slot`: where each knob goes over it. What a step reads (an engine's own knob, a world's, ENERGY) is set
    // for it now, if it is not there yet; the rest follows in the next blocks (glide), a few at a time, as every lane set in one block is a lane
    // worked out again in it.
    DBOY_COLD void line(int slot, uint32_t step, Overlay& over) {
        busy_ = leaps_ = false;
        if (log_.turning) return;
        for (int i = 0; i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            const KnobNow now = knobNow(pj_.moves, slot, h.knob, step, h.jumps);
            if (now.moved) { h.from = now.from; h.to = now.to; h.moves = !h.hand; }
            else h.from = h.to;
            h.leaps = now.leaps;
            busy_ = busy_ || h.moves;
            leaps_ = leaps_ || h.leaps;
            if (now.leapt && h.moves && set(h, h.from, over) == Set::Gone) drop(i--);   // (there by now, but for a slot's first line, or an outside clock's)
        }
        int room = kOnLine;
        for (int i = 0; i < log_.n && room; ++i) {
            HeldKnob& h = log_.k[i];
            if (!h.moves || !readAtStep(h)) continue;
            const Set did = set(h, h.from, over);
            if (did == Set::Gone) drop(i--);
            else if (did == Set::Moved && !ofGround(h.knob.kind)) --room;
        }
    }
    bool gliding() const { return busy_; }
    // No line of the song's comes for a while: each stays where its last one left it.
    void rests() {
        for (int i = 0; busy_ && i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            if (h.leaps) h.to = h.from;   // (its jump was for a line that does not come)
            else h.from = h.to;
            h.leaps = 0;
        }
        busy_ = leaps_ = false;
    }
    // The next line is in this block, and it is step `step` of slot `slot`: what jumps on it (TEMP let go in a take) does now, all of it, as a TEMP
    // let go by hand does, so the notes on the line are worked out from it. `keep(sounds)` comes first: a bit per lane whose engine's knobs jump.
    bool leaping() const { return leaps_; }
    template <class Fn>
    DBOY_COLD void leap(int slot, uint32_t step, Overlay& over, Fn&& keep) {
        leaps_ = false;
        if (log_.turning) return;
        uint32_t sounds = 0;
        for (int i = 0; i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            if (step == 0) {   // (the slot before could not know; a Ground's knobs change with the Ground, on the line)
                const KnobNow now = knobNow(pj_.moves, slot, h.knob, 0, h.jumps);
                h.leaps = now.leapt && !ofGround(h.knob.kind);
                if (h.leaps) { h.from = h.to; h.to = now.from; h.moves = !h.hand; }
            }
            if (h.leaps && h.moves && h.knob.kind == MoveKind::Sound) sounds |= 1u << h.knob.at;
        }
        if (sounds) keep(sounds);
        for (int i = 0; i < log_.n; ++i) if (log_.k[i].leaps && log_.k[i].moves) set(log_.k[i], log_.k[i].to, over);
    }
    // A block with no step line in it, `part` (0..1) of the way through the step; `last`: the next line is near, and what it reads is set for it.
    void glide(float part, bool last, Overlay& over) {
        if (log_.turning) return;
        for (int looks = log_.n, room = kInBlock; looks > 0 && room; --looks) {
            if (next_ >= log_.n) next_ = 0;
            HeldKnob& h = log_.k[next_];
            const int v = h.leaps ? h.from : h.jumps || readAtStep(h) ? (last ? h.to : h.from) : h.from + (int)((float)(h.to - h.from) * part);
            const Set did = h.moves ? set(h, v, over) : Set::There;
            if (did == Set::Gone) { drop(next_); continue; }
            room -= did == Set::Moved;
            ++next_;
        }
    }
    static constexpr int kInBlock = 2;                            // knobs moved in one block
    static constexpr int kRound = cap::kSongKnobs / kInBlock;     // blocks until each has had its turn
    // The Ground changes: what was its goes home.
    void groundOver(Overlay& over) { letGo(Part::Ground, over); }
    // The song stops: everything home.
    void leave(Overlay& over) {
        letGo(Part::All, over);
        busy_ = false;
    }
    // A kit landed: the sounds' and the effects' values are the kit's now.
    DBOY_COLD void kitLanded() { for (int i = 0; i < log_.n; ++i) if (!ofGround(log_.k[i].knob.kind)) drop(i--); }

    // Ground g's first two worlds traded places, and their knobs with them.
    DBOY_COLD void worldsSwapped(const Ground& g) {
        for (int i = 0; i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            if (h.knob.kind != MoveKind::World || h.knob.at > 1 || &pj_.grounds[groundOf(h)] != &g) continue;
            h.off += h.knob.at ? (uint32_t)-(int32_t)sizeof(WorldSetup) : (uint32_t)sizeof(WorldSetup);
            h.knob.at ^= 1;
        }
    }

    // ---- the main loop's, audio held
    // The hand turned knob `k` (its value at `off`) from `was`; it is there now. `keep`: hold it if the song does not yet (a take). False: no room.
    DBOY_COLD bool turned(const SongKnob& k, uint32_t off, int was, bool keep) {
        HeldKnob* h = find(off);
        void* at = reinterpret_cast<uint8_t*>(&pj_) + off;
        const int wide = ofGround(k.kind) ? 1 : 2;   // (a Ground's are bytes)
        if (!h) {
            if (!keep) return true;   // (the project's, as any turn)
            if (log_.n >= cap::kSongKnobs) return false;
            h = add(k, off, (uint8_t)wide, was - cards_.added(pj_, at));
            if (!h) return true;
        }
        h->last = (int16_t)valueAt(at, wide);
        h->moves = 0;
        h->hand = 1;
        return true;
    }
    // UNDO took a turn of the hand's, or REDO brought one: the knob is at `value` in the hand again, or (no value) it is the song's, as slot `slot` has it by now
    // (-1: no song has it), or home.
    DBOY_COLD void returned(const SongKnob& k, int ground, const int16_t* value, int slot, Overlay& over) {
        const KnobSpot p = knobSpot(pj_, k, ground);
        if (!p.at) return;
        HeldKnob* h = find((uint32_t)((uint8_t*)p.at - (uint8_t*)&pj_));
        if (h && !value && !h->moves) {
            goHome(*h, over);
            drop((int)(h - log_.k));
            if (slot >= 0) replay(slot, over);
        } else if (value) {
            h = hold(k, ground, over);
            if (!h) return;
            h->hand = 1;
            h->moves = 0;
            set(*h, *value, over);
        }
    }
    // What the held knobs are set to and what they go home to, round an UNDO: `aside` puts the project as it is without the song's hand on it, `back`
    // takes what is there then for home (UNDO may have changed it) and sets the knobs again.
    DBOY_COLD void aside() {
        for (int i = 0; i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            void* at = heldAt(pj_, h);
            const int add = cards_.added(pj_, at);
            if (valueAt(at, h.wide) != h.last) { drop(i--); continue; }
            h.from = (int16_t)(h.last - add);   // (nothing glides till the next line)
            putAt(at, h.wide, h.to = (int16_t)atHome(pj_, h, cards_));
        }
    }
    DBOY_COLD void back() {
        for (int i = 0; i < log_.n; ++i) {
            HeldKnob& h = log_.k[i];
            const KnobSpot p = knobSpot(pj_, h.knob, groundOf(h));
            void* at = heldAt(pj_, h);
            if (p.at != at) { drop(i--); continue; }
            const int add = cards_.added(pj_, at);
            if (valueAt(at, h.wide) != h.to) h.home = (int16_t)(valueAt(at, h.wide) - add);
            h.last = (int16_t)clampTo(h.from + add, h.lo, h.hi);
            putAt(at, h.wide, h.last);
            h.moves = 0;
        }
    }

   private:
    HeldKnob* find(uint32_t off) {
        for (int i = 0; i < log_.n; ++i) if (log_.k[i].off == off) return &log_.k[i];
        return nullptr;
    }
    bool named(const SongKnob& k) const {
        for (int i = 0; i < log_.n; ++i) if (log_.k[i].knob == k) return true;
        return false;
    }
    int groundOf(const HeldKnob& h) const {
        return ofGround(h.knob.kind) ? (int)parts::groundOf(h.off) : 0;
    }
    DBOY_COLD HeldKnob* add(const SongKnob& k, uint32_t off, uint8_t wide, int home) {   // null: no table says what its values are
        HeldKnob& h = log_.k[log_.n];
        const KnobRange r = knobRange(k, engines::paramsOf);
        if (!r.known) return nullptr;
        h = HeldKnob{k, off, (int16_t)home, (int16_t)valueAt(reinterpret_cast<uint8_t*>(&pj_) + off, wide), r.lo, r.hi, 0, 0, wide, r.jumps, 0, 0, 0};
        log_.n = (uint8_t)(log_.n + 1);
        return &h;
    }
    DBOY_COLD HeldKnob* hold(const SongKnob& k, int ground, Overlay& over) {   // null: nothing here has this knob now, or there is no room
        const KnobSpot p = knobSpot(pj_, k, ground);
        if (!p.at) return nullptr;
        const uint32_t off = (uint32_t)((uint8_t*)p.at - (uint8_t*)&pj_);
        if (HeldKnob* h = find(off)) return h;
        if (log_.n >= cap::kSongKnobs) { log_.full = (uint8_t)(log_.full + 1); return nullptr; }
        HeldKnob* h = add(k, off, p.wide, 0);
        if (!h) return nullptr;
        h->last = (int16_t)over.home(p.at, p.wide);
        h->home = (int16_t)(h->last - cards_.added(pj_, p.at));
        return h;
    }
    void drop(int i) {
        log_.k[i] = log_.k[log_.n - 1];
        log_.n = (uint8_t)(log_.n - 1);
    }

    static constexpr int kOnLine = 6;   // knobs a step line sets at once; the ones after them follow in the next blocks (glide), so on such a line they are heard a step late
    static bool readAtStep(const HeldKnob& h) { return h.knob.kind == MoveKind::Sound || ofGround(h.knob.kind); }
    // The value, as the song has it. Gone: someone else has written it.
    enum class Set : uint8_t { There, Moved, Gone };
    __attribute__((noinline)) Set set(HeldKnob& h, int v, Overlay& over) {
        void* at = heldAt(pj_, h);
        const int home = over.home(at, h.wide);
        if (home != h.last) return Set::Gone;
        const int d = v + (cards_.any() ? cards_.added(pj_, at) : 0) - home;
        if (!d) return Set::There;
        h.last = (int16_t)(home + over.add(at, h.wide, d, h.lo, h.hi));
        said(h);
        return Set::Moved;
    }
    // The slot's knobs are held, and with `before` the last move of each knob in the slots before it that have its kit, the nearest first.
    DBOY_COLD void takeUp(int slot, bool before, Overlay& over) {
        const MoveList& l = pj_.moves;
        const int ground = pj_.row[slot].ground, first = movesFrom(l, slot);
        int from = slot;
        while (before && from && pj_.row[from - 1].kit == pj_.row[slot].kit) --from;
        for (int i = first - 1; i >= 0 && l.v[i].slot >= from; --i) {
            const SongKnob k = knobOf(l.v[i]);
            if (i + 1 < first && l.v[i + 1].slot == l.v[i].slot && knobOf(l.v[i + 1]) == k) continue;
            if (ofGround(k.kind) || named(k)) continue;
            if (HeldKnob* h = hold(k, ground, over)) { h->from = h->to = l.v[i].value; h->moves = 1; }
        }
        for (int i = first; i < l.n && l.v[i].slot == slot; ++i)
            if (i == first || !(knobOf(l.v[i - 1]) == knobOf(l.v[i]))) hold(knobOf(l.v[i]), ground, over);
    }
    void said(const HeldKnob& h) {
        constexpr uint32_t sounds = offsetof(Project, sounds), fx = offsetof(Project, fx);
        log_.moved = (uint8_t)(log_.moved + 1);
        if (h.off - sounds < sizeof(Project::sounds)) log_.touched = log_.touched | 1u << ((h.off - sounds) / sizeof(Sound));
        else if (h.off - fx < sizeof(Project::fx)) log_.touched = log_.touched | 1u << kSounds;
    }
    enum class Part : uint8_t { Ground, Kit, All };
    DBOY_COLD void letGo(Part part, Overlay& over) {
        for (int i = 0; i < log_.n; ++i)
            if (part == Part::All || ofGround(log_.k[i].knob.kind) == (part == Part::Ground)) { goHome(log_.k[i], over); drop(i--); }
    }
    void goHome(HeldKnob& h, Overlay& over) {
        void* at = heldAt(pj_, h);
        if (over.home(at, h.wide) != h.last) return;
        cards_.setUnder(pj_, at, h.wide, h.home, h.lo, h.hi, &over);
        said(h);
    }

    Project& pj_;
    KnobLog& log_;
    CardTable& cards_;
    bool busy_ = false;   // a held knob is the song's on this step
    bool leaps_ = false;  // and one of them jumps on the next line
    int next_ = 0;        // the held knob whose turn it is
};

}  // namespace app
