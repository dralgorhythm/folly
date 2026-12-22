#ifndef __APP_RECORDSESSION_H
#define __APP_RECORDSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/SampleLib.h"
#include "app/Toasts.h"
#include "app/roles/CardStore.h"
#include "app/roles/Recorder.h"

// The REC screen's recording session, split out of Ui (docs/RECORDING.md): the knobs' settings, the take's status as last looked at, the
// meter, and the arm / take / keep / discard steps that drive the Recorder role (recListen, recStart, recStop, recStatus,
// recKeep, recDiscard). It decides what each step does and what is to be said; the toast itself, where a kept take goes (the selected
// lane, or FILE), the sample list and which mode is showing stay with Ui, which is handed each message and says it. Main loop only.
// Header only.
namespace app {


class RecordSession {
public:
    static constexpr uint32_t kPollMs = 40;   // how often the meter and the take's state are looked at

    RecordSession(Recorder& recorder, CardStore& card) : recorder_(recorder), card_(card) {}

    // ---- what the screen shows and the knobs edit
    RecSettings& settings() { return set_; }
    const RecSettings& settings() const { return set_; }
    const RecStatus& status() const { return rec_; }
    float level() const { return level_; }   // the meter, 0..1

    // ---- the input
    void refresh() { recorder_.recStatus(rec_); }                 // look at the take now
    void listen(bool on) { recorder_.recListen(set_, on); }       // the meter and the line input on (with these settings) or off
    void open() { listen(true); refresh(); }               // the REC screen has come up

    // REC on the screen: start, arm, stop, give up, or (on a finished take) ask first and then start over. Returns what to say (None: nothing).
    Toast key(int sampleCount) {
        recorder_.recStatus(rec_);
        if (rec_.state == REC_ARMED) { recorder_.recStop(); return Toast::RecDisarmed; }
        if (rec_.state == REC_TAKING) { recorder_.recStop(); return Toast::None; }
        if (rec_.state == REC_DONE) {   // AUTO STOP may have ended it unnoticed: the press that was meant to stop it must not lose it
            if (!dropAsked_) { dropAsked_ = true; return Toast::RecAgainDrops; }
            recorder_.recDiscard();
        }
        dropAsked_ = false;
        if (sampleCount >= kMaxSamples) return Toast::SampleListFull;   // at REC, not at OK: a take that cannot be kept is not recorded at all
        if (!recorder_.recStart(set_)) return recorder_.recNoRoom();
        seen_ = set_.autoCapture ? REC_ARMED : REC_TAKING;
        return set_.autoCapture ? Toast::WaitingForSound : Toast::Recording;
    }

    // OK (or walking off): false when there is no finished take. Otherwise the take becomes a sample, `sample` its number, or -1 if it
    // could not be kept; the caller names it, places it, and adds saveNote().
    bool keep(int& sample) {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        sample = recorder_.recKeep();
        return true;
    }
    // Why a kept take is not on the card (None: it was saved).
    ToastMsg saveNote() {
        const int err = recorder_.recSaveError();
        if (err == 0) return ToastMsg{};
        const Toast why = card_.cardProblem();
        if (err > 0 && why == Toast::None) return ToastMsg{Toast::CardErrorNum, err};
        return ToastMsg{why != Toast::None ? why : Toast::NoCard};
    }

    // CLEAR: drops a finished take (true), or does nothing.
    bool discard() {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        recorder_.recDiscard();
        return true;
    }

    // Off the REC screen, first half: a take in progress ends, a wait is given up. True: a finished take is waiting, and is never lost by
    // walking off, so the caller keeps it (keep) before it calls listen(false).
    bool leaving() {
        recorder_.recStatus(rec_);
        if (rec_.state == REC_TAKING || rec_.state == REC_ARMED) { recorder_.recStop(); recorder_.recStatus(rec_); }
        return rec_.state == REC_DONE;
    }

    // From the main loop while the REC screen shows: every kPollMs, the take's state and the meter. False: not yet. True: the screen is
    // to be redrawn, and `msg` is what to say about a change of state (None: nothing).
    bool poll(uint32_t now, Toast& msg) {
        msg = Toast::None;
        if (now - last_ < kPollMs) return false;
        last_ = now;
        recorder_.recStatus(rec_);
        level_ = rec_.peak > level_ ? rec_.peak : level_ * 0.8f;
        if (rec_.state != seen_) {
            if (rec_.state == REC_TAKING && seen_ == REC_ARMED) msg = Toast::Recording;
            if (rec_.state == REC_DONE) msg = rec_.clipped ? Toast::TakeClipped : Toast::TakeDone;

            seen_ = rec_.state;
        }
        return true;
    }

private:
    Recorder& recorder_;
    CardStore& card_;   // (only its cardProblem: why a kept take is not on the card)
    RecSettings set_;
    RecStatus rec_;
    float level_ = 0.0f;
    uint8_t seen_ = REC_IDLE;
    bool dropAsked_ = false;    // REC on a finished take has said it would drop it
    uint32_t last_ = 0;
};


}  // namespace app

#endif
