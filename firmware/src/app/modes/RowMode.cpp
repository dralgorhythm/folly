#include "app/modes/RowMode.h"

#include "app/FxParams.h"
#include "app/KitSwap.h"
#include "app/KnobWords.h"
#include "app/Panel.h"
#include "app/Take.h"
#include "app/RowEdit.h"
#include "app/Round.h"
#include "app/Row.h"
#include "app/Starters.h"
#include "app/Toasts.h"
#include "engines/Registry.h"
#include "worlds/Registry.h"

namespace app {

// A kit the card lacks reads as the player's own, which is what plays.
static uint8_t slotKitAt(int i) { return i > 0 ? (uint8_t)(kFactoryKits[i - 1].id + 1) : 0; }
static int slotKitIndex(const Project& pj, const KitBank* bank, uint8_t kit) {
    if (const char* name = rowKitName(pj, kit)) {
        const int at = bank ? bank->find(name) : -1;
        return at < 0 ? 0 : kFactoryKitCount + 1 + at;
    }
    for (int i = 0; i < kFactoryKitCount; ++i)
        if (slotKitAt(i + 1) == kit) return i + 1;
    return 0;
}
static int slotKitCount(const KitBank* bank) { return kFactoryKitCount + (bank ? bank->count() : 0); }

// 0 the song's tempo, 1 the Ground's own from its first step, then its own reached over 1 bar and up.
static int paceAt(const Ground& g) { return g.bpm == kFollowBpm && g.swing == kFollowSwing ? 0 : 1 + g.rampBars; }

int RowMode::cursor() const {
    const int n = p_.project().rowLen;
    return n == 0 ? 0 : cursor_ < n ? cursor_ : n - 1;
}

RowItem RowMode::picked() const {
    const Project& pj = p_.project();
    const int at = cursor(), n = changes_ && pick_ && pickSlot_ == at && pj.rowLen ? rowItems(pj, at) : 0;
    return rowItem(pj, at, (pick_ < n ? pick_ : n) - 1);
}

template <int N>
static void runName(Str<N>& out, const Project& pj, const SongKnob& k) {
    const KnobWords w = knobWords(pj, k);
    if ((k.kind == MoveKind::Fx && k.unit != core::unit::FxAmp) || k.kind == MoveKind::World) {
        if (strcmp(w.page.c_str(), w.knob.c_str())) out.add(w.page.c_str()).ch(' ');
    } else if (k.kind != MoveKind::Energy) out.add("LANE ").num(k.at + 1).ch(' ');
    out.add(w.knob.c_str());
}
template <int N>
static void itemName(Str<N>& out, const Project& pj, const RowItem& it) {
    if (it.run) runName(out, pj, knobOf(pj.moves.v[it.at]));
    else rowEventName(out, pj, pj.rowEvents[it.at]);
}
static int itemStep(const Project& pj, const RowItem& it) {
    return it.run ? pj.moves.v[it.at].step : pj.rowEvents[it.at].step;
}

void RowMode::bindings(Bind b[8]) const {
    setBind(b, 0, changes_ ? SlotMove : SlotGround);
    setBind(b, 1, SlotTimes);
    setBind(b, 2, RowLoop);
    setBind(b, 3, StarterPick);
    setBind(b, 4, SlotKit);
    setBind(b, 5, changes_ ? ChangePick : GroundBars);
    setBind(b, 6, changes_ ? ChangeWhen : GroundPace);
    setBind(b, 7, RoundPick);
}

bool RowMode::describe(const Bind& bd, int, Cell& c) const {
    const Project& pj = p_.project();
    const RowSlot& s = pj.row[cursor()];
    const bool none = !pj.rowLen;
    switch (bd.id) {
        case SlotGround:
            c.label.add("GROUND");
            if (none) {
                c.value.add("-");
                c.dis = true;
                c.why = Toast::NoSlotYet;
            } else c.value.ch('G').num(s.ground + 1);
            return true;
        case SlotMove:
            c.label.add("MOVE");
            if (none || scaleSteps(pj.scale) != lens::kDegrees) {
                c.value.add("-");
                c.dis = true;
                c.why = none ? Toast::NoSlotYet : Toast::MoveWantsSeven;
            } else if (!s.move) c.value.ch('0');
            else {
                static const char* const kOn[] = {"I", "II", "III", "IV", "V", "VI", "VII"};
                c.value.add(s.move > 0 ? "+" : "").num(s.move);
                // an octave is its own chord
                if (const int on = (s.move + lens::kDegrees) % lens::kDegrees) c.value.add(" I>").add(kOn[on]);
            }
            return true;
        case SlotTimes:
            c.label.add("TIMES");
            if (none) {
                c.value.add("-");
                c.dis = true;
                c.why = Toast::NoSlotYet;
            } else c.value.ch('x').num(s.times);
            return true;
        case SlotKit:
            c.label.add("KIT");
            if (none) {
                c.value.add("-");
                c.dis = true;
                c.why = Toast::NoSlotYet;
            } else if (const char* k = slotKitName(pj, s.kit)) {
                const bool lacks = s.kit >= kSlotKitNamed && !slotKitOnCard(pj, p_.card().kits(), s.kit);
                if (lacks) { c.value.ch('?'); }
                c.value.add(k);
            } else if (s.kit) c.value.ch('?').num(s.kit - 1);
            else c.value.add("YOURS");
            return true;
        case RowLoop:
            c.label.add("LOOP");
            c.value.add(pj.rowLoop ? "ON" : "OFF");
            return true;
        case ChangePick: {
            const int n = none ? 0 : rowItems(pj, cursor());
            const RowItem it = picked();
            c.label.add("CHANGE");
            if (!n) {
                c.value.add("NONE");
                c.dis = true;
                c.why = none ? Toast::NoSlotYet : Toast::NoChanges;
                return true;
            }
            if (it.at < 0) {
                c.value.num(n).add(" HERE");
                return true;
            }
            c.label.ch(' ').num(rowItemPlace(pj, cursor(), it) + 1).ch('/').num(n);
            itemName(c.value, pj, it);
            return true;
        }
        case ChangeWhen: {
            const RowItem it = picked();
            c.label.add("WHEN");
            if (it.at < 0) {
                c.value.add("-");
                c.dis = true;
                c.why = none ? Toast::NoSlotYet : Toast::PickAChange;
            } else rowStepName(c.value, itemStep(pj, it));
            return true;
        }
        case RoundPick:
            c.label.add("ROUND");
            c.value.num(round_);
            return true;
        case StarterPick:
            c.label.add(onPart() ? "NEXT PART" : "STARTER");
            c.value.add(onPart() ? kNextPartNames[starter_] : kStarters[starter_ - kNextParts].name);
            return true;
        case GroundBars:
            c.label.add("BARS G").num(ground() + 1);
            c.value.num(pj.grounds[ground()].bars);
            return true;
        case GroundPace: {
            const Ground& g = pj.grounds[ground()];
            c.label.add("TEMPO G").num(ground() + 1);
            const int at = paceAt(g);
            if (at > 1) c.value.add("OVER ").num(at - 1).add(at == 2 ? " BAR" : " BARS");
            else c.value.add(at ? "OWN" : "SONG");
            return true;
        }
        default: return false;
    }
}

int RowMode::ground() const {
    const Project& pj = p_.project();
    const int g = pj.rowLen ? pj.row[cursor()].ground : p_.transport().pat;
    return g < kGrounds ? g : 0;
}

const Project* RowMode::wouldBe(int* ground) const {
    if (shows_ == Shows::Nothing) return nullptr;
    if (ground)
        *ground = shows_ == Shows::Round ? -1
            : shows_ == Shows::Part      ? would_->row[wouldSlot()].ground
            : p_.project().rowLen        ? p_.project().row[cursor()].ground
                                         : p_.transport().pat;
    return would_.get();
}

const char* RowMode::wouldPart(int* from) const {
    if (shows_ != Shows::Part) return nullptr;
    *from = partOf(p_.project());
    return kNextPartNames[starter_];
}

// On a copy clean of cards and TEMP, as the deal itself is.
void RowMode::show(Shows what) {
    Project& w = *would_;
    copyClean(p_.project(), p_.transport(), p_.engine(), w);
    bool any = false;
    if (what == Shows::Round) any = app::dealRound(w, round_);
    else if (what == Shows::Starter)
        any = dealStarter(w, kStarters[starter_ - kNextParts].card,
                          w.rowLen ? w.row[cursor()].ground : p_.transport().pat, false);
    else if (const int from = partOf(w), to = emptyGround(); to >= 0 && makeNext(w, from, to) >= 0) {
        if (!w.rowLen) rowSlotInsert(w, 0, p_.transport().pat);
        any = rowSlotInsert(w, cursor() + 1, to);
    }
    asked_ = what;
    shows_ = any ? what : Shows::Nothing;
}

bool RowMode::apply(const Bind& bd, int d) {
    if (bd.id != StarterPick && bd.id != RoundPick) shows_ = asked_ = Shows::Nothing;
    Project& pj = p_.project();
    RowSlot& s = pj.row[cursor()];
    if (bd.id == StarterPick) {
        starter_ = (uint8_t)clampi(starter_ + signOf(d), 0, kNextParts + kStarterCount - 1);
        show(onPart() ? Shows::Part : Shows::Starter);
        return true;
    }
    if (bd.id == ChangePick) {
        const int at = cursor(), n = pj.rowLen ? rowItems(pj, at) : 0;
        const RowItem it = picked();
        pick_ = (uint16_t)clampi((it.at < 0 ? 0 : rowItemPlace(pj, at, it) + 1) + d, 0, n);
        pickSlot_ = (uint8_t)at;
        p_.dirty();
        return true;
    }
    if (bd.id == ChangeWhen) {
        RowItem it = picked();
        if (it.at < 0) return true;
        p_.undoing().wide();   // the song's lists are past what UNDO looks at first
        {
            const AudioHold hold(p_.engine());
            // it keeps its place in the list: a knob's moves stay together
            if (it.run) rowRunMove(pj, it.at, itemStep(pj, it) + d);
            else it.at = rowEventMove(pj, it.at, itemStep(pj, it) + d);
        }
        pick_ = (uint16_t)(rowItemPlace(pj, cursor(), it) + 1);
        p_.dirty();
        return true;
    }
    if (bd.id == GroundBars || bd.id == GroundPace) {   // one field each, read by the sequencer at its step lines
        Ground& g = pj.grounds[ground()];
        // the song being recorded is counted in its Grounds' bars
        if (bd.id == GroundBars && p_.transport().draft.on) {
            p_.say(Toast::StopToType);
            return true;
        }
        if (ground() != p_.transport().pat) p_.undoing().wide();   // UNDO looks at the Ground on show first
        if (bd.id == GroundBars) {
            const int was = g.bars, now = clampi(g.bars + d, 1, cap::kGroundBars);
            if (now != was) {
                if (pj.moves.n) p_.undoing().wide();   // the song's knob moves are numbered again
                const AudioHold hold(p_.engine());
                g.bars = (uint8_t)now;
                // the player's own, unless it is what the Ground needs
                g.fitted = groundFit(pj, g) == now ? g.bars : 0;
                if (const int lost = rowGroundBars(pj, ground(), was)) p_.say(Toast::ChangesFellOff, lost);
            }
        }
        // OWN: what is heard now, so nothing jumps
        else if (const int at = clampi(paceAt(g) + d, 0, 1 + lim::kRampBars.hi)) {
            if (g.bpm == kFollowBpm) g.bpm = pj.bpm;
            if (g.swing == kFollowSwing) {
                // a card holding the project's swing must hold the Ground's from here
                const AudioHold hold(p_.engine());
                p_.transport().cards.swingOwn(pj, ground());
            }
            g.rampBars = (uint8_t)(at - 1);
        } else {
            g.bpm = kFollowBpm;
            g.swing = kFollowSwing;
            g.rampBars = 0;
        }
        p_.dirty();
        return true;
    }
    if (bd.id == RoundPick) {
        round_ = (uint8_t)clampi(round_ + d, kRoundNumber.lo, kRoundNumber.hi);
        show(Shows::Round);
        return true;
    }
    if (!pj.rowLen && bd.id != RowLoop)
        return bd.id == SlotGround || bd.id == SlotMove || bd.id == SlotTimes || bd.id == SlotKit;
    switch (bd.id) {   // one byte each: the sequencer reads whichever value is there at the wrap
        case SlotGround: s.ground = (uint8_t)clampi(s.ground + d, 0, kGrounds - 1); break;
        case SlotMove: s.move = (int8_t)clampi(s.move + d, lim::kRowMove.lo, lim::kRowMove.hi); break;
        case SlotTimes: s.times = (uint8_t)clampi(s.times + d, lim::kRowTimes.lo, lim::kRowTimes.hi); break;
        case SlotKit: {
            const KitBank* bank = p_.card().kits();
            const int to = clampi(slotKitIndex(pj, bank, s.kit) + signOf(d), 0, slotKitCount(bank));
            if (to <= kFactoryKitCount) s.kit = slotKitAt(to);
            else if (!rowKitSet(pj, cursor(), bank->at(to - kFactoryKitCount - 1).name, p_.transport().songKit.on)) {
                p_.say(Toast::SongKitsFull, cap::kRowKits);
                return true;
            }
            rowKitsFree(pj);
            break;
        }
        case RowLoop: pj.rowLoop = d > 0 ? 1 : 0; break;
        default: return false;
    }
    p_.dirty();
    return true;
}

bool RowMode::place(const Bind& bd, int& value, int& lo, int& hi) const {
    const Project& pj = p_.project();
    const RowSlot& s = pj.row[cursor()];
    switch (bd.id) {
        case SlotGround:
            value = s.ground;
            lo = 0;
            hi = kGrounds - 1;
            return true;
        case SlotMove:
            value = s.move;
            lo = lim::kRowMove.lo;
            hi = lim::kRowMove.hi;
            return true;
        case SlotTimes:
            value = s.times;
            lo = lim::kRowTimes.lo;
            hi = lim::kRowTimes.hi;
            return true;
        case SlotKit:
            value = slotKitIndex(pj, p_.card().kits(), s.kit);
            lo = 0;
            hi = slotKitCount(p_.card().kits());
            return true;
        case RowLoop:
            value = pj.rowLoop;
            lo = 0;
            hi = 1;
            return true;
        case ChangePick: {
            const int n = pj.rowLen ? rowItems(pj, cursor()) : 0;
            const RowItem it = picked();
            if (!n) return false;
            value = it.at < 0 ? 0 : rowItemPlace(pj, cursor(), it) + 1;
            lo = 0;
            hi = n;
            return true;
        }
        case ChangeWhen: {
            const RowItem it = picked();
            if (it.at < 0) return false;
            value = itemStep(pj, it);
            lo = 0;
            hi = (int)rowSlotSteps(pj, cursor()) - 1;
            return true;
        }
        case RoundPick:
            value = round_;
            lo = kRoundNumber.lo;
            hi = kRoundNumber.hi;
            return true;
        case StarterPick:
            value = starter_;
            lo = 0;
            hi = kNextParts + kStarterCount - 1;
            return true;
        case GroundBars:
            value = pj.grounds[ground()].bars;
            lo = 1;
            hi = cap::kGroundBars;
            return true;
        case GroundPace:
            value = paceAt(pj.grounds[ground()]);
            lo = 0;
            hi = 1 + lim::kRampBars.hi;
            return true;
        default: return false;
    }
}

// Under a hold: the sequencer reads the row.
bool RowMode::insert(int at, const RowSlot& as) {
    Project& pj = p_.project();
    const AudioHold hold(p_.engine());
    if (!rowSlotInsert(pj, at, as.ground)) return false;
    if (pj.moves.n) p_.undoing().wide();
    pj.row[at] = as;
    if (pj.rowLen == 1) p_.exportSession().setSong(kRowSong);
    return true;
}

static bool roomInRow(const Project& pj) { return pj.rowLen + (pj.rowLen ? 1 : 2) <= cap::kRowSlots; }

int RowMode::emptyGround() const {
    const Transport& tp = p_.transport();
    // not the one it is about to play: the sequencer may be inside it
    return roomInRow(p_.project()) ? nextEmptyGround(p_.project(), tp.pat, true, tp.playing ? tp.nextPat : -1) : -1;
}

int RowMode::roomForPart() {
    const int g = emptyGround();
    if (g < 0) p_.say(roomInRow(p_.project()) ? Toast::NoEmptyGround : Toast::RowFull);
    return g;
}

void RowMode::putGround(int ground, const Ground& made, const char* name) {
    p_.undoing().name(name, true);
    {
        const AudioHold hold(p_.engine());
        p_.project().grounds[ground] = made;
    }
    p_.groundCame(ground);
    p_.dirty();
}

void RowMode::addPart(int ground, const Ground& made, const char* name) {
    Project& pj = p_.project();
    putGround(ground, made, name);
    if (!pj.rowLen) insert(0, RowSlot{(uint8_t)p_.transport().pat, 1, 0, 0});
    const int at = cursor() + 1;
    insert(at, RowSlot{(uint8_t)ground, 1, 0, 0});
    cursor_ = (uint8_t)at;
    typed_ = -1;
    p_.dirty();
}

void RowMode::showChanges(bool on) {
    changes_ = on;
    shows_ = asked_ = Shows::Nothing;
    pick_ = 0;
}

int RowMode::playFrom() {
    cursor_ = (uint8_t)playSlot();
    typed_ = -1;
    return cursor_;
}

int RowMode::playSlot() const { return typed_ >= 0 && typed_ < p_.project().rowLen ? typed_ : cursor(); }

int RowMode::writeGround(int ground) {
    Project& pj = p_.project();
    ground = clampi(ground, 0, kGrounds - 1);
    int at = cursor_;
    if (cursor_ >= pj.rowLen) {
        if (!insert(pj.rowLen, RowSlot{(uint8_t)ground, 1, 0, 0})) {
            p_.say(Toast::RowFull);
            return -1;
        }
        cursor_ = pj.rowLen;
        at = pj.rowLen - 1;
    } else {
        pj.row[cursor_].ground = (uint8_t)ground;
        ++cursor_;
    }
    if (typed_ < 0) typed_ = (int8_t)at;
    p_.dirty();
    return at;
}

// Not the Ground that is playing or queued: the sequencer is inside it, and building it there would gap.
void RowMode::deal() {
    if (onPart()) {
        dealPart();
        return;
    }
    Project& pj = p_.project();
    const Transport& tp = p_.transport();
    const int g = pj.rowLen ? pj.row[cursor()].ground : tp.pat;
    if (tp.playing && (g == tp.pat || g == tp.nextPat)) {
        show(Shows::Starter);
        p_.say(Toast::StopToType);
        return;
    }
    const StarterDef& s = kStarters[starter_ - kNextParts];
    Str<24> what;
    what.ch('G').num(g + 1).add(" FROM ").add(s.name);
    p_.undoing().name(what.c_str(), true);
    {
        const AudioHold hold(p_.engine());
        dealStarter(pj, s.card, g, false);
    }
    p_.groundCame(g);
    p_.dirty();
    p_.say(Toast::GroundFrom, s.name, g + 1);
}

static uint32_t groundMark(const Ground& g) {
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < sizeof g; ++i) h = (h ^ ((const uint8_t*)&g)[i]) * 16777619u;
    return h;
}

