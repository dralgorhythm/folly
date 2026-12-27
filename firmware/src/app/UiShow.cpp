#include "app/Performers.h"
#include "app/Toasts.h"
#include "app/Ui.h"

// The show: the demo set plays its own song round and round with nobody at the keys (CABLES, three bars twice; on the board also a file on the card).
// Nothing of the player's is played over: their song is copied aside, byte for byte, with the cards on their table, their page and what is thrown,
// and UNDO looks at nothing meanwhile, so all of it is there again at the first touch. Nothing is kept on the card while it runs: the song kept
// there is the player's.
namespace app {

void Ui::playShow() { if (confirmed(Ask::Show, 0, Toast::ShowAgain)) startShow(); }
bool Ui::startShow() {
    if (show_.on) return true;
    if (tp_.playing || exportSess_.running() || recSess_.status().state != REC_IDLE) { say(Toast::StopToType); return false; }
    if (temp_.held() || undo_.away()) { say(Toast::LetGoOfTemp); return false; }
    // (a key held now would be let go inside the show, a change still on its way would land in it: both are over in a moment)
    const bool held = ps.shift || holds_.knobDown || recHeld_ || handDown_ || muteDown_ || fxDown_ || deckDown_ || infoDown_ || groundsHeld() || ps.held.on;
    if (held || kitPending(tp_.kit) || tp_.songKit.on || take_.count() || tp_.draft.n || fillHold_ != FH_NONE) { say(Toast::StopToType); return false; }

    const uint32_t now = clock_.nowMs();
    keepAt_ = now - kKeepMs;   // what the player has goes to the card first, if it is not there yet
    keepWork(now);
    undo_.finish();
    engine_.quiet();
    show_ = Show{};
    show_.rec = recLatched_;
    show_.pat = tp_.pat;
    show_.landed = tp_.landed;
    show_.round = tp_.songRound;
    show_.ps = ps;
    show_.throws = throws_;
    show_.cards = tp_.cards;
    card_.draft() = pj_;
    songs_.aside(true);
    throwsOver();
    recLatched_ = false;
    ps.held.off();
    ps.closeLock();
    makeDemo(pj_);
    makeDemoSong(pj_);
    {
        const AudioHold hold(engine_);
        tp_.cards = CardTable{};
        tp_.pat = 0;
        tp_.nextPat = -1;
        tp_.pstep = 0;
        tp_.gstep = -1;
        tp_.shownStep = -1;
        tp_.startRow = 0;
    }
    show_.on = true;
    show_.waits = true;
    show_.since = now;
    card_.songWaits(&pj_);
    engine_.wavesChanged();
    showTick();
    return true;
}

void Ui::showPlays() {
    show_.waits = false;
    card_.songWaits(nullptr);
    const AudioHold hold(engine_);
    tp_.songPlaying = 1;
    tp_.playGen = tp_.playGen + 1;
    tp_.playing = 1;   // last: the sequencer starts on this
}

// Every pass: the page to look at, and the times round. HOME and the worlds that play, in turn.
void Ui::showTick() {
    if (show_.waits) {   // its drums may be on the card (DemoSet.cpp): bar 1 has them, or has waited long enough for a card that does not answer
        constexpr uint32_t kWaitMs = 4000;
        if (!card_.songReady() && clock_.nowMs() - show_.since < kWaitMs) return;
        showPlays();
    }
    if (tp_.songRound != show_.round) { show_.round = tp_.songRound; ++show_.starts; show_.page = -1; }   // (PLAY counts one)
    constexpr int kPageBars = 8, kPages = 4;
    const int step = tp_.gstep < 0 ? 0 : tp_.gstep, page = step / (kPageBars * cap::kStepsPerBar) % kPages;
    if (page == show_.page) return;
    if (show_.page < 0) say(Toast::ShowOn);
    show_.page = page;
    int lane = -1;
    for (int l = 0; page % 2 && l < kLanes; ++l)   // count-ok: every other page is a world's
        if (heardFrom(pattern().lanes[l]) == SRC_WORLD && pattern().lanes[l].world == page / 2) { lane = l; break; }   // count-ok: the two slots in turn
    ps.sel = lane < 0 ? 0 : lane;
    setMode(lane < 0 ? Mode::Play : Mode::World);
}

void Ui::endShow() {
    stop();
    performersHome(pj_, tp_, engine_);
    engine_.quiet();
    show_.on = false;
    if (show_.waits) card_.songWaits(nullptr);
    pj_ = card_.draft();
    {
        const AudioHold hold(engine_);
        tp_.cards = show_.cards;
        tp_.landed = show_.landed;
        tp_.pat = show_.pat;
    }
    ps = show_.ps;
    recLatched_ = show_.rec;
    throws_ = show_.throws;
    for (int s = 0; s < cap::kSendSlots; ++s)
        for (uint32_t b = throws_.held[s] | throws_.latch[s]; b; b &= b - 1) engine_.throwSend(__builtin_ctz(b), s, true);
    seenPatChanges_ = tp_.patChanges;
    seenSongEnds_ = tp_.songEnds;
    seenCardRefusals_ = tp_.cardRefusals;
    songKitSeen_ = tp_.songKit.moved;
    voided_ = tp_.temp.voided;
    songs_.aside(false);
    engine_.wavesChanged();
    say(Toast::ShowOver, pj_.name);
    dirty();
}

// True: `input` is the show's, and the panel does nothing with it.
bool Ui::showTook(int input, bool down) {
    constexpr uint32_t kTurnRestMs = 300;   // a knob still turning is the turn that ended it
    const uint32_t now = clock_.nowMs();
    if (show_.on) {
        if (!down) return true;
        endShow();
        show_.endedBy = (int16_t)input;
        show_.endedAt = now;
        return true;
    }
    if (input != show_.endedBy) return false;
    if (input >= kShowKnobs && now - show_.endedAt < kTurnRestMs) { show_.endedAt = now; return true; }
    show_.endedBy = kNoInput;
    return !down;
}

}  // namespace app
