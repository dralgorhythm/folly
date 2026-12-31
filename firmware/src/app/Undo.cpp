#include "app/Undo.h"

// Much of this runs with the audio held, so this file runs from flash, not SDRAM (tools/pack_image.py, HELD_MOST).
namespace app {

void Undo::tick(uint32_t now) {
    if (away()) return;
    kitSeen();
    if (tp_.landed != seenLanded_ && at_ == kDone) land();
    if (tp_.cards.moved != seenMoved_ && at_ == kDone) follow();
    if (at_ == kDone && restDue_ && now - lastAt_ >= kRestMs) {
        restDue_ = false;
        lateLook_ = !wide_;
        wide_ = true;
        at_ = 0;
    }
    if (at_ != kDone) look(kSlice);
}

void Undo::kitSeen() {
    if (seenKit_ != tp_.songKit.moved) atHome([this] { songKit(); });
}

void Undo::finish() {
    if (away()) return;
    while (at_ != kDone) look(kAll);
}

void Undo::ready() {
    landIf();
    follow();
    restDue_ = false;
    wide_ = true;
    at_ = 0;
    finish();
    run_ = 0;
    ends();
    own_ = false;
    // copied here, not with the audio held: a landing in the middle of it changes the epoch
    asideOf_ = tp_.songKit.epoch();
    std::atomic_signal_fence(std::memory_order_seq_cst);
    if (asideOf_) *aside_ = *tp_.songKit.home;
}

void Undo::undo(uint32_t later) {
    const Ids was(tp_.cards);
    while (j_.undos() && j_.undoTag().kind == Kind::Spent) whole(false);
    const bool card = j_.undos() && j_.undoTag().kind == Kind::Delete;
    if (card) whole(false), j_.dropRedos();   // the file is not deleted again
    else step(false, later);
    settle(was);
}

void Undo::redo(uint32_t later) {
    const Ids was(tp_.cards);
    const bool more = j_.redos() > 1 && j_.undoTagAt(j_.undos() + 1).kind == Kind::Spent;
    if (!more) step(true, later);
    else do
            whole(true);
        while (j_.redos() && j_.redoTag().kind == Kind::Spent);
    settle(was);
}

void Undo::keep(uint32_t which, bool others) {
    if (!turned_) return;
    j_.aim(which, others);
    while (j_.pick()) j_.keep();
}

void Undo::level() {
    if (levelled_) return;
    levelled_ = true;
    if (based_ == Based::No) {
        keep(~later_, true);
        return;
    }
    // what `step` did to the sounds, done to their shadows
    CardTable& cards = shadowCards();
    Project& left = *reinterpret_cast<Project*>(shadow_);
    const bool own = based_ == Based::Own;
    cards.unbase(left);
    if (own) cards.rebase(left, aside_->sounds, aside_->fx);
    keep(~later_, true);
    if (own) cards.unbase(aside_->sounds, aside_->fx);
    cards.rebase(left);
    based_ = Based::No;
}

void Undo::turn(bool back, uint32_t later) {
    later_ = 0;
    turned_ = levelled_ = false;
    if (!j_.turn(back)) return;
    j_.aim(~later, true);
    while (j_.pick()) j_.place();
    later_ = later;
    turned_ = true;
}

void Undo::settle(const Ids& was) {
    for (int s = 0; s < kTableSlots; ++s)
        if (tp_.cards.idAt((CardSlot)s) != was.id[s]) tp_.cards.cameBack(pj_, (CardSlot)s);
    tp_.cards.changed();
    seen();
    at_ = kDone;
}

void Undo::ends() {
    if (own_ && j_.open() && j_.undoTag().kind == Kind::Edit) j_.dropIdle();
    j_.close();
}

void Undo::open(uint32_t run) {
    ends();
    tag_ = Tag{};
    tag_.kit = tp_.songKit.epoch();
    tag_.opened = ++opens_;
    if (!(run & kRunKnob) && (run & 0xff) == kRunPick) {
        pickRun_ = run;
        pickIn_ = opens_;
    }
    tag_.at = lastAt_;
    tag_.from = tag_.landed = seenLanded_;
    with_.clear();
    run_ = run;
    own_ = true;
    wide_ = false;
    onKit_ = kitIn_ = false;
    ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
}

bool Undo::resumes(uint32_t run) {
    if (!run || run != pickRun_ || !j_.undos() || j_.redos()) return false;
    const Tag& last = j_.undoTag();
    if (last.opened != pickIn_ || last.kind != Kind::Edit || last.kit != tp_.songKit.epoch()) return false;
    tag_ = last;
    tag_.at = lastAt_;
    j_.reopen();
    j_.undoTag().at = lastAt_;
    with_.clear();
    run_ = run;
    own_ = true;
    wide_ = false;
    ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
    return true;
}

void Undo::land() {
    finish();
    const uint32_t n = tp_.landed - seenLanded_;
    if (!n) return;
    const bool onKit = onKit_;
    open(0);
    onKit_ = onKit;
    seenLanded_ = seenLanded_ + n;
    if (landsBare_) tag_.kit = kNoKit;   // landed with the song's kit: its change can't be told from the kit's
    landsBare_ = false;
    tag_.landed = seenLanded_;
    if (n == 1) tag_.name = landing_;
    else if (alike(n)) manyName(n);
    else tag_.name.num((int)n).add(" CHANGES ON THE LINE");
    noneWait();
    wide_ = landingWide_;
    landingWide_ = false;
    at_ = 0;
    restDue_ = true;
}

void Undo::follow() {
    landIf();
    if (tp_.cards.moved == seenMoved_) return;
    finish();
    seenMoved_ = tp_.cards.moved;
    if (!j_.open()) own_ = false;
    ground_ = tp_.pat < kGrounds ? tp_.pat : 0;
    at_ = 0;
    finish();
}

void Undo::range(int i, size_t& from, size_t& to) const {
    using P = Project;
    switch (i) {
        case 0:
            from = 0;
            to = parts::kOwnFrom;
            return;
        case 1:
            from = parts::kSounds;
            to = parts::kSoundsTo;
            return;
        case 2:
            from = parts::groundAt(ground_);
            to = from + sizeof(Ground);
            return;
        case 3:
            from = offsetof(P, row);
            to = sizeof(P);
            return;
        case kHot:
            from = offsetof(P, grounds);
            to = offsetof(P, loops);
            return;
        case kHot + 1:
            from = offsetof(P, phrases);
            to = offsetof(P, row);
            return;
        case kHot - 1:
            from = kBeside;
            to = kAllBytes;
            return;
        default: break;
    }
    if (i >= kFar) {
        uint32_t far = far_;
        for (int k = i - kFar; k > 0; --k) far &= far - 1;
        from = far ? parts::groundAt(__builtin_ctz(far)) : 0;
        to = far ? from + sizeof(Ground) : 0;
        return;
    }
    const int s = i - kTable;   // the card table, between its slots' counts
    from = kCards + (s ? tp_.cards.stepsAt((CardSlot)(s - 1)) + sizeof(uint32_t) : 0);
    to = kCards + (s < kTableSlots ? tp_.cards.stepsAt((CardSlot)s) : tp_.cards.countersAt());
}

uint32_t Undo::cardGrounds() const {
    uint32_t on = 0;
    for (int s = 0; s < kTableSlots; ++s)
        if (tp_.cards.idAt((CardSlot)s)) on |= 1u << tp_.cards.slot((CardSlot)s).ground;
    return on;
}

void Undo::look(size_t budget) {
    if (moving() && budget > kSlice) budget = kSlice;   // the audio is held
    atHome([&] { lookAt(budget); });
}

void Undo::lookAt(size_t budget) {
    songKit();
    if (!own_ && tp_.landed != seenLanded_) {
        at_ = kDone;
        return;
    }
    // the interrupt wrote since the last part: start again, all one gesture
    if (at_ != 0 && stamp() != seenAt_) at_ = 0;
    if (at_ == 0) {
        if (landsBare_) tag_.kit = kNoKit;
        landsBare_ = false;
        if (own_ && run_ == kRunTake) j_.goesOn();
        seen();
        seenAt_ = stamp();
        far_ = (cardsOn_ | cardGrounds()) & ~(1u << ground_);
        if (own_) {
            if (tag_.landed != seenLanded_ && tag_.name.c_str()[0] && strcmp(tag_.name.c_str(), landing_.c_str())) {
                if (!with_.c_str()[0]) tag_.name.add(" + ").add(landing_.c_str());
                with_ = landing_;
                if (j_.open()) j_.undoTag().name = tag_.name;
            } else if (alike(seenLanded_ - tag_.landed)) {   // the last of several mutes has the others in it
                manyName(seenLanded_ - tag_.landed);
                if (j_.open()) j_.undoTag().name = tag_.name;
            }
            if (tag_.landed != seenLanded_) noneWait();
            tag_.landed = seenLanded_;
            if (j_.open()) j_.undoTag().landed = seenLanded_;
        }
        if (own_ && (onKit_ || kitIn_)) songOnOwn();
    }
    lookOn(budget);
    // even if the same: it may change as the song leaves
    if (own_ && j_.open() && tag_.kind == Kind::Song && covered_ != tag_.opened) {
        covered_ = tag_.opened;
        j_.cover(offsetof(Project, name), offsetof(Project, name) + sizeof(Project::name));
        j_.cover(offsetof(Project, loud), offsetof(Project, loud) + sizeof(Project::loud));
        j_.cover(kBeside, kAllBytes);
        for (size_t at = kCuts; at < kCutsTo; at += sizeof(SliceMap)) j_.cover(at, at + sizeof(SliceMap));
    }
    if (stamp() != seenAt_) {
        seen();
        at_ = 0;
    }
    if (at_ == kDone && own_ && tag_.kind == Kind::Song && tp_.songKit.on) {
        ends();
        own_ = onKit_ = kitIn_ = false;
    }
}

DBOY_COLD void Undo::songKit() {
    const uint32_t moved = tp_.songKit.moved;
    if (seenKit_ == moved) return;
    seenKit_ = moved;
    const bool song = seenSong_ != tp_.song.landed;
    const bool going = !song && own_ && at_ != kDone && tag_.kind == Kind::Song;
    landsBare_ = tp_.landed != seenLanded_ && !song && !going;
    if (!song && !going && own_ && at_ != kDone && !kitWas_ && !tag_.kit) restOnOwn();
    const bool rest = kitWas_ && !song && !going && own_ && at_ != kDone && j_.open();
    kitWas_ = tp_.songKit.on != 0;
    if (!going) j_.close();
    for (int i = j_.undos() + j_.redos() - 1; i >= 0; --i) {   // what was done to a song's kit alone goes with it
        Tag& t = j_.undoTagAt(i);
        if (t.kit && t.kit != kNoKit && t.kind == Kind::Edit &&
            j_.within(i, [](size_t from, size_t to) { return ofKit(from, to); }))
            t.kind = Kind::Spent;
    }
    // A gesture on a kit that went before the look was done: the rest of the look is still its own, or one UNDO would
    // leave half a Ground.
    if (rest && j_.undoTag().kind != Kind::Spent) {
        if (landsBare_) j_.reopen();   // with what landed
        else own_ = false;   // it joins, and the next turn is another gesture
    }
    tag_.kit = tp_.songKit.epoch();   // a turn still going on is another gesture on these sounds
    if (song) {
        leftAsOwn(*tp_.song.other);
        onKit_ = tp_.songKit.on != 0;
        return;
    }
    onKit_ = going && tp_.songKit.on;
    if (going) {
        at_ = 0;
        return;
    }   // songOnOwn
    absorbKit();
    if (landsBare_) return;
    const bool own = own_;
    own_ = false;
    if (j_.undos() && !j_.undoTag().kit) cardsOnOwn();
    else cardTable([this](size_t from, size_t to) { take(from, to, false); });
    own_ = own;
}

// The last gesture was on the player's own sounds, and a card left the table under a song's kit: UNDO puts the card
// back there, with what it adds.
DBOY_COLD void Undo::cardsOnOwn() {
    const AudioHold hold(engine_);
    bool same = true;
    cardTable([&](size_t from, size_t to) { same = same && j_.same(from, to); });
    if (same) return;
    tp_.cards.unbase(pj_);
    takeKitPart(pj_, *aside_);
    if (tp_.songKit.on) putKitHome(pj_, *tp_.songKit.home);
    leftAsOwn(pj_);
    tp_.cards.rebase(pj_);
    kitBytes([this](size_t from, size_t to) { joins(from, to, nullptr); });
    cardTable([this](size_t from, size_t to) { joins(from, to, nullptr); });
    tp_.cards.unbase(pj_);
    putKitHome(pj_, *aside_);
    tp_.cards.rebase(pj_);
    absorbKit(true);
    absorbCards();
}

// A song's load is one gesture on the player's OWN sounds, with what the cards add; the kit's are never in it. So each
// look takes the own sounds first, with the kit off, then absorbs the kit.
DBOY_COLD void Undo::songOnOwn() {
    const AudioHold hold(engine_);
    const bool on = onKit_;
    tag_.kit = 0;   // STOP before the look was done
    if (j_.open()) j_.undoTag().kit = 0;
    tp_.cards.unbase(pj_);
    if (on) {
        takeKitPart(pj_, *aside_);
        putKitHome(pj_, *tp_.songKit.home);
    }
    if (kitIn_) leftAsOwn(pj_);   // looked at already: new is what the cards have done since
    tp_.cards.rebase(pj_);
    takeOwn(nullptr);
    takeCards();   // that added it: never one without the other
    if (on) {
        tp_.cards.unbase(pj_);
        putKitHome(pj_, *aside_);
        tp_.cards.rebase(pj_);
        absorbKit();
    }
    absorbCards();
    kitIn_ = on;
    seenMoved_ = tp_.cards.moved;
    seenAt_ = seenLanded_ * 256u + seenMoved_;
}

// A kit took the place of the player's own sounds before the look at a gesture on them was done.
DBOY_COLD void Undo::restOnOwn() {
    *aside_ = *tp_.songKit.home;   // not with the audio held: no kit comes and goes in this time
    {
        const AudioHold hold(engine_);
        tp_.cards.unbase(pj_);
        tp_.cards.rebase(pj_, aside_->sounds, aside_->fx);
        takeCards();
        tp_.cards.rebase(pj_);
        absorbCards();
    }
    takeOwn(aside_.get());
    if (!j_.open()) return;
    own_ = false;   // the rest of the look joins it, and the next turn is another gesture
}

void Undo::takeOwn(const Kit* own) {
    kitBytes([this, own](size_t from, size_t to) {
        size_t end = to;
        j_.take(from, to, tag_, own ? reinterpret_cast<const uint8_t*>(own) + InKit::at(from, end) : nullptr);
    });
}

void Undo::takeCards() {
    cardTable([this](size_t from, size_t to) { j_.take(from, to, tag_); });
}

void Undo::leftAsOwn(Project& left) {
    CardTable& cards = shadowCards();
    cards.rebase(left);
    const uint8_t* at = reinterpret_cast<const uint8_t*>(&left);
    kitBytes([&](size_t from, size_t to) { j_.absorb(from, to, at + from); });
    cards.unbase(left);
}

void Undo::absorbKit(bool home) {   // `home`: the knobs the song holds are home already
    kitBytes([&](size_t from, size_t to) {
        if (home) j_.absorb(from, to);
        else owned(from, to, Look::Absorb);
    });
}

void Undo::whole(bool again) {
    step(again, 0);
    rest([](auto&& back) { back(); });
}

void Undo::step(bool again, uint32_t later) {
    const Tag& t = again ? j_.redoTag() : j_.undoTag();
    const uint32_t kit = t.kit;
    j_.lendNone();
    if (kit == tp_.songKit.epoch() || t.kind == Kind::Song) {
        turn(!again, later);
        return;
    }
    if (!kit && asideOf_ != tp_.songKit.epoch()) *aside_ = *tp_.songKit.home;
    Kit* own = kit ? nullptr : tp_.songKit.home;
    j_.lend(own, aside_.get());
    if (!j_.watched(j_.undos() - !again) && (!own || !tp_.cards.addsToKit())) {
        turn(!again, later);
        return;
    }
    // The record has the player's own sounds with what the cards add, and home has them without: the cards of before go
    // onto home and the ones that came back come off it. On the kit that sounds it is the other way round.
    CardTable& cards = tp_.cards;
    based_ = own ? Based::Own : Based::Kit;
    shadowCards().stepsOf(cards);
    cards.unbase(pj_);
    if (own) cards.rebase(pj_, own->sounds, own->fx);
    turn(!again, later);
    if (own) cards.unbase(own->sounds, own->fx);
    cards.rebase(pj_);
}

void Undo::lookOn(size_t budget) {
    size_t skip = at_;
    const int n = wide_ ? kRanges : kHot;
    for (int i = 0; i < n; ++i) {
        size_t from, to;
        range(i, from, to);
        if (skip >= to - from) {
            skip -= to - from;
            continue;
        }
        from += skip;
        skip = 0;
        const size_t part = to - from < budget ? to - from : budget;
        if (seenKit_ != tp_.songKit.moved) {   // a kit came or went in the look: songKit first
            at_ = 0;
            return;
        }
        take(from, from + part, i >= kHot);
        at_ += part;
        budget -= part;
        if (!budget) return;
    }
    at_ = kDone;
    if (stamp() != seenAt_) return;
    wide_ = lateLook_ = false;
    cardsOn_ = cardGrounds();
}

void Undo::owned(size_t from, size_t to, Look look) {
    const KnobLog& log = tp_.knobs;
    while (from < to) {
        size_t end = to;
        HeldKnob h{};
        for (int i = 0; i < log.n; ++i) {
            const HeldKnob& k = log.k[i];
            if (k.off + k.wide <= from || k.off >= end || valueAt(heldAt(pj_, k), k.wide) != k.last) continue;
            h = k;
            end = k.off > from ? k.off : from;
        }
        alignas(int16_t) uint8_t own[sizeof(int16_t)];
        const uint8_t* as = nullptr;
        if (end == from) {
            putAt(own, h.wide, app::atHome(pj_, h, tp_.cards));
            as = own + (from - h.off);
            end = h.off + h.wide < to ? h.off + h.wide : to;
        }
        if (look == Look::Absorb) j_.absorb(from, end, as);
        else compare(from, end, look == Look::Rest, as);
        from = end;
    }
}

// `as`: what the bytes are taken for (null: as they are)
void Undo::compare(size_t from, size_t to, bool rest, const uint8_t* as) {
    if (!own_ && !j_.open()) {   // it goes back with the last gesture
        if (j_.undos() && j_.undoTag().kit != tp_.songKit.epoch()) {
            absorbKit();
            if (!j_.undoTag().kit && from >= kCards && to <= kBeside) {
                cardsOnOwn();
                return;
            }
        }
        joins(from, to, as);
        return;
    }
    if (takes(from, to, as) && rest && lateLook_) ++late_;
}

void Undo::joins(size_t from, size_t to, const uint8_t* as) {
    if (j_.same(from, to, as)) return;
    if (!j_.reopen()) {
        if (!as) j_.absorb(from, to);
        return;
    }
    takes(from, to, as);
    j_.close();
}

DBOY_COLD bool Undo::takes(size_t from, size_t to, const uint8_t* as) {
    if (to <= kCuts || from >= kCutsTo) return j_.take(from, to, tag_, as);
    bool any = from < kCuts && j_.take(from, kCuts, tag_);
    for (size_t at = kCuts; at < kCutsTo; at += sizeof(SliceMap))
        if (at < to && from < at + sizeof(SliceMap)) any = j_.takeWhole(at, at + sizeof(SliceMap), tag_) || any;
    return any;
}
}   // namespace app