int RowMode::partOf(const Project& pj) const {
    const int g = ground();
    return g == made_ && !groundEmpty(pj, pj.grounds[from_]) && groundMark(pj.grounds[g]) == madeMark_ ? from_ : g;
}

int RowMode::makeNext(Project& pj, int from, int to) const {
    constexpr int kTries = 8;
    const bool again = from == from_ && starter_ == part_;
    for (int take = again ? take_ + 1 : 0, n = 0;; ++take, ++n) {
        if (!makePart(pj, from, to, (NextPart)starter_, (uint32_t)take)) return -1;
        if (!again || n == kTries || groundMark(pj.grounds[to]) != madeMark_) return take & 0xff;
    }
}

void RowMode::dealPart() {
    const int to = roomForPart();
    if (to < 0) {
        asked_ = Shows::Part;
        return;
    }
    Project& w = *would_;
    copyClean(p_.project(), p_.transport(), p_.engine(), w);
    const int from = partOf(w);
    const int take = makeNext(w, from, to);
    if (take < 0) {
        p_.say(Toast::NothingPlaysHere);
        return;
    }
    const char* const name = kNextPartNames[starter_];
    Str<24> what;
    what.add(name).add(" OF G").num(from + 1);
    addPart(to, w.grounds[to], what.c_str());
    made_ = (int8_t)to;
    from_ = (int8_t)from;
    part_ = starter_;
    take_ = (uint8_t)take;
    madeMark_ = groundMark(w.grounds[to]);
    p_.say(ToastMsg{Toast::PartOf, to + 1, from + 1, name});
}

