#include "app/SongLoads.h"

#include "app/SongNames.h"
#include "app/KitSwap.h"
#include "app/Panel.h"
#include "app/ProjectFile.h"
#include "app/ProjectMark.h"
#include "app/Row.h"
#include "app/Toasts.h"
#include "core/Cold.h"

namespace app {

SongLoads::SongLoads(Panel& panel, SongHost& host)
    : p(panel),
      host_(host),
      pj_(panel.project()),
      tp_(panel.transport()),
      card_(panel.card()),
      engine_(panel.engine()),
      undo_(panel.undoing()) {}

void SongLoads::load(bool wire) { load(p.slot_, wire); }
void SongLoads::load(int i, bool wire) {
    if (!besides() && takeOpen()) {
        p.say(Toast::TakeIsOpen);
        return;
    }
    if (i >= 0 && !wire && p.takesBefore())
        host_.saveStops(i);   // it would write over the one asked for; what it had stays beside the slot
    host_.saveGoes();
    otherGoes();
    leftEnds(true);
    SlotInfo si;
    if (i >= 0 && !p.cardSlots().info(i, si)) {
        p.say(Toast::SlotEmpty, i + 1);
        return;
    }
    if (wire && i >= 0 && i == goesTo() && host_.songEdited()) {
        stays();
        return;
    }
    if (besides()) {
        loadBeside(i, wire);
        return;
    }
    if (tp_.playing) host_.songStops();
    int missing = 0;
    Face face = faceOf(i, wire);
    p.before_ = -1;
    goes();   // before the read: both use the card's room
    if (ofFirmware(i)) {
        host_.songLeaves();
        names(i, factoryProjectName(i + kFactoryProjects));
        card_.loadFactory(i + kFactoryProjects, pj_);
        cameFrom(i, face);
        host_.songLoaded(false);
        says(face, false, 0);
        return;
    }
    // Read first: a slot that can't be read costs neither the project in memory nor the undo.
    card_.busy(Toast::Loading);
    if (!reads(i, face, missing)) {
        saysUnread(i);
        return;
    }
    host_.songLeaves();
    card_.takePeek(pj_);
    names(i, pj_.name);
    cameFrom(i, face);
    host_.songLoaded(changed(face));
    says(face, card_.loadFellBack(), missing);
}
void SongLoads::loadFile(const char* path) {
    const SongFile f = p.files().openSong(path);
    if (f == SongFile::None) {
        p.say(p.cardFailure() == Toast::NoCard ? Toast::NoCard : Toast::FileUnreadable);
        return;
    }
    if (f == SongFile::Other && next_.on && next_.slot == kFileRow) {   // half of it may be read
        callsOff();
        next_ = Next();
        card_.songWaits(nullptr);
    }
    load(kFileRow, false);
}
// An unkept take lies in the free end of the samples' memory, which a load while stopped empties. Leaving the REC
// screen keeps it; a Program Change, or a song whose bar never came, does not leave it.
bool SongLoads::takeOpen() {
    p.recSession().refresh();
    return p.recSession().status().state != REC_IDLE;
}
// A Program Change asked for the song in memory, which has unsaved changes: it plays on, and a waiting one is dropped.
void SongLoads::stays() {
    if (next_.on) {
        callsOff();
        next_ = Next();
        card_.songWaits(nullptr);
    }
    p.say(Toast::LoadedLeft, pj_.name);
    p.dirty();
}
// The one with changes, if any; asked again from that one, the saved one.
SongLoads::Face SongLoads::faceOf(int slot, bool wire) {
    if (slot < 0) return Face::Only;
    if (!wire && p.takesBefore()) return Face::AsBefore;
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
    if (face == Face::AsBefore) return card_.peekBefore(slot, missing);
    return card_.peekSlot(slot, missing);
}
void SongLoads::cameFrom(int slot, Face face) {
    undo_.beside.slot = (int8_t)slot;
    undo_.beside.tape = p.cardSlots().tape(slot);
    undo_.beside.apart = face == Face::AsSaved || face == Face::AsBefore;
}
bool SongLoads::keepsTwo() const {
    SlotInfo si;
    const Beside& b = undo_.beside;
    if (!b.apart || b.slot < 0 || !p.onItsTape()) return false;
    const bool onItsWay = leftTo_ == b.slot && fresh_.row == kNoSlot;
    return onItsWay || (p.cardSlots().info(b.slot, si) && si.left);
}
int SongLoads::goesTo() const {
    const int slot = undo_.beside.slot;
    return slot >= 0 && p.onItsTape() && !keepsTwo() ? slot : kNoSlot;
}

void SongLoads::goes() {
    knowsTape();   // REDO brings back only what the load changed of it
    foundAgain();
    if (!host_.songEdited()) return;
    const bool opened = undo_.beside.apart;
    if (wrote(p.clean()) && takesSlot(pj_)) {
        promised(p.clean());
        undo_.saved(undo_.beside.slot);   // as a save: the name and slot stay, whatever is undone
    }
    leaves(p.clean(), goesTo(), opened);
}
// Once, for a song the device started with. Must run before p.clean(), which may use the same room.
void SongLoads::knowsTape() {
    Beside& b = undo_.beside;
    if (b.notes || !ofFirmware(b.slot)) return;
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
    Str<24> name;
    if (nameOfFirmware(song.name)) nextName(p.cardSlots(), projectMark(song), 1, name);
    else host_.copyName(song.name, name);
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
// the same, or its beginning and a number
static bool nameOf(const char* of, const char* name) {
    if (!strcmp(of, name)) return true;
    size_t n = strlen(of);
    const size_t all = n;
    while (n && of[n - 1] >= '0' && of[n - 1] <= '9') --n;
    return n > 1 && n < all && of[n - 1] == ' ' && !strncmp(of, name, n - 1);
}
// The power went after a song got its slot and before the kept work said so: finds that slot, so it takes no second
// one.
void SongLoads::foundAgain() {
    const bool began = began_;
    began_ = false;
    if (undo_.beside.slot >= 0 || !host_.songEdited()) return;
    char was[sizeof(pj_.name)];
    memcpy(was, pj_.name, sizeof(was));
    p.cardSlots().ensureRead();
    // the song under the name of the slots `fits` says yes to
    const auto isIn = [&](auto&& fits) {
        for (int at = 0; at < kCardSlots; ++at) {
            SlotInfo si;
            if (!p.cardSlots().info(at, si) || !fits(si.name)) continue;
            memset(pj_.name, 0, sizeof(pj_.name));
            memcpy(pj_.name, si.name, strnlen(si.name, sizeof(pj_.name) - 1));
            if (!card_.slotHas(at, p.clean())) continue;
            undo_.beside.slot = (int8_t)at;
            promised(p.clean());
            undo_.saved(at);
            return true;
        }
        memcpy(pj_.name, was, sizeof(was));
        return false;
    };
    if (isIn([&](const char* n) { return began ? nameOf(n, was) : !strcmp(n, was); }) || !nameOfFirmware(was)) return;
    // the names it would have got, up to the first that is free: that one it did not get
    uint32_t at = projectMark(p.clean());
    for (int tries = 0; tries < kNamesMade; ++tries, ++at) {
        Str<24> made;
        if (!nameAt(at, made)) continue;
        if (nameIsFree(p.cardSlots(), made.c_str()) || isIn([&](const char* n) { return !strcmp(n, made.c_str()); }))
            return;
    }
}
void SongLoads::aside(bool on) {
    aside_ = on;
    if (on || p.onItsTape()) return;
    onTape();
    undo_.settled();
}
void SongLoads::onTape() {
    if (aside_ || p.onItsTape()) return;   // aside: clean() would write over the song
    Beside& b = undo_.beside;
    if (lost_.row != kNoSlot && b.mark == lost_.mark) {
        b.slot = lost_.row;
        b.tape = lost_.tape;
        b.apart = b.slot >= 0;
    }
    if (!p.onItsTape()) b.slot = kNoSlot;
    b.mark = ~projectMark(p.clean());   // no slot has it
}
void SongLoads::leaves(const Project& song, int slot, bool opened) {
    leftEnds(true);
    left_.clear();
    left_.add(song.name);
    tell_ = full_ ? Toast::SongNoSlot : Toast::SongNotSaved;
    full_ = false;
    leftAt_ = (int8_t)slot;
    if (slot < 0 || !p.cardSlots().has(slot)) return;
    leftTo_ = (int8_t)slot;
    card_.keepLeft(slot, song, fresh_.row != kNoSlot, opened);
    host_.keepAgain();   // the card does one at a time
}
void SongLoads::otherLeft() {
    otherFrom_ = (int8_t)goesTo();
    otherOpened_ = undo_.beside.apart;
    other_ = host_.leftEdited(*tp_.song.other);
    if (!other_ || !wrote(*tp_.song.other) || !takesSlot(*tp_.song.other)) return;
    promised(*tp_.song.other);
    undo_.left(*tp_.song.other);
    otherFrom_ = (int8_t)goesTo();
}
void SongLoads::otherGoes() {
    if (!other_) return;
    other_ = false;
    leaves(*tp_.song.other, otherFrom_, otherOpened_);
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
            if (undo_.beside.slot == to) {
                onTape();
                undo_.settled();
            }
        }
        fresh_.row = kNoSlot;
        p.dirty();
    }
    if (left_.empty()) return;
    p.toasts().then({tell_, leftAt_ + 1, 0, left_.c_str()}, true);   // after the load's own message
    left_.clear();
}

