#include "app/Ui.h"
#include "app/FxParams.h"
#include "app/KnobWords.h"
#include "app/Toasts.h"

#include <string.h>

// MIDI DIN control (#400; the map is midi/ControlMap.h, the table for players docs/MIDI.md). A switcher or controller does what the panel's own
// keys do, through the same paths: PC is a slot LOAD (stops what plays; one undo takes it back), CC69 picks a Ground (playing, it queues for the
// end of this one), PUNCH is the FX desk's knob, a THROW is a latched throw into slot A or B (the screen shows it; FX + the lane key lets it go too).
// The slot and insert switches are the device's, not the project's: they hold across loads and Grounds until the controller flips them back.
namespace app {

static_assert(midi::ControlMap::kSlots == kCardSlots, "PC reaches every card slot, and only those");

static uint32_t midiRun(midi::Ctl what, int index) { return Undo::kRunMidi + ((uint32_t)what + 1) * 256 + (uint32_t)index * 8192; }   // (one control still moving is one gesture)

void Ui::midiIn(const midi::Event& e) {
    if (show_.on) return;   // (nobody is playing: a wire does not end the show, and changes nothing in it)
    songs_.whole();
    if (e.type == midi::Type::ControlChange || e.type == midi::Type::ProgramChange || e.type == midi::Type::NoteOn) {
        came_ = {e, clock_.nowMs()};
        if (onCables()) dirty();
    }
    if (e.type == midi::Type::ControlChange && !exportSess_.running()) {
        constexpr uint32_t kHalfMs = 20;   // the two halves of one fader come together
        const bool near = movedCc_.channel == e.channel && clock_.nowMs() - movedCc_.at < kHalfMs;
        if (midi::ControlMap::halfOf(e.data1) == movedCc_.cc && near && learned_.find(movedCc_.cc, e.channel) >= 0 && learned_.find(e.data1, e.channel) < 0) return;   // (the fine half of a fader that has a knob)
        if (learnKnob_.kind) {
            if (midi::ControlMap::names(e.data1)) return;
            movedCc_ = {e.data1, e.channel, clock_.nowMs()};
            learnFrom(e.data1, e.channel, e.data2);
            return;
        }
        if (const int half = midi::ControlMap::halfOf(movedCc_.cc) == e.data1 && near && learned_.find(e.data1, e.channel) < 0 ? learned_.find(movedCc_.cc, e.channel) : -1; half >= 0 && clock_.nowMs() - learnedAt_ < kHalfMs)
            learned_.at(half).cc = e.data1;   // (taught by its fine half, that came first)
        const int i = learned_.find(e.data1, e.channel);   // (before the map: a controller the player gave a knob has no other job)
        movedCc_ = {e.data1, e.channel, clock_.nowMs()};
        if (i >= 0) learned_.at(i).last = (int8_t)e.data2;
        if (onTaught()) { if (i >= 0) projectMode_.taughtMoved(i); dirty(); }   // (the page shows which it is)
        if (i >= 0) { (learned_.at(i).knob.kind == KnobRef::Morph ? morphWant_ : learned_.at(i).want) = (int8_t)e.data2; return; }
    }
    midi::Control c;
    if (midi::ControlMap::map(e, c) && !(e.type == midi::Type::ControlChange && refusedMoves(e, c))) midiControl(c);
}

// (noinline: its text must not lie on the stack under a knob's turn, which can end in a drawn screen)
__attribute__((noinline)) void Ui::writeLearned() {
    learnedDue_ = false;
    char text[LearnedList::kTextMax];
    const int n = learned_.print(text, sizeof(text));
    if (!card_.writeText(CardText::Controllers, text, (size_t)n) && card_.cardProblem() != Toast::None) say(card_.cardProblem());
}

__attribute__((noinline)) void Ui::writeCables() {
    cablesKept_ = tp_.wires;
    Str<Wires::kTextMax> text;
    cablesKept_.print(text);
    if (!card_.writeText(CardText::Cables, text.c_str(), (size_t)text.size()) && card_.cardProblem() != Toast::None) say(card_.cardProblem());
}

// What the sockets have to say on any page: another machine pressed START and nobody listens, or the two MIDI sockets are cabled together
void Ui::cablesTick() {
    constexpr uint32_t kPatchMs = 400;
    if (tp_.patchWaits && clock_.nowMs() - turnAt_ >= kPatchMs) tp_.patchWaits = 0;
    if (tp_.startsIgnored != startsIgnored_) { startsIgnored_ = tp_.startsIgnored; say(tp_.wires.get(Wire::ClockIn) ? Toast::FollyLeads : Toast::StartIgnored); }
    if ((tp_.midiLoops != 0) != loops_) { loops_ = !loops_; if (loops_) say(Toast::OutIsIn); dirty(); }
}

void Ui::midiKnobs() {
    songs_.whole();
    if (learnedDue_ && !tp_.playing && !exportSess_.running()) writeLearned();
    if (!tp_.playing && !exportSess_.running() && !(tp_.wires == cablesKept_) && clock_.nowMs() - turnAt_ >= kKeepMs) writeCables();   // (once, when the knob rests)
    if (morphWant_ >= 0) { const int cc = morphWant_; morphWant_ = -1; if (!exportSess_.running()) { ownSounds(); morphTo(cc); } }
    const int g = tp_.pat < kGrounds ? tp_.pat : 0;
    for (int i = 0; i < learned_.count(); ++i) {
        Learned& l = learned_.at(i);
        if (l.want < 0) continue;
        const int cc = l.want;
        l.want = -1;
        ownSounds();
        LearnedSpot s;
        if (exportSess_.running() || !knobSpot(pj_, g, l.knob, s)) continue;
        const int v = ccValue(s, cc);
        const TempEdit to{(uint32_t)((uint8_t*)s.at - (uint8_t*)&pj_), 0, (uint8_t)s.wide, 0};
        if (tempGet(pj_, to) == v) continue;
        if (tp_.playing) touched();
        else wireTouched();
        undo_.begin(clock_.nowMs(), midiRun(midi::Ctl::Knob, i));
        Str<40> what;   // (by the names a hand's turn has)
        undo_.name(what.add(ofAll(l.knob) ? "ALL " : "").add(knobWords(pj_, g, l.knob).knob.c_str()).c_str());
        tempTurn(nullptr, v, &to);
        if (l.knob.unit == core::unit::Sampler) sampleKnobTurned(l.knob.at, kLanePageIds[l.knob.index / kParamsPerPage], l.knob.index % kParamsPerPage);
        dirty();
    }
}

// The pedal leaves its rest: TEMP is held, by it. It moves: every value goes that far. Back at its rest the hold is let go, on TEMP LAND's line, with
// everything home already. Nothing waits for it, and it is no gesture: the song is what it is with the pedal at rest. While the TEMP key is down the hold is the hand's, and the pedal waits.
void Ui::morphTo(int cc) {
    const bool rest = cc <= MorphHold::kRest;
    const auto gone = [this](uint32_t off) { morph_.drop(pj_, groundNow(), off); };
    morphAt_ = cc;
    if (!temp_.byPedal()) {
        if (rest || temp_.held()) return;
        if (!morph_.count()) { say(Toast::NothingToMorph); return; }
        homeCount_ = 0;
        morph_.starts();
        temp_.lateWrites(pj_, groundNow());
        temp_.pedalPress(pj_);
        say(Toast::Morphing);
    }
    if (rest) { hand_.pedalRests(taking()); temp_.pedalRests(pj_, groundNow(), gone); tempUp(); }
    else { temp_.theirs(pj_, groundNow(), gone); tempTurn(nullptr, cc, nullptr); }
    dirty();
}

// The card came after the start: its two lists are read now, before one of ours is written over them. What was taught or turned meanwhile stays
DBOY_COLD __attribute__((noinline)) void Ui::readLate() {
    const LearnedList ours = learned_;
    const Wires turned = tp_.wires;
    const bool cables = !(turned == cablesKept_);
    char text[LearnedList::kTextMax];
    if (card_.readText(CardText::Controllers, text, sizeof(text), false)) learned_.parse(text);
    if (card_.readText(CardText::Cables, text, sizeof(text), false)) tp_.wires.parse(text);
    cablesKept_ = tp_.wires;
    if (cables) tp_.wires = turned;
    for (int i = 0; i < ours.count(); ++i) learned_.learn(ours.at(i).cc, ours.at(i).channel, ours.at(i).knob);
    learnedDue_ = ours.count() > 0;
    listsRead_ = true;
    dirty();
}

void Ui::readControllers() {
    listsRead_ = card_.cardProblem() == Toast::None;
    char text[LearnedList::kTextMax];
    if (card_.readText(CardText::Controllers, text, sizeof(text), false)) learned_.parse(text);
    if (card_.readText(CardText::Cables, text, sizeof(text), false)) tp_.wires.parse(text);
    cablesKept_ = tp_.wires;
    readFinds();
    readKnock();
}

// A knob is known by the number it turns: its row's, or the one its page says. Nothing is turned to find out, so the song, a take, UNDO and the audio
// never know that it was asked.
KnobRef Ui::knobOf(const Bind& bd) {
    const int g = tp_.pat < kGrounds ? tp_.pat : 0;
    const auto named = [&](const void* at) {   // (a step's extras and REC's settings are not in the project)
        const size_t off = (size_t)((uintptr_t)at - (uintptr_t)&pj_);
        return off < sizeof(Project) ? knobAt(pj_, g, (uint32_t)off) : KnobRef{};
    };
    if (bd.id == B::Table) return named(bindDesc(bd.bd).ref(bindCtx(bd)));
    if (bd.id == B::Param && isSamplerPart(ps.sel) && lanePageIndex(ps.page) >= 0 && lockPos() < 0) {
        LearnedSpot s;
        const PageKnob at = pageKnob(ps.page, bd.arg);
        const KnobRef k{KnobRef::Value, (uint8_t)ps.sel, (uint8_t)(lanePageIndex(at.page) * kParamsPerPage + at.param), core::unit::Sampler};
        return knobSpot(pj_, g, k, s) ? k : KnobRef{};
    }
    if (controller().visit(bd)) return {};   // (it chooses)
    if (ps.mode == Mode::Fx) {
        const int at = slotPages_.slotIndex(bd);
        return at < 0 ? KnobRef{} : KnobRef{KnobRef::Effect, (uint8_t)ps.sel, (uint8_t)at, slotPages_.desc()->id};
    }
    return lockPos() < 0 ? named(controller().value(bd)) : KnobRef{};   // (a step's own value has no name)
}

bool Ui::learnTurn(const Bind& bd, const char* name) {
    infoUsed_ = infoKnob_ = true;
    learnKnob_ = knobOf(bd);
    return learnAsk(name);
}

bool Ui::learnAsk(const char* name) {
    learnName_.clear();
    learnName_.add(name);
    refused_ = Refused{};
    if (!learnKnob_.kind) { refuse(); return false; }
    say(Toast::MoveController);
    return true;
}

// A knob that can't have a controller was asked for one. The controller moved next was meant for it, so its fixed job (midi/ControlMap.h) waits until it
// has rested. One that the player taught a knob, or that has no job, never comes here; and a throw let go is always let go.
void Ui::refuse() {
    if (strcmp(learnName_.c_str(), "-")) say(Toast::NotLearnable, learnName_.c_str());   // (an empty place has said why)
    refused_ = {true, 0, 0, clock_.nowMs()};
}

bool Ui::refusedMoves(const midi::Event& e, const midi::Control& c) {
    constexpr uint32_t kAsksMs = 10000, kRestsMs = 1000;
    if (c.what == midi::Ctl::Throw && !c.value) return false;
    const uint32_t now = clock_.nowMs(), since = now - refused_.at;
    if (refused_.waits && since < kAsksMs) refuse();
    else if (refused_.waits || refused_.cc != e.data1 + 1 || refused_.channel != e.channel || since >= kRestsMs) { refused_ = Refused{}; return false; }
    refused_ = {false, (int8_t)(e.data1 + 1), e.channel, now};
    return true;
}

bool Ui::learnKey(Key k) {
    refused_ = Refused{};
    if (infoDown_ && k == Key::StepK) {   // HARMONY held + TEMP: the controller moved next is MORPH's
        infoUsed_ = infoKnob_ = true;
        learnKnob_ = KnobRef{KnobRef::Morph, 0, 0, 0};
        learnName_.clear();
        learnName_.add("MORPH");
        say(Toast::MoveController);
        return true;
    }
    const bool asked = learnKnob_.kind != KnobRef::None || (infoDown_ && infoKnob_);
    const int i = learnKnob_.kind && k == Key::Clear ? learned_.find(learnKnob_) : -1;
    learnKnob_ = KnobRef{};
    if (k != Key::Clear || !asked) return false;
    if (i < 0) { say(Toast::ControllerNone, learnName_.c_str()); return true; }
    forget(i);
    return true;
}

void Ui::forgetTaught(int i) {
    if (i < 0 || i >= learned_.count()) return;
    const Learned& l = learned_.at(i);
    Str<8> cc;
    cc.add("CC ");
    cc.num(l.cc);
    if (confirmed(Ask::Forget, l.channel * (kCcTop + 1) + l.cc, Toast::ForgetAgain, cc.c_str())) forget(i);   // (of this one: a row that moved meanwhile is asked about by itself)
}

// CABLES: a turn, or a run of them within a second, is one thing UNDO takes back
void Ui::wireTurns(const Wires& was) {
    const uint32_t now = clock_.nowMs();
    if (!wireTurned_ || wiresBack_ || now - wireAt_ >= 1000) wiresWere_ = was;
    wireTurned_ = true;
    wiresBack_ = false;
    if (goneBack_) gone_ = Learned{}, goneBack_ = false;   // (what was undone before this is no longer REDO's)
    wireAt_ = now;
    unkeptAt_ = undo_.undos() + 1;
}

void Ui::clearCables() {
    Wires fresh;
    if (tp_.wires == fresh) { say(Toast::SocketsNew); return; }
    if (!confirmed(Ask::Sockets, 0, Toast::SocketsAgain)) return;
    wireTurned_ = false;
    wireTurns(tp_.wires);
    tp_.wires = fresh;
    turnAt_ = clock_.nowMs();   // (writeCables waits for the hand)
    say(Toast::SocketsNew);
}

bool Ui::undoDevice(bool again) {
    if (unkeptAt_ != undo_.undos() + 1) return false;   // (the song has changed since)
    Str<40> what;
    if (onCables() && wireTurned_ && wiresBack_ == again) {
        for (int i = 0; i < kWireCount; ++i) if (tp_.wires.get((Wire)i) != wiresWere_.get((Wire)i)) { if (what.n) { what.clear(); what.add("THE SOCKETS"); break; } what.add(kWires[i].name); }
        const Wires now = tp_.wires;
        tp_.wires = wiresWere_;
        wiresWere_ = now;
        wiresBack_ = !again;
    } else if (onTaught() && gone_.knob.kind && goneBack_ == again) {
        what.add("CC ").num(gone_.cc);
        if (again) learned_.forget(goneAt_);
        else {   // (there is room: a controller taught since ends this)
            learned_.learn(gone_.cc, gone_.channel, gone_.knob);
            learned_.lastTo(goneAt_);
            projectMode_.setTaughtRow(goneAt_);
        }
        goneBack_ = !again;
        learnedDue_ = true;
    } else return false;
    say(again ? Toast::Redone : Toast::Undone, what.c_str());
    dirty();
    return true;
}

void Ui::forget(int i) {
    say(Toast::ControllerForgot, learned_.at(i).cc);
    gone_ = learned_.at(i);
    goneAt_ = i;
    goneBack_ = false;
    if (wiresBack_) wireTurned_ = wiresBack_ = false;   // (as in wireTurns)
    learned_.forget(i);
    learnedDue_ = true;
    unkeptAt_ = undo_.undos() + 1;
}

void Ui::learnFrom(int cc, int channel, int value) {
    const KnobRef r = learnKnob_;
    learnKnob_ = KnobRef{};
    const int had = learned_.find(cc, channel);
    const bool leaves = had >= 0 && !(learned_.at(had).knob == r);
    gone_ = Learned{};   // (its controller, its knob or its room may be this one's now)
    if (!learned_.learn(cc, channel, r)) { say(Toast::ControllersFull); return; }
    learned_.at(learned_.count() - 1).last = (int8_t)value;
    learnedAt_ = clock_.nowMs();
    learnedDue_ = true;
    toasts_.pressed();
    say(leaves ? Toast::ControllerLeaves : Toast::ControllerHas, learnName_.c_str(), cc);
}

void Ui::midiControl(const midi::Control& c) {
    if (exportSess_.running() || show_.on) return;   // the whole instrument is busy (as for the keys)
    if (c.what == midi::Ctl::ChordKey) {   // (chordKeys plays it, once the chord's keys are down)
        chordKeys_.strike(c.index, clock_.nowMs());
        if (infoDown_) infoUsed_ = true;
        return;
    }
    undo_.begin(clock_.nowMs(), midiRun(c.what, c.index + c.slot * cap::kLanes));
    switch (c.what) {
        case midi::Ctl::LoadSlot:
            if (!tp_.wires.get(Wire::SongChange)) { say(Toast::SongChangeOff); return; }
            wireTouched();
            slot_ = c.index;
            songs_.load(true);   // (no question: nobody is at the panel to answer it, and UNDO goes back)
            return;
        case midi::Ctl::Ground:
            selectPattern(c.index);
            return;
        case midi::Ctl::Punch: {
            int16_t& v = pj_.fx.punch[kPunchAmount];
            Str<40> what;
            undo_.name(what.add("ALL ").add(fxLabel(pj_.fx, FX_PUNCH, kPunchAmount)).c_str());
            if (v != c.value) { v = (int16_t)c.value; wireTouched(); dirty(); }   // (no toast: a pedal sweeps, and the desk draws the knob)
            return;
        }
        case midi::Ctl::Morph: morphWant_ = (int8_t)c.value; return;
        case midi::Ctl::Throw: {
            const uint32_t bit = 1u << c.index;
            const bool was = (throws_.latch[c.slot] | throws_.held[c.slot]) & bit;
            if (c.value) throws_.latch[c.slot] |= bit;
            else { throws_.latch[c.slot] &= ~bit; throws_.held[c.slot] &= ~bit; }
            if (was == (c.value != 0)) return;   // (a controller repeats itself: say it once)
            throwSet(c.index, c.slot, c.value != 0);
            if (c.value) say(Toast::Thrown, sendName(pj_, c.slot), c.index + 1);
            else say(Toast::ThrowOff, c.index + 1);
            return;
        }
        case midi::Ctl::SlotOn:
            engine_.slotOn(c.index, c.value != 0);
            say(c.value ? Toast::SendOn : Toast::SendOff, sendName(pj_, c.index));
            return;
        case midi::Ctl::InsertOn:
            engine_.insertOn(c.index, c.value != 0);
            say(c.value ? Toast::InsertOn : Toast::InsertOff, c.index + 1);
            return;
        case midi::Ctl::ChordKey: case midi::Ctl::Knob: case midi::Ctl::None: return;
    }
}

void Ui::chordKeys(const NoteSet& down) {
    if (show_.on) return;
    const ChordKeys::Say s = chordKeys_.poll(down, clock_.nowMs(), tp_.playing != 0, tp_.gstep);
    if (s == ChordKeys::Say::None || exportSess_.running()) return;
    const FoundChord c = chordOf(chordKeys_.chord(), pj_.key, pj_.scale);
    if (!c.ok() || c.degree > lim::kChordDegree.hi) { if (s != ChordKeys::Say::Hold) say(Toast::NoChordInKey); return; }
    wireTouched();
    if (s != ChordKeys::Say::Hold) undo_.begin(clock_.nowMs());   // (a chord is a gesture; held on, it is still that one)
    playChord(c.degree, c.borrow, s == ChordKeys::Say::Hold);
}

}  // namespace app
