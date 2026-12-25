#include "app/SongLoads.h"

#include "app/KitSwap.h"
#include "app/Panel.h"
#include "app/ProjectFile.h"
#include "app/Row.h"
#include "app/Toasts.h"

namespace app {

SongLoads::SongLoads(Panel& panel, SongHost& host)
    : p(panel), host_(host), pj_(panel.project()), tp_(panel.transport()), card_(panel.card()), engine_(panel.engine()), cardSlots_(panel.cardSlots()),
      undo_(panel.undoing()), toasts_(panel.toasts()) {}

void SongLoads::load() {
    const int i = p.slot_;
    SlotInfo si;
    if (i >= 0 && !cardSlots_.info(i, si)) {
        p.say(Toast::SlotEmpty, i + 1);
        return;
    }
    if (!next_.on) {   // (one that waits for its bar has said what it leaves)
        left_.clear();
        if (i != undo_.beside.slot && host_.songEdited()) left_.add(pj_.name);   // (before the read: both use the card's room)
    }
    if (besides()) { loadBeside(i); return; }
    if (tp_.playing) host_.songStops();
    int missing = 0;
    if (i < 0) {                              // (the firmware's own: nothing can go wrong with it)
        host_.songLeaves();
        names(i, factoryProjectName(i + kFactoryProjects));
        card_.loadFactory(i + kFactoryProjects, pj_);
        undo_.beside.slot = i;
        host_.songLoaded();
        says(false, 0, 0, 0);
        return;
    }
    // read first: a slot that cannot be read costs neither the project in memory nor the undo waiting on the copy
    card_.busy(Toast::Loading);
    if (!card_.peekSlot(i, missing)) {
        saysUnread(i);
        return;
    }
    host_.songLeaves();
    card_.takePeek(pj_);
    names(i, nullptr);
    undo_.beside.slot = i;
    host_.songLoaded();
    says(card_.loadFellBack(), missing, oldSoundsConverted(), oldLocksLost());
}
void SongLoads::saysUnread(int slot) {
    if (card_.cardProblem() == Toast::NoCard) p.say(Toast::NoCard);
    else p.say(Toast::SlotUnreadable, slot + 1);
}
// What UNDO calls a song load: the slot's number, or the name of one of the firmware's own (slot under 0).
static const char* loadLabel(Str<40>& lab, int slot, const char* name) {
    if (slot < 0) lab.add("LOAD OF ").add(name);
    else lab.add("LOAD OF SLOT ").num(slot + 1);
    return lab.c_str();
}
void SongLoads::names(int slot, const char* name) {
    Str<40> lab;
    undo_.name(loadLabel(lab, slot, name), true, Undo::Kind::Song);
}
// What a load says, the worst first: the latest save was damaged and this is the one before it; samples it names are not on the card; a
// project from before N-C5 had its CATHODE lanes turned to PRISM's nearest, and what of it did not fit. The last is told second when one of the others came first; else a song
// left with changes no save holds is (UNDO brings it back with them).
void SongLoads::says(bool fellBack, int missing, int reset, int lost) {
    const Toast converted = lost ? Toast::LoadedLocksLost : Toast::OldSoundsConverted;
    if (fellBack) p.say(Toast::OlderSaveLoaded);
    else if (missing) p.say(Toast::SamplesMissing, missing);
    else if (reset) p.say(converted, lost ? lost : reset);
    else p.say(Toast::Loaded, pj_.name);
    if (reset && (fellBack || missing)) toasts_.then({converted, lost ? lost : reset});
    else if (left_.size()) toasts_.then({Toast::SongNotSaved, 0, 0, left_.c_str()});
    if (const char* kit = kitMissing()) toasts_.then({Toast::SlotKitMissing, 0, 0, kit});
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
void SongLoads::loadBeside(int i) {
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
    callsOff();   // (the last one chosen is the one that comes)
    Next n;
    n.on = true;
    n.slot = (int16_t)i;
    n.bar = tp_.gstep / cap::kStepsPerBar;
    if (i < 0) {   // (the firmware's own: nothing can go wrong with it)
        makeFactoryProject(i + kFactoryProjects, next, card_.kits());
    } else {
        // read first: a slot that cannot be read changes nothing, and what plays plays on
        int missing = 0;
        card_.busy(Toast::Loading);
        const Project* read = card_.peekSlot(i, missing);
        if (!read) {
            saysUnread(i);
            return;
        }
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
        load();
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
    undo_.beside.ground = tp_.song.left;   // (the Ground the old song was left on goes back with it)
    undo_.settled();
    undo_.follows();   // (the landing is a gesture, and the rest of the song is in it)
    names(n.slot, pj_.name);
    undo_.beside.slot = n.slot;
    gesture_ = undo_.opened();
    otherIsOld_ = true;
    host_.songLanded();
    engine_.wavesChanged();
    card_.songLanded();
    if (p.ps.mode == Mode::ProjectM) p.setMode(Mode::Play);
    says(n.fellBack, n.missing, n.reset, n.lost);
    p.dirty();
}

// UNDO or REDO of a change of song while the music plays, when the second project still holds the other song: no question and no stop.
bool SongLoads::canTurnBack(const Undo::Tag& t, bool again) const {
    return besides() && t.kind == Undo::Kind::Song && gesture_ && t.opened == gesture_ && otherIsOld_ == !again && !next_.on &&
           !tp_.song.waits() && tp_.song.settled == tp_.song.landed && !tp_.songKit.on;
}
bool SongLoads::turnsBack(const Undo::Tag& t, bool again) {
    if (!canTurnBack(t, again)) return false;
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
    undo_.swapped();
    const Undo::Tag* top = again ? undo_.next() : undo_.top();
    const Undo::Tag t = top ? *top : Undo::Tag();
    if (again) undo_.redo();
    else undo_.undo();
    undo_.asKept([this](auto&& back) { const AudioHold hold(engine_); back(); });
    otherIsOld_ = again;
    host_.songTurnedBack();
    engine_.wavesChanged();
    if (undo_.beside.slot >= 0 && !cardSlots_.has((int)undo_.beside.slot)) undo_.beside.slot = kNoSlot;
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