int RowMode::round() const {
    const Project& pj = p_.project();
    return dealt_ && pj.rowLen && rowMark(pj) == mark_ ? dealt_ : 0;
}

// Dealt on a clean copy, so the playing song never hears the cards it tries. Sequencer::rowTurns starts it,
// Ui::songTurns undoes it.
void RowMode::dealRound() {
    Transport& tp = p_.transport();
    const bool plays = tp.playing;
    if (p_.recKeeps()) {
        show(Shows::Round);
        p_.say(Toast::StopToType);
        return;
    }
    Project& pj = p_.project();
    Project& work = p_.card().draft();
    copyClean(pj, p_.transport(), p_.engine(), work);
    if (!app::dealRound(work, round_)) {
        p_.say(Toast::NothingPlaysHere);
        return;
    }
    Str<24> what;
    what.add("ROUND ").num(round_);
    const bool song = tp.songPlaying && tp.rowNext == RowNext::None;
    if (!plays) p_.undoing().songFrom(RowNext::None, 0);
    else if (tp.rowNext != RowNext::None) p_.undoing().songFrom(tp.rowNext, tp.rowNextAt);
    else p_.undoing().songFrom(song ? RowNext::Song : RowNext::Loop, song ? tp.playRow : tp.pat);
    p_.undoing().name(what.c_str(), true);
    {
        const AudioHold hold(p_.engine());
        rowCopy(pj, work);
        if (plays && tp.playing) {
            tp.jumpTo = tp.nextPat = -1;
            tp.rowNextAt = 0;
            tp.rowNext = RowNext::Song;
        }
    }
    dealt_ = round_;
    mark_ = rowMark(pj);
    cursor_ = 0;
    typed_ = -1;
    p_.dirty();
    if (plays) p_.queued();
    else p_.say(Toast::RoundDealt, round_);
}