void SongLoads::saysUnread(int slot) {
    if (card_.cardProblem() == Toast::NoCard) p.say(Toast::NoCard);
    else if (slot < 0) p.say(Toast::FileUnreadable);
    else p.say(Toast::SlotUnreadable, slot + 1);
}
// slot under 0: the firmware's, by name
DBOY_COLD static const char* loadLabel(Str<40>& lab, int slot, const char* name) {
    if (slot < 0) lab.add("LOAD OF ").add(name);
    else lab.add("LOAD OF SLOT ").num(slot + 1);
    return lab.c_str();
}
void SongLoads::names(int slot, const char* name) {
    Str<40> lab;
    undo_.name(loadLabel(lab, slot, name), true, Undo::Kind::Song);
}
void SongLoads::says(Face face, bool fellBack, int missing) {
    if (fellBack) p.say(Toast::OlderSaveLoaded);
    else if (missing) p.say(Toast::SamplesMissing, missing);
    else
        p.say(face == Face::AsBefore      ? Toast::LoadedBefore
                  : face == Face::AsLeft  ? Toast::LoadedLeft
                  : face == Face::AsSaved ? Toast::LoadedSaved
                                          : Toast::Loaded,
              pj_.name);
    if (const char* kit = kitMissing()) p.toasts().then({Toast::SlotKitMissing, 0, 0, kit});
}

