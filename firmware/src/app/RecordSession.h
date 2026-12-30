#ifndef __APP_RECORDSESSION_H
#define __APP_RECORDSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/SampleLib.h"
#include "app/Toast.h"
#include "app/roles/CardStore.h"
#include "app/roles/Recorder.h"

// The REC screen's recording session (docs/RECORDING.md). Ui must say each message and place a kept take. Main loop
// only.
namespace app {

class RecordSession {
   public:
    static constexpr uint32_t kPollMs = 40;

    // `hears`: the song's (app/Hears.h)
    RecordSession(Recorder& recorder, CardStore& card, const uint8_t& hears)
        : recorder_(recorder), card_(card), hears_(hears) {}

    RecSettings& settings() { return set_; }
    const RecSettings& settings() const { return set_; }
    const RecStatus& status() const { return rec_; }
    float level() const { return level_; }   // the meter, 0..1
    bool open() const { return rec_.state == REC_ARMED || rec_.state == REC_TAKING; }
    // What a take is of. One that is open stays what it began as, whatever song lands
    RecFrom from() const;

    // `need`: frames the take BARS asks for would last now, 0: not in bars. A waiting take starts again when BARS is
    // turned; one under way ends when the tempo moves by more than the share `give`.
    Toast pace(uint32_t need, float give);

    // ---- the input
    void refresh() { recorder_.recStatus(rec_); }
    void listen(bool on);
    void listenAnew() {   // the song's HEARS is another
        if (told_ != from()) listen(true);
    }
    void enter() {
        listen(true);
        refresh();
    }

    // What would lose a take asks first (Toast's own ...AgainDrops). Only the same key again, with nothing pressed or
    // turned between, is a yes: forget() at any other, as the message goes then.
    void forget() { asked_ = kNoToast; }

    Toast key(int sampleCount);
    // A take of what was played last. It asks first over any other
    Toast last(int sampleCount);
    // Which of its bars count: BARS says how many, the last ones first, and this moves them. False: no such take
    bool move(int bars);
    bool ofLast() const { return rec_.state == REC_DONE && ofLast_; }

    // `song`: the name the take is called after. False: no finished take. `sample`: -1 if it could not be kept; the
    // caller must name it, place it, and add saveNote().
    bool keep(int& sample, const char* song) {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        forget();
        sample = recorder_.recKeep(song);
        refresh();   // the song is not kept while a take is open (Ui::keepWork)
        return true;
    }
    SpreadRoom* spreadRoom() { return recorder_.recSpread(); }
    // None: it was saved.
    ToastMsg saveNote();

    // CLEAR: None and no take left, or the question
    Toast drop(bool& dropped);
    bool discard() {
        recorder_.recStatus(rec_);
        if (rec_.state != REC_DONE) return false;
        forget();
        recorder_.recDiscard();
        refresh();
        return true;
    }

    // True: a finished take waits, and the caller must keep() it before listen(false).
    bool leaving() {
        recorder_.recStatus(rec_);
        if (open()) {
            recorder_.recStop();
            recorder_.recStatus(rec_);
        }
        return rec_.state == REC_DONE;
    }

    // True: redraw, and say `msg`.
    bool poll(uint32_t now, Toast& msg);

   private:
    Recorder& recorder_;
    CardStore& card_;
    const uint8_t& hears_;
    RecFrom told_ = REC_LINE;   // the recorder, last
    RecSettings set_;
    RecStatus rec_;
    float level_ = 0.0f;
    uint8_t seen_ = REC_IDLE, waits_ = 0;   // waits_: BARS as REC was pressed
    void fit();
    bool sure(Toast question);
    Toast asked_ = kNoToast;
    bool ofLast_ = false;
    uint32_t last_ = 0;
};

}   // namespace app

#endif
