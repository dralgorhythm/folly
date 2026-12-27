#ifndef __APP_RECORDSESSION_H
#define __APP_RECORDSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/SampleLib.h"
#include "app/Toast.h"
#include "app/roles/CardStore.h"
#include "app/roles/Recorder.h"

// The REC screen's recording session (docs/RECORDING.md). It decides what each step does and what to say; Ui must say
// each message and place a kept take. Main loop only.
namespace app {

class RecordSession {
   public:
    static constexpr uint32_t kPollMs = 40;   // ms between looks at the meter and the take

    RecordSession(Recorder& recorder, CardStore& card) : recorder_(recorder), card_(card) {}

    RecSettings& settings() { return set_; }
    const RecSettings& settings() const { return set_; }
    const RecStatus& status() const { return rec_; }
    float level() const { return level_; }   // the meter, 0..1

    // `need`: frames the take BARS asks for would last now, 0: not in bars. A waiting take starts its wait again when
    // BARS is turned; one under way ends when the tempo moves by more than the share `give`.
    Toast pace(uint32_t need, float give);

    // ---- the input
    void refresh() { recorder_.recStatus(rec_); }
    void listen(bool on) { recorder_.recListen(set_, on); }   // the meter and the line input, with these settings
    void open() {
        listen(true);
        refresh();
    }

    // REC on the screen: start, arm, stop, give up, or, on a finished take, ask first.
    Toast key(int sampleCount);

    // OK, or walking off. False: no finished take. `sample`: -1 if it could not be kept; the caller must name it, place
    // it, and add saveNote().
    bool keep(int& sample) {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        sample = recorder_.recKeep();
        refresh();   // the song is not kept while a take is open (Ui::keepWork)
        return true;
    }
    // None: it was saved.
    ToastMsg saveNote();

    // False: no finished take.
    bool discard() {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        dropAsked_ = false;
        recorder_.recDiscard();
        refresh();
        return true;
    }

    // Ends a take in progress, gives up a wait. True: a finished take waits, and the caller must keep() it before
    // listen(false).
    bool leaving() {
        recorder_.recStatus(rec_);
        if (rec_.state == REC_TAKING || rec_.state == REC_ARMED) {
            recorder_.recStop();
            recorder_.recStatus(rec_);
        }
        return rec_.state == REC_DONE;
    }

    // Main loop, while the REC screen shows. True: redraw, and say `msg`.
    bool poll(uint32_t now, Toast& msg);

   private:
    Recorder& recorder_;
    CardStore& card_;   // only for cardProblem
    RecSettings set_;
    RecStatus rec_;
    float level_ = 0.0f;
    uint8_t seen_ = REC_IDLE, waits_ = 0;   // waits_: BARS as REC was pressed
    bool dropAsked_ = false;   // REC on a finished take has asked
    uint32_t last_ = 0;
};

}   // namespace app

#endif