// What was heard, with luck, Worlds and fills. A muted lane and a sampler's loop keep their own steps.
void RowMode::keepThat() {
    const Transport& tp = p_.transport();
    const Project& pj = p_.project();
    const HitRing* const ring = p_.status().hitRing();
    const int from = tp.pat < kGrounds ? tp.pat : 0, steps = pj.grounds[from].bars * cap::kStepsPerBar;
    int32_t end = -1, heard = 0;
    if (ring) {
        const AudioHold hold(p_.engine());   // the ring is the audio interrupt's
        end = ring->lastStep() - 1;   // a World's and a late hit of the step just read are still to come
        heard = ring->heard(from) - 1;
    }
    if (heard < steps) {
        p_.say(Toast::PrintWantsAPass, from + 1);
        return;
    }
    const int to = nextEmptyGround(pj, tp.pat, true, tp.playing ? tp.nextPat : -1);
    if (to < 0) {
        p_.say(Toast::NoEmptyGround);
        return;
    }
    shows_ = asked_ = Shows::Nothing;
    const Ground& was = pj.grounds[from];
    Ground& made = would_->grounds[to];
    made = was;
    keepBegins(made);
    int hits = 0, cut = 0, merged = 0, locks = 0;
    for (int l = 0; l < kLanes; ++l) {
        {
            // a lane at a time: a few hits read, and none is written over before `end` is far behind
            const AudioHold hold(p_.engine());
            planPrint(*ring, from, l, steps, was.lanes[l].gate, plan_, end);
        }
        if (!plan_.hits && (laneMuted(pj, tp, l) || loopRuns(pj, was.lanes[l], l))) {
            for (int i = 0; i < was.nLocks; ++i)
                if (was.locks[i].pos / cap::kMaxSteps == l &&
                    !setLock(made, was.locks[i].pos, was.locks[i].key, was.locks[i].value))
                    ++locks;
            continue;
        }
        locks += keepLane(pj, was, made, l, plan_);
        hits += plan_.hits;
        cut += plan_.cut;
        merged += plan_.merged;
    }
    if (!hits) {
        p_.say(Toast::NothingPlaysHere);
        return;
    }
    made.fitted = 0;
    Str<cap::kUndoName> what;
    what.add("KEEP GROUND ").num(to + 1);
    putGround(to, made, what.c_str());
    p_.goToMade(to);
    if (cut) p_.say(Toast::KeptHitsCut, cut);
    else if (locks) p_.say(Toast::KeptLocksLeft, locks);
    else if (merged) p_.say(Toast::KeptMerged, merged);
    else p_.say(Toast::GroundKept, to + 1);
}