// Not while a take is recorded or a song is made by playing it, nor without a second project.
bool SongLoads::besides() const {
    return tp_.playing && tp_.song.other && !tp_.draft.on && host_.songMayWait() && !p.exportSession().running();
}
// Only in the song's last slot; -1 before, or while anything but the song plays.
int SongLoads::stepsLeft() const {
    if (!tp_.playing || !tp_.songPlaying || tp_.songAside || tp_.rowNext != RowNext::None ||
        tp_.playRow + 1 != pj_.rowLen)
        return -1;
    return tp_.repLeft * pj_.grounds[pj_.row[tp_.playRow].ground].bars * cap::kStepsPerBar - tp_.pstep;
}
void SongLoads::loadBeside(int i, bool wire) {
    Project& next = *tp_.song.other;
    const auto waits = [&] {
        p.queued();
        p.dirty();
    };
    if ((next_.end || next_.reading) && !next_.posted && next_.slot == i) {   // chosen again: at the bar line
        next_.end = false;
        waits();
        return;
    }
    knowsTape();   // now, while the card's room is free: at the landing there is no time
    foundAgain();
    callsOff();   // the last one chosen is the one that comes
    otherGoes();
    card_.leftCopied();
    card_.songWaits(nullptr);   // the second project is written over: nobody may read it
    const Next before = next_;
    Next n;
    n.on = true;
    n.slot = (int16_t)i;
    n.wire = wire;
    n.bar = tp_.gstep / cap::kStepsPerBar;
    n.end = stepsLeft() > cap::kStepsPerBar;
    if (ofFirmware(i)) {
        makeFactoryProject(i + kFactoryProjects, next, card_.kits());
        card_.songWaits(&next);
    } else {
        n.reading = true;
        n.face = faceOf(i, wire);
        p.before_ = -1;
        n.tape = p.cardSlots().tape(i);
    }
    next_ = n;
    if (n.reading && readsOn(true) == SongRead::Failed) {   // the one chosen before still comes
        next_ = before.reading ? Next() : before;
        if (next_.on) card_.songWaits(&next);
        return;
    }
    gesture_ = 0;   // UNDO finds the song before no more
    if (next_.on) waits();
}
SongRead SongLoads::readsOn(bool first) {
    Next& n = next_;
    Project& song = *tp_.song.other;
    int missing = 0;
    SongRead r = card_.readSong(n.slot, which(n.face), song, missing, first);
    if (r != SongRead::More && r != SongRead::Whole && n.face == Face::AsLeft) {
        const SongRead was = r;
        n.face = Face::AsSaved;
        r = card_.readSong(n.slot, Which::Saved, song, missing, true);
        if (r == SongRead::Failed && was == SongRead::Spoilt) r = was;
    }
    if (r == SongRead::More) return r;
    if (r != SongRead::Whole) {
        saysUnread(n.slot);
        n = Next();
        p.dirty();
        return r;
    }
    n.reading = false;
    n.bar = tp_.gstep / cap::kStepsPerBar;
    n.missing = (int16_t)missing;
    n.fellBack = card_.loadFellBack();
    card_.songWaits(&song);
    return r;
}
// The waiting song gives up its line; one that has landed comes in whole first. tick posts it again unless something
// else is written in its place.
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
    if (s.settled != s.landed) {   // the rest, a piece per hold, before anything can queue a Ground or play the row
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
    if (!tp_.playing) {
        callsOff();
        n.on = false;
        card_.songWaits(nullptr);
        if (n.back) {   // the journal has it
            const bool again = n.back == ByRedo;
            undo_.songTurns(false);
            n = Next();
            host_.undoNow(again);
            return;
        }
        const bool wire = n.wire;
        const int slot = n.slot;
        if (slot >= kDemoRow) p.slot_ = slot;
        p.before_ = n.face == Face::AsBefore ? n.slot : -1;
        n = Next();
        load(slot, wire);
        return;
    }
    if (n.posted) return;
    if (n.reading) {
        readsOn(false);
        return;
    }
    if (card_.songLost()) {   // it would come in with silent lanes
        callsOff();
        n = Next();
        card_.songWaits(nullptr);
        p.say(Toast::SongStays);
        p.dirty();
        return;
    }
    const int left = stepsLeft();
    if (n.end && left > cap::kStepsPerBar) return;   // posted in the last bar, it lands where the song ends
    // its samples have until the first bar line, or the music would stop
    if (!card_.songReady() && tp_.gstep / cap::kStepsPerBar <= n.bar && (left < 0 || pj_.rowLoop)) return;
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
        tp_.rowNextAt = (uint8_t)kGrounds;   // none of this project's: the first of the other one
    }
    n.posted = true;
}
void SongLoads::landed() {
    const Next n = next_;
    next_ = Next();
    otherLeft();
    undo_.beside.ground = tp_.song.left;
    undo_.settled();
    undo_.follows();   // the landing is a gesture, and holds the rest of the song too
    names(n.slot, pj_.name);
    cameFrom(n.slot, n.face);
    undo_.beside.tape = n.tape;
    if (!p.onItsTape()) undo_.beside.slot = kNoSlot;
    gesture_ = undo_.opened();
    otherIsOld_ = true;
    host_.songLanded(changed(n.face));
    engine_.wavesChanged();
    card_.songLanded();
    if (p.ps.mode == Mode::ProjectM) p.setMode(Mode::Play);
    says(n.face, n.fellBack, n.missing);
    p.dirty();
}

