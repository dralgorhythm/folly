#ifndef __APP_RECORDSESSION_H
#define __APP_RECORDSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/SampleLib.h"
#include "app/Toast.h"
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

    // The frames the take BARS asks for would last now, 0: it is not in bars (FREE, or no song plays). One that waits begins its wait again when BARS
    // is turned. One under way ends when the tempo moves (`give`: by more than this share of it): it is in no bars. Returns what to say.
    Toast pace(uint32_t need, float give);

    // ---- the input
    void refresh() { recorder_.recStatus(rec_); }                 // look at the take now
    void listen(bool on) { recorder_.recListen(set_, on); }       // the meter and the line input on (with these settings) or off
    void open() { listen(true); refresh(); }               // the REC screen has come up

    // REC on the screen: start, arm, stop, give up, or (on a finished take) ask first and then start over. Returns what to say (None: nothing).
    Toast key(int sampleCount);

    // OK (or walking off): false when there is no finished take. Otherwise the take becomes a sample, `sample` its number, or -1 if it
    // could not be kept; the caller names it, places it, and adds saveNote().
    bool keep(int& sample) {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        sample = recorder_.recKeep();
        refresh();   // (nobody polls off the screen, and the song is not kept while a take is open: Ui::keepWork)
        return true;
    }
    // Why a kept take is not on the card (None: it was saved).
    ToastMsg saveNote();

    // CLEAR: drops a finished take (true), or does nothing.
    bool discard() {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        recorder_.recDiscard();
        refresh();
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
    bool poll(uint32_t now, Toast& msg);

private:
    Recorder& recorder_;
    CardStore& card_;   // (only its cardProblem: why a kept take is not on the card)
    RecSettings set_;
    RecStatus rec_;
    float level_ = 0.0f;
    uint8_t seen_ = REC_IDLE, waits_ = 0;   // waits_: BARS as REC was pressed
    bool dropAsked_ = false;    // REC on a finished take has said it would drop it
    uint32_t last_ = 0;
};


}  // namespace app

#endif
