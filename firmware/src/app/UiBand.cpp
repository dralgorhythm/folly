#include "app/Take.h"
#include "app/Toasts.h"
#include "app/Ui.h"
#include "app/modes/Views.h"

// Nine dots held means every lane: the next key does its usual job for all ten, or its own if it has none for all
// (dotsKey). What each does is a row of app/KeyMap.h.
namespace app {

bool Ui::dotsKey(Key k) const {
    if (viewBehind(k)) return true;
    const bool form = ps.mode == Mode::Save || ps.mode == Mode::Record;
    switch (k) {
        case Key::Copy:
        case Key::Paste:
        case Key::Clear:
        case Key::Mute:
        case Key::Ok:
        case Key::Rec: return !form;
        case Key::Add: return !form && !temp_.byHand();   // while TEMP is held, the dot keeps its turns
        case Key::Play:
        case Key::Fill:
        case Key::SongK:
        case Key::Shift:
        case Key::Osc1:
        case Key::Osc2:
        case Key::Sub:
        case Key::Info: return true;
        default: return viewOfKey(k) && wholeFacesOf(viewOfKey(k)->place);
    }
}

// False: the key's own code checks for nine dots (the mix's half of a page, REDO, DRAIN)
bool Ui::bandKeyDown(Key k) {
    if (const ViewRow* const v = viewBehind(k)) {
        openPlace(*v);
        return true;
    }
    switch (k) {
        case Key::Osc1: turnKeys(KeysAre::Doors); return true;
        case Key::Osc2: turnKeys(KeysAre::Notes); return true;
        case Key::Sub: turnKeys(KeysAre::Steps); return true;
        case Key::Info: turnKeys(KeysAre::Chords); return true;
        case Key::Rec:
            recLatched_ = false;
            openRecorder();
            return true;
        case Key::Play: playAll(); return true;
        case Key::Ok: saveAll(); return true;
        case Key::Mute: breakKey(); return true;
        case Key::Copy:
        case Key::Paste:
        case Key::Clear:
        case Key::Add: break;
        default: return false;
    }
    // lane keys pressed under this hold must not be copied or emptied too
    holds_.rests = k;
    if (k == Key::Copy) {
        clip_.putPattern(clean(), tp_.pat);
        say(Toast::PatternCopied, tp_.pat + 1);
    } else if (k == Key::Clear) emptyGroundKey();
    else if (!holds_.madeAt || clock_.nowMs() - holds_.madeAt >= feel::kSlipMs) {
        holds_.madeAt = clock_.nowMs();
        if (k == Key::Paste) pasteGroundOn();
        else rowMode_.keepThat();
    }
    return true;
}

// Goes to a Ground just made; while playing, it comes when this one ends. While the song plays: nothing.
void Ui::goToMade(int ground) {
    if (songOn() || ground == tp_.pat) return;
    undo_.madeGround(ground, tp_.pat);
    selectPattern(ground);
}

// UNDO of a Ground just made, while it is the current one: goes back to the one before, then removes it. While playing,
// on the bar line.
bool Ui::leavesMade(const Undo::Tag& t) {
    if (t.made < 0 || tp_.pat != t.made || songOn()) return false;
    if (!tp_.playing) {
        selectPattern(t.madeFrom);
        return false;
    }
    if (oldAsks(t)) return true;
    {
        const AudioHold hold(engine_);
        tp_.nextPat = -1;
        tp_.rowNextAt = (uint8_t)t.madeFrom;
        tp_.rowNext = RowNext::Loop;
    }
    madeLeaves_ = t.opened;
    say(Toast::BackToGround, t.madeFrom + 1);
    dirty();
    return true;
}
void Ui::madeGoes() {
    if (!madeLeaves_) return;
    const Undo::Tag* const top = undo_.top();
    const bool still = top && top->opened == madeLeaves_;
    if (still && tp_.playing && tp_.pat == top->made && tp_.rowNext == RowNext::Loop) return;
    madeLeaves_ = 0;
    if (!still) return;
    if (!tp_.playing) {
        tp_.rowNext = RowNext::None;
        tp_.pat = (uint8_t)top->madeFrom;
    }
    if (tp_.pat != top->made) undoDue_ = DueUndo;
}

// Into the first empty Ground from this one on (or from the queued one)
void Ui::pasteGroundOn() {
    if (!clip_.hasPattern()) {
        say(Toast::NoPatternCopied);
        return;
    }
    const int from = tp_.playing && tp_.nextPat >= 0 ? tp_.nextPat : tp_.pat;
    // not one the song plays as a rest
    const int to = groundEmpty(pj_, pj_.grounds[from]) ? from : nextEmptyGround(pj_, from, true);
    if (to < 0) {
        say(Toast::NoEmptyGround);
        return;
    }
    Str<40> lab;
    lab.add("PASTE ON GROUND ").num(to + 1);
    undo_.name(lab.c_str(), true);   // the song's phrases, and sounds for lanes that had none
    Pasted got;
    uint16_t under[kTableSlots * cap::kCardMoves];
    {
        // the sequencer reads the steps and their locks: it sees all of the Ground, or none
        const AudioHold hold(engine_);
        tp_.cards.unbase(pj_);
        got = pasteGround(pj_, to, clip_.pattern(), under,
                          tp_.cards.phrasesUnder(under, (int)(sizeof(under) / sizeof(under[0]))));
        for (int l = 0; l < kLanes; ++l)
            if (got.took >> l & 1) laneSoundGoes(tp_, l);
        tp_.cards.rebase(pj_);
    }
    groundCame(to);
    if (to != from) goToMade(to);
    if (!got.phrases) say(Toast::PhraseTableFull);
    else if (!got.effects) say(Toast::PastedEffectsFull);
    else if (got.other) say(Toast::PastedSoundsDiffer);
    else say(Toast::PastedToPattern, to + 1);
}

// The whole song, from its first slot. While a Ground plays it starts on the bar line, and a second press before that
// cancels it.
void Ui::playAll() {
    if (tp_.songPlaying) {
        stop();
        return;
    }
    if (!pj_.rowLen) {
        say(Toast::SongEmpty);
        return;
    }
    if (!tp_.playing) {
        start(true);
        return;
    }
    if (recKeeps()) {
        say(Toast::StopToType);
        return;
    }
    const bool waits = tp_.rowNext == RowNext::Song;
    breakOver();
    songKits();
    {
        const AudioHold hold(engine_);
        tp_.jumpTo = tp_.nextPat = -1;
        tp_.rowNextAt = 0;
        tp_.rowNext = waits ? RowNext::None : RowNext::Song;
    }
    if (waits) say(Toast::StayingOn, tp_.pat + 1);
    else queued();
    dirty();
}

// Saves the song: on PROJECTS to the row picked, elsewhere to its own slot or the first empty one.
void Ui::saveAll() {
    if (ps.mode != Mode::ProjectM || projectMode_.sub() != 0)
        slot_ = undo_.beside.slot >= 0 ? undo_.beside.slot : kNewRow;
    saveSlot();
}

// ---- the break: every lane out from the bar line on, and back on another. It lies over mutes, cards, FILL and Worlds.
// The main loop sets who should be out (breakWant); the sequencer applies it at each bar line (breakOut).
void Ui::breakOver() {
    if (!breaking()) return;
    tp_.breakWant = 0;
    dirty();
}
void Ui::breakKey() {
    if (!tp_.playing) {
        say(Toast::BreakWantsPlay);
        return;
    }
    const bool on = !tp_.breakWant;
    tp_.breakWant = on ? (1u << kLanes) - 1u : 0;
    dirty();
    if (on) say(taking() ? Toast::BreakNotRecorded : Toast::EverybodyOut);
    else if (tp_.breakOut) say(Toast::EverybodyBack);
    else say(Toast::BreakOff);
}
void Ui::breakLane(int i) {
    tp_.breakWant = (uint16_t)(tp_.breakWant ^ 1u << i);
    if (tp_.breakWant >> i & 1) say(Toast::LaneOutAtBar, i + 1);
    else say(laneMuted(pj_, tp_, i) ? Toast::LaneInMuted : Toast::LaneInAtBar, i + 1);
    dirty();
}

// The filled dot held and three bars: keeps a sound on the player's shelf, or a lane's steps as a phrase.
void Ui::keepMarked() {
    // two fingers that came down as one: neither job
    if (clock_.nowMs() - holds_.verbAt < feel::kGroundsMs) {
        say(Toast::HoldDotFirst);
        return;
    }
    const bool sound = !stepMode_.house() && verbMarks();
    holds_.marked = true;
    if (stepMode_.house()) stepMode_.keepSteps();
    else if (ps.mode == Mode::Browse && browseMode_.toKeep()) return;
    else if (sound) openSaveMode();
    else say(Toast::NothingToKeep);
}

}   // namespace app