bool SongLoads::canTurnBack(const Undo::Tag& t, bool again) const {
    return besides() && t.kind == Undo::Kind::Song && gesture_ && t.opened == gesture_ && otherIsOld_ == !again &&
        !next_.on && !tp_.song.waits() && tp_.song.settled == tp_.song.landed && !tp_.songKit.on;
}
bool SongLoads::turnsBack(const Undo::Tag& t, bool again) {
    if (!canTurnBack(t, again)) return false;
    otherGoes();
    card_.leftCopied();
    Next n;
    n.on = n.posted = true;
    n.back = again ? ByRedo : ByUndo;
    next_ = n;
    undo_.songTurns(true);
    tp_.song.ground = tp_.song.left;
    tp_.song.row = 0;   // looping: where it was in its row is not kept
    stages();
    {
        const AudioHold hold(engine_);
        tp_.song.back = true;
        tp_.song.posted = (uint8_t)(tp_.song.posted + 1);
        tp_.rowNext = RowNext::Loop;
        tp_.rowNextAt = (uint8_t)kGrounds;
    }
    p.queued();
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
    undo_.asKept([this](auto&& back) {
        const AudioHold hold(engine_);
        back();
    });
    otherIsOld_ = again;
    host_.songTurnedBack();
    engine_.wavesChanged();
    onTape();
    undo_.settled();
    host_.looksUnsaved();
    card_.songLanded();
    p.say(again ? Toast::Redone : Toast::Undone, t.name.c_str());
    p.dirty();
}

// The phrases the bar line must bring: the first Ground's, or all if a card in the first slot could give a lane
// another. The old song's cards go home on the line, so only the row counts.
SongNeed SongLoads::needs(const Project& next, int ground, bool row) const {
    bool card = false;
    if (row)
        for (int i = 0; i < next.nRowEvents && next.rowEvents[i].slot == 0; ++i)
            card |= next.rowEvents[i].what.kind == core::LandKind::CardLand;
    return songswap::needs(pj_, next, ground, card);
}
// Set `ground` and `row` first, and call before posting: until then nothing else reads this.
void SongLoads::stages() {
    SongSwapLog& s = tp_.song;
    const int ground = s.ground < kGrounds ? s.ground : 0;
    s.need = needs(*s.other, ground, s.row);
}
const char* SongLoads::kitMissing() {
    if (!rowNamesKit(pj_)) return nullptr;
    const KitBank* bank = card_.kits();
    for (int s = 0; s < pj_.rowLen; ++s)
        if (const char* name = rowKitName(pj_, pj_.row[s].kit))
            if (!bank || bank->find(name) < 0) return name;
    return nullptr;
}

}   // namespace app
