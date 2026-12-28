// What a cable run counts (docs/board_checks/cables.md): what came in against what went out. Main loop.
#pragma once
#include <stdint.h>
#include <stdio.h>

#include "app/Model.h"
#include "app/Transport.h"

namespace board {

class CableCount {
   public:
    struct Bytes {
        uint32_t in, out, errors;
    };   // since power-on

    void begin(const app::Transport& tp, const Bytes& b) {
        from_ = b;
        steps_ = pulses_ = written_ = back_ = found_ = 0;
        step_ = tp.gstep;
        pulse_ = tp.pulsesIn;
        heard_ = tp.notesHeard;
    }
    // Call every pass: the transport's counts are a byte each and wrap.
    void look(const app::Project& pj, const app::Transport& tp) {
        pulses_ += (uint8_t)(tp.pulsesIn - pulse_);
        back_ += (uint8_t)(tp.notesHeard - heard_);
        found_ += tp.midiLoops && !loops_;
        pulse_ = tp.pulsesIn;
        heard_ = tp.notesHeard;
        loops_ = tp.midiLoops != 0;
        const int32_t now = tp.gstep;
        const app::Ground& g = pj.grounds[tp.pat];
        for (; step_ < now; ++steps_) {
            ++step_;
            for (int l = 0; l < cap::kLanes; ++l) written_ += app::stepOn(app::stepAt(g, l, step_ % g.lanes[l].len));
        }
    }
    // notes_back: a few until the loop is detected (midi/Echo.h kSure), then none. NONE: nothing came in, so no cable.
    int line(char* t, size_t cap, const app::Transport& tp, const Bytes& b) const {
        // a byte on the wire and one behind it; the notes allowed before the loop is detected
        constexpr uint32_t kUnderway = 2, kUnsure = 16;
        const uint32_t in = b.in - from_.in, out = b.out - from_.out, errors = b.errors - from_.errors;
        const uint32_t rate = (uint32_t)tp.wires.rateOut(), due = steps_ * rate / cap::kStepsPerBeat,
                       slack = rate / cap::kStepsPerBeat + 2;
        const bool midi =
            loops_ && !errors && found_ <= 1 && back_ <= kUnsure && in + kUnderway >= out && in <= out + kUnderway;
        const bool sync = pulses_ + slack >= due && pulses_ <= due + slack;
        return snprintf(
            t, cap,
            "cables midi=%s sync=%s steps=%lu rate=%lu pulses_due=%lu pulses_in=%lu midi_out=%lu midi_in=%lu midi_errors=%lu loop_found=%lu notes_written=%lu notes_back=%lu\r\n",
            in ? midi ? "PASS" : "FAIL" : "NONE", pulses_ ? sync ? "PASS" : "FAIL" : "NONE", (unsigned long)steps_,
            (unsigned long)rate, (unsigned long)due, (unsigned long)pulses_, (unsigned long)out, (unsigned long)in,
            (unsigned long)errors, (unsigned long)found_, (unsigned long)written_, (unsigned long)back_);
    }

    // With SYNC IN empty there must be no pulse and no step. NONE: it was not followed.
    int emptyLine(char* t, size_t cap, const app::Transport& tp) const {
        const bool listens = tp.playing && tp.clockExt == 2, started = tp.gstep >= 0 || steps_;
        return snprintf(t, cap, "unplugged sync=%s listens=%d pulses_in=%lu started=%d steps=%lu\r\n",
                        !listens                 ? "NONE"
                            : pulses_ || started ? "FAIL"
                                                 : "PASS",
                        listens, (unsigned long)pulses_, started, (unsigned long)steps_);
    }

   private:
    Bytes from_ = {};
    uint32_t steps_ = 0, pulses_ = 0, written_ = 0, back_ = 0, found_ = 0;
    int32_t step_ = -1;
    uint8_t pulse_ = 0, heard_ = 0;
    bool loops_ = false;
};

}   // namespace board
