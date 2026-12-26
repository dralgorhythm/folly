#include "app/SongLoads.h"

#include "app/KitSwap.h"
#include "app/Panel.h"
#include "app/ProjectFile.h"
#include "app/ProjectMark.h"
#include "app/Row.h"
#include "app/Toasts.h"
#include "core/Cold.h"

namespace app {

SongLoads::SongLoads(Panel& panel, SongHost& host)
    : p(panel), host_(host), pj_(panel.project()), tp_(panel.transport()), card_(panel.card()), engine_(panel.engine()),
      undo_(panel.undoing()) {}

void SongLoads::load(bool wire) {
    const int i = p.slot_;
    otherGoes();
    leftEnds(true);   // (it may be this slot's)
    SlotInfo si;
    if (i >= 0 && !p.cardSlots().info(i, si)) {
        p.say(Toast::SlotEmpty, i + 1);
        return;
    }
    if (wire && i >= 0 && i == goesTo() && host_.songEdited()) { stays(); return; }
    if (besides()) { loadBeside(i, wire); return; }
    if (tp_.playing) host_.songStops();
    const uint8_t followed = pj_.clock;
    int missing = 0;
    Face face = faceOf(i, wire);
    goes();   // (before the read: both use the card's room)
    if (i < 0) {                              // (the firmware's own: nothing can go wrong with it)
        host_.songLeaves();
        names(i, factoryProjectName(i + kFactoryProjects));
        card_.loadFactory(i + kFactoryProjects, pj_);
        cameFrom(i, face);
        host_.songLoaded(false);
        says(face, false, 0, 0, 0);
        tellsClock(followed);
        return;
    }
    // read first: a slot that cannot be read costs neither the project in memory nor the undo waiting on the copy
    card_.busy(Toast::Loading);
    if (!reads(i, face, missing)) {
        saysUnread(i);
        return;
    }
    host_.songLeaves();
    card_.takePeek(pj_);
    names(i, nullptr);
    cameFrom(i, face);
    host_.songLoaded(face == Face::AsLeft);
    says(face, card_.loadFellBack(), missing, oldSoundsConverted(), oldLocksLost());
    tellsClock(followed);
}
// The song that came, by a load or an UNDO, brought its own CLOCK: the next PLAY waits for another machine, or no longer does. (A worse word goes first, and this one after it.)
void SongLoads::tellsClock(uint8_t was) {
    if (pj_.clock != was) p.toasts().then({Toast::ClockNow, 0, 0, clockName(pj_.clock)});
}
// The song a Program Change asks for is in memory with changes the card has not: it is what comes, and plays on. One that waited does not.
void SongLoads::stays() {
    if (next_.on) {
        callsOff();
        next_ = Next();
        card_.songWaits(nullptr);
    }
    p.say(Toast::LoadedLeft, pj_.name);
    p.dirty();
}
// The slot's song with the changes it was left with, if it has them; from that one, or from the saved one changed since, back to what was saved.
SongLoads::Face SongLoads::faceOf(int slot, bool wire) {
    if (slot < 0) return Face::Only;
    const bool here = slot == undo_.beside.slot && p.onItsTape();
    SlotInfo si;
    const bool left = p.cardSlots().info(slot, si) && si.left;
    if (here && !wire && host_.songEdited()) return Face::AsSaved;
    return left ? Face::AsLeft : Face::Only;
}
const Project* SongLoads::reads(int slot, Face& face, int& missing) {
    if (face == Face::AsLeft) {
        if (const Project* song = card_.peekLeft(slot, missing)) return song;
        face = Face::AsSaved;
    }
    return card_.peekSlot(slot, missing);
}
void SongLoads::cameFrom(int slot, Face face) {
    undo_.beside.slot = (int8_t)slot;
    undo_.beside.tape = p.cardSlots().tape(slot);
    undo_.beside.apart = face == Face::AsSaved;
}
bool SongLoads::keepsTwo() const {
    SlotInfo si;
    const Beside& b = undo_.beside;
    return b.apart && b.slot >= 0 && p.onItsTape() && p.cardSlots().info(b.slot, si) && si.left;
}
int SongLoads::goesTo() const {
    const int slot = undo_.beside.slot;
    return slot >= 0 && p.onItsTape() && !keepsTwo() ? slot : kNoSlot;
}

void SongLoads::goes() {
    knowsTape();   // (whether it is needed or not: REDO brings back only what the load changed of it)
    foundAgain();
    if (!host_.songEdited()) return;
    if (wrote(p.clean()) && takesSlot(pj_)) {
        promised(p.clean());
        undo_.saved(undo_.beside.slot);   // (as a save: the name it got and its slot stay, whatever is undone)
    }
    leaves(p.clean(), goesTo());
}
// Its notes as the firmware deals it, once, for a song the device started with: any other's were looked at when it was loaded. Before p.clean(), which may be in the same room.
void SongLoads::knowsTape() {
    Beside& b = undo_.beside;
    if (b.notes || !ofFirmware()) return;
    Project& tape = card_.draft();
    makeFactoryProject(b.slot + kFactoryProjects, tape, card_.kits());
    b.notes = notesMark(tape);
    undo_.settled();
}
bool SongLoads::takesSlot(Project& song) {
    leftEnds(true);
    const int to = p.cardSlots().firstFree();
    full_ = to == kCardSlots;
    if (full_) return false;
    Beside& b = undo_.beside;
    fresh_.row = b.slot;
    fresh_.tape = b.tape;
    Str<16> name;
    host_.copyName(song.name, name);
    memset(song.name, 0, sizeof(song.name));
    memcpy(song.name, name.c_str(), name.size());
    p.cardSlots().takes(to, song);
    undo_.spend(to);
    b.slot = (int8_t)to;
    b.apart = false;
    return true;
}
void SongLoads::promised(const Project& song) {
    undo_.beside.tape = p.cardSlots().tape(undo_.beside.slot);
    undo_.beside.mark = fresh_.mark = projectMark(song);
}
// `of` may be the name copyName gives a song called `name`: the same, or its beginning and a number.
static bool nameOf(const char* of, const char* name) {
    if (!strcmp(of, name)) return true;
    size_t n = strlen(of);
    const size_t all = n;
    while (n && of[n - 1] >= '0' && of[n - 1] <= '9') --n;
    return n > 1 && n < all && of[n - 1] == ' ' && !strncmp(of, name, n - 1);
}
// The power went after a song got its slot and before the kept work said so: a slot has just this song, and it takes no second one. It is looked for
// under its own name; the song the device started with also with a number, which its slot may have given it (a player may write the same song twice).
void SongLoads::foundAgain() {
    const bool began = began_;
    began_ = false;
    if (undo_.beside.slot >= 0 || !host_.songEdited()) return;
    char was[sizeof(pj_.name)];
    memcpy(was, pj_.name, sizeof(was));
    p.cardSlots().ensureRead();
    for (int at = 0; at < kCardSlots; ++at) {
        SlotInfo si;
        if (!p.cardSlots().info(at, si) || (began ? !nameOf(si.name, was) : strcmp(si.name, was) != 0)) continue;
        memset(pj_.name, 0, sizeof(pj_.name));
        memcpy(pj_.name, si.name, strnlen(si.name, sizeof(pj_.name) - 1));
        if (!card_.slotHas(at, p.clean())) continue;
        undo_.beside.slot = (int8_t)at;
        promised(p.clean());
        undo_.saved(at);   // (as a save: the name stays, whatever is undone)
        return;
    }
    memcpy(pj_.name, was, sizeof(was));
}
void SongLoads::aside(bool on) {
    aside_ = on;
    if (on || p.onItsTape()) return;
    onTape();
    undo_.settled();
}
void SongLoads::onTape() {
    if (aside_ || p.onItsTape()) return;   // (aside: clean() would write over the song)
    Beside& b = undo_.beside;
    if (lost_.row != kNoSlot && b.mark == lost_.mark) {
        b.slot = lost_.row;
        b.tape = lost_.tape;
        b.apart = b.slot >= 0;
    }
    if (!p.onItsTape()) b.slot = kNoSlot;
    b.mark = ~projectMark(p.clean());   // (no slot has it: a load that follows says so)
}
void SongLoads::leaves(const Project& song, int slot) {
    leftEnds(true);   // (one at a time)
    left_.clear();
    left_.add(song.name);
    tell_ = full_ ? Toast::SongNoSlot : Toast::SongNotSaved;
    full_ = false;
    leftAt_ = (int8_t)slot;
    if (slot < 0 || !p.cardSlots().has(slot)) return;
    leftTo_ = (int8_t)slot;
    card_.keepLeft(slot, song, fresh_.row != kNoSlot);
    host_.keepAgain();   // (the card does one at a time)
}
void SongLoads::otherLeft() {
    otherFrom_ = (int8_t)goesTo();
    other_ = host_.leftEdited(*tp_.song.other);
    if (!other_ || !wrote(*tp_.song.other) || !takesSlot(*tp_.song.other)) return;
    promised(*tp_.song.other);
    undo_.left(*tp_.song.other);
    otherFrom_ = (int8_t)goesTo();
}
void SongLoads::otherGoes() {
    if (!other_) return;
    other_ = false;
    leaves(*tp_.song.other, otherFrom_);
}
void SongLoads::leftEnds(bool now) {
    if (leftTo_ >= 0) {
        const Left how = card_.leftEnds(now);
        if (how == Left::OnItsWay) return;
        const int to = leftTo_;
        const bool fresh = fresh_.row != kNoSlot, kept = how == Left::Kept;
        leftTo_ = kNoSlot;
        if (fresh && !kept) p.cardSlots().missed(to);
        p.cardSlots().refresh(to);
        tell_ = !kept ? Toast::SongNotSaved : fresh ? Toast::SongKept : Toast::SongLeft;
        if (how == Left::Same) left_.clear();
        if (fresh && !kept) {
            lost_ = fresh_;
            if (undo_.beside.slot == to) { onTape(); undo_.settled(); }   // (UNDO has brought it back meanwhile)
        }
        fresh_.row = kNoSlot;
        p.dirty();
    }
    if (left_.empty()) return;
    p.toasts().then({tell_, leftAt_ + 1, 0, left_.c_str()}, true);   // (after what the load itself has to say, or the next one)
    left_.clear();
}

void SongLoads::saysUnread(int slot) {
    if (card_.cardProblem() == Toast::NoCard) p.say(Toast::NoCard);
    else p.say(Toast::SlotUnreadable, slot + 1);
}
// What UNDO calls a song load: the slot's number, or the name of one of the firmware's own (slot under 0).
DBOY_COLD static const char* loadLabel(Str<40>& lab, int slot, const char* name) {
    if (slot < 0) lab.add("LOAD OF ").add(name);
    else lab.add("LOAD OF SLOT ").num(slot + 1);
    return lab.c_str();
}
void SongLoads::names(int slot, const char* name) {
    Str<40> lab;
    undo_.name(loadLabel(lab, slot, name), true, Undo::Kind::Song);
}
// What a load says, the worst first: the latest save was damaged and this is the one before it; samples it names are not on the card; a
// project from before N-C5 had its CATHODE lanes turned to PRISM's nearest, and what of it did not fit. The last is told second when one of the others came first.
void SongLoads::says(Face face, bool fellBack, int missing, int reset, int lost) {
    const Toast converted = lost ? Toast::LoadedLocksLost : Toast::OldSoundsConverted;
    if (fellBack) p.say(Toast::OlderSaveLoaded);
    else if (missing) p.say(Toast::SamplesMissing, missing);
    else if (reset) p.say(converted, lost ? lost : reset);
    else p.say(face == Face::AsLeft ? Toast::LoadedLeft : face == Face::AsSaved ? Toast::LoadedSaved : Toast::Loaded, pj_.name);
    if (reset && (fellBack || missing)) p.toasts().then({converted, lost ? lost : reset});
    if (const char* kit = kitMissing()) p.toasts().then({Toast::SlotKitMissing, 0, 0, kit});
}

// ---- a song chosen while another plays (app/SongSwap.h). Not while a take is being recorded or a song is made by playing it (those stop
// first, as ever), and not on a build with no second project.
bool SongLoads::besides() const {
    return tp_.playing && tp_.song.other && !tp_.draft.on && host_.songMayWait() && !p.exportSession().running();
}
// How many steps the song has left, in its last slot; -1 before that, and while anything but the song's row plays.
int SongLoads::stepsLeft() const {
    if (!tp_.playing || !tp_.songPlaying || tp_.songAside || tp_.rowNext != RowNext::None || tp_.playRow + 1 != pj_.rowLen) return -1;
    return tp_.repLeft * pj_.grounds[pj_.row[tp_.playRow].ground].bars * cap::kStepsPerBar - tp_.pstep;
}
void SongLoads::loadBeside(int i, bool wire) {
    Project& next = *tp_.song.other;
    const auto waits = [&] {
        p.say(next_.end ? Toast::SongAtEnd : Toast::SongNext, next.name);
        p.dirty();
    };
    if (next_.end && !next_.posted && next_.slot == i) {   // chosen again: the end is too far off, the bar line will do
        next_.end = false;
        waits();
        return;
    }
    knowsTape();   // (now, while the card's room is free: when the other lands there is no time to)
    foundAgain();
    callsOff();   // (the last one chosen is the one that comes)
    otherGoes();  // (it may have finished one that had just landed)
    Next n;
    n.on = true;
    n.slot = (int16_t)i;
    n.wire = wire;
    n.bar = tp_.gstep / cap::kStepsPerBar;
    if (i < 0) {   // (the firmware's own: nothing can go wrong with it)
        makeFactoryProject(i + kFactoryProjects, next, card_.kits());
    } else {
        // read first: a slot that cannot be read changes nothing, and what plays plays on
        int missing = 0;
        card_.busy(Toast::Loading);
        n.face = faceOf(i, wire);
        const Project* read = reads(i, n.face, missing);
        if (!read) {
            saysUnread(i);
            return;
        }
        n.tape = p.cardSlots().tape(i);
        next = *read;   // (the card's room is free again: the keep and the phrases use it while this one waits)
        n.missing = (int16_t)missing;
        n.fellBack = card_.loadFellBack();
        n.reset = (int16_t)oldSoundsConverted();
        n.lost = (int16_t)oldLocksLost();
    }
    next.clock = pj_.clock;   // (what the band follows is the stage's: a song kept with CLOCK on MIDI would wait here for a clock nobody sends)
    n.end = stepsLeft() > cap::kStepsPerBar;
    next_ = n;
    card_.songWaits(&next);
    waits();
}
// The song that waits gives up its line: another was chosen, or the music stopped. If it has landed meanwhile it comes in whole first. It is
// still the next one (tick posts it again) until something else is written where it waits; an UNDO called off is not made.
void SongLoads::callsOff() {
    SongSwapLog& s = tp_.song;
    if (s.waits()) {
        const AudioHold hold(engine_);
        if (s.waits()) {
            s.posted = s.landed;
            tp_.rowNext = RowNext::None;
        }
    }
    whole();
    next_.posted = false;
    if (next_.back && tp_.playing) {
        undo_.songTurns(false);
        next_ = Next();
    }
}
void SongLoads::tick() {
    SongSwapLog& s = tp_.song;
    Next& n = next_;
    otherGoes();
    leftEnds(false);
    if (s.settled != s.landed) {   // it landed: the rest of it, a piece a hold, before anything can queue a Ground or play the row
        for (int i = 0; i < songswap::kRestPieces; ++i) {
            const AudioHold hold(engine_);
            songswap::rest(pj_, *s.other, i, s.ground < kGrounds ? s.ground : 0, s.row, s.need);
        }
        s.settled = s.landed;
        if (n.back) cameBack(n);
        else landed();
        return;
    }
    if (!n.on) return;
    if (!tp_.playing) {   // stopped meanwhile: as any load while stopped
        callsOff();
        n.on = false;
        card_.songWaits(nullptr);
        if (n.back) {   // (the journal has it: as UNDO does stopped)
            const bool again = n.back == ByRedo;
            undo_.songTurns(false);
            n = Next();
            host_.undoNow(again);
            return;
        }
        p.slot_ = n.slot;
        load(n.wire);
        return;
    }
    if (n.posted) return;
    if (card_.songLost()) {   // (it would come in with silent lanes: what plays is whole)
        callsOff();
        n = Next();
        card_.songWaits(nullptr);
        p.say(Toast::SongStays);
        p.dirty();
        return;
    }
    const int left = stepsLeft();
    if (n.end && left > cap::kStepsPerBar) return;   // (chosen in the song's last slot: posted in the last bar, it lands where the song ends)
    if (!card_.songReady() && tp_.gstep / cap::kStepsPerBar <= n.bar && (left < 0 || pj_.rowLoop)) return;   // (its samples have until the first bar line, or the music would stop)
    Str<40> lab;
    undo_.lands(loadLabel(lab, n.slot, s.other->name), true);
    const songswap::SongStart start = songswap::startOf(*s.other);
    s.row = start.row;
    s.ground = start.ground;
    stages();
    {
        const AudioHold hold(engine_);
        s.back = false;
        s.posted = (uint8_t)(s.posted + 1);
        tp_.rowNext = RowNext::Loop;
        tp_.rowNextAt = (uint8_t)kGrounds;   // (no Ground of this project: the first of the other one, which the landing brings)
    }
    n.posted = true;
}
void SongLoads::landed() {
    const Next n = next_;
    next_ = Next();
    otherLeft();
    undo_.beside.ground = tp_.song.left;   // (the Ground the old song was left on goes back with it)
    undo_.settled();
    undo_.follows();   // (the landing is a gesture, and the rest of the song is in it)
    names(n.slot, pj_.name);
    cameFrom(n.slot, n.face);
    undo_.beside.tape = n.tape;
    if (!p.onItsTape()) undo_.beside.slot = kNoSlot;
    gesture_ = undo_.opened();
    otherIsOld_ = true;
    host_.songLanded(n.face == Face::AsLeft);
    engine_.wavesChanged();
    card_.songLanded();
    if (p.ps.mode == Mode::ProjectM) p.setMode(Mode::Play);
    says(n.face, n.fellBack, n.missing, n.reset, n.lost);
    p.dirty();
}

// UNDO or REDO of a change of song while the music plays, when the second project still holds the other song: no question and no stop.
bool SongLoads::canTurnBack(const Undo::Tag& t, bool again) const {
    return besides() && t.kind == Undo::Kind::Song && gesture_ && t.opened == gesture_ && otherIsOld_ == !again && !next_.on &&
           !tp_.song.waits() && tp_.song.settled == tp_.song.landed && !tp_.songKit.on;
}
bool SongLoads::turnsBack(const Undo::Tag& t, bool again) {
    if (!canTurnBack(t, again)) return false;
    otherGoes();
    Next n;
    n.on = n.posted = true;
    n.back = again ? ByRedo : ByUndo;
    next_ = n;
    undo_.songTurns(true);
    tp_.song.ground = tp_.song.left;
    tp_.song.row = 0;   // (back on the Ground it left, looping: where in its row it was is not kept)
    stages();
    {
        const AudioHold hold(engine_);
        tp_.song.back = true;
        tp_.song.posted = (uint8_t)(tp_.song.posted + 1);
        tp_.rowNext = RowNext::Loop;
        tp_.rowNextAt = (uint8_t)kGrounds;
    }
    p.say(Toast::SongNext, tp_.song.other->name);
    p.dirty();
    return true;
}
void SongLoads::cameBack(const Next& n) {
    const bool again = n.back == ByRedo;
    next_ = Next();
    otherLeft();
    undo_.swapped();
    const Undo::Tag* top = again ? undo_.next() : undo_.top();
    const Undo::Tag t = top ? *top : Undo::Tag();
    if (again) undo_.redo();
    else undo_.undo();
    undo_.asKept([this](auto&& back) { const AudioHold hold(engine_); back(); });
    otherIsOld_ = again;
    host_.songTurnedBack();
    engine_.wavesChanged();
    onTape();
    undo_.settled();
    card_.songLanded();
    p.say(again ? Toast::Redone : Toast::Undone, t.name.c_str());
    p.dirty();
}

// What the bar line brings of the coming song's phrases: those its first Ground plays. All of them where a card could give a lane another on
// that very line: one the row's first slot lands. (The table itself is empty there: the old song's cards go home on the line.)
SongNeed SongLoads::needs(const Project& next, int ground, bool row) const {
    bool card = false;
    if (row) for (int i = 0; i < next.nRowEvents && next.rowEvents[i].slot == 0; ++i) card |= next.rowEvents[i].what.kind == core::LandKind::CardLand;
    return songswap::needs(pj_, next, ground, card);
}
// The song that waits is made ready for its line: which of its phrases the line brings (app/SongSwap.h). Before it is posted
// (nothing else reads this until then, so the audio plays on); `ground` and `row` are set.
void SongLoads::stages() {
    SongSwapLog& s = tp_.song;
    const int ground = s.ground < kGrounds ? s.ground : 0;
    s.need = needs(*s.other, ground, s.row);
}
// The first kit the song's slots name that the card has none of, null: none.
const char* SongLoads::kitMissing() {
    if (!rowNamesKit(pj_)) return nullptr;
    const KitBank* bank = card_.kits();
    for (int s = 0; s < pj_.rowLen; ++s)
        if (const char* name = rowKitName(pj_, pj_.row[s].kit))
            if (!bank || bank->find(name) < 0) return name;
    return nullptr;
}

}  // namespace app