bool RowMode::key(Key k) {
    const Shows asked = asked_;
    shows_ = asked_ = Shows::Nothing;
    Project& pj = p_.project();
    const int n = pj.rowLen, at = cursor();
    if (k == Key::Left || k == Key::Right || k == Key::Ok || k == Key::Clear) typed_ = -1;
    switch (k) {
        case Key::Left:
        case Key::Right: {
            if (!n) {
                p_.say(Toast::SongEmpty);
                return true;
            }
            const int to = at + (k == Key::Right ? 1 : -1);
            if (to < 0 || to >= n) p_.say(to < 0 ? Toast::LineStart : Toast::LineEnd);
            else cursor_ = (uint8_t)to;
            p_.dirty();
            return true;
        }
        case Key::Ok:
            if (asked != Shows::Nothing) {
                if (asked == Shows::Round) dealRound();
                else deal();
                return true;
            }
            if (!insert(n ? at + 1 : 0, n ? RowSlot(pj.row[at]) : RowSlot{(uint8_t)p_.transport().pat, 1, 0, 0})) {
                p_.say(Toast::RowFull);
                return true;
            }
            cursor_ = (uint8_t)(n ? at + 1 : 0);
            p_.say(Toast::SlotAdded, cursor_ + 1);
            return true;
        case Key::Copy:
            if (changes_) return false;
            if (!n) {
                p_.say(Toast::SongEmpty);
                return true;
            }
            heldSlot_ = pj.row[at];
            held_ = true;
            p_.say(Toast::SlotCopied, at + 1);
            return true;
        case Key::Paste:
            if (changes_) return false;
            if (!held_) {
                p_.say(Toast::NoSlotCopied);
                return true;
            }
            p_.undoing().name("PASTE SLOT", true);
            if (!insert(n ? at + 1 : 0, heldSlot_)) {
                p_.say(Toast::RowFull);
                return true;
            }
            cursor_ = (uint8_t)(n ? at + 1 : 0);
            p_.say(Toast::SlotAdded, cursor_ + 1);
            return true;
        case Key::Clear:
            if (!n) {
                p_.say(Toast::SongEmpty);
                return true;
            }
            if (const RowItem it = picked(); it.at >= 0) {
                Str<cap::kUndoName> what, of;
                itemName(of, pj, it);
                what.add(of.c_str()).add(" REMOVED");
                p_.undoing().name(what.c_str(), true);
                {
                    const AudioHold hold(p_.engine());
                    if (it.run) movesCut(pj.moves, it.at, rowRunEnd(pj.moves, it.at));
                    else rowEventTakeOut(pj, it.at);
                }
                p_.say(Toast::NameRemoved, of.c_str());
                p_.dirty();
                return true;
            }
            // CLEAR never takes the slot from here
            if (changes_) {
                p_.say(rowItems(pj, at) ? Toast::PickAChange : Toast::NoChanges);
                return true;
            }
            {
                Str<24> what;
                what.add("SLOT ").num(at + 1).add(" REMOVED");
                p_.undoing().name(what.c_str(), true);
                const AudioHold hold(p_.engine());
                rowSlotRemove(pj, at);
            }
            cursor_ = (uint8_t)(at < pj.rowLen ? at : pj.rowLen ? pj.rowLen - 1 : 0);
            p_.say(Toast::SlotRemoved, at + 1);
            return true;
        default: return false;
    }
}

}   // namespace app
