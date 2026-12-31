// Out of line, so that the sessions' headers need not include app/Toasts.h.
#include <math.h>

#include "app/ExportSession.h"
#include "app/RecordSession.h"
#include "app/SampleBrowser.h"
#include "app/Toasts.h"

namespace app {

static_assert(kSampleNameLen - 1 <= kToastNameMax, "a sample's toast shows all of its name (docs/SAMPLE_BROWSER.md)");

RecFrom RecordSession::from() const {
    if (set_.folly) return REC_FOLLY;
    return (open() ? rec_.lane >= 0 : hears_ != 0) ? REC_LANE : REC_LINE;
}

void RecordSession::listen(bool on) {
    RecSettings s = set_;
    if (s.laneOpen) s.monitor = 0;
    recorder_.recListen(s, told_ = from(), on);
}

Toast RecordSession::pace(uint32_t need, float give) {
    if (rec_.state == REC_TAKING) {
        set_.bars = waits_;
        if (set_.need && need && fabsf((float)need - (float)set_.need) > give * (float)set_.need) recorder_.recStop();
        return Toast::None;
    }
    if (rec_.state != REC_ARMED) {
        set_.need = need;
        fit();
        return Toast::None;
    }
    if (need || waits_ != set_.bars) set_.need = set_.bars ? need : 0;   // stopped, it waits for PLAY
    if (waits_ == set_.bars) return Toast::None;
    refresh();
    if (rec_.state != REC_ARMED) return Toast::None;
    recorder_.recStop();
    refresh();
    return rec_.state == REC_IDLE ? key(0) : Toast::None;
}

Toast RecordSession::key(int sampleCount) {
    recorder_.recStatus(rec_);
    if (rec_.state == REC_ARMED) {
        recorder_.recStop();
        return Toast::RecDisarmed;
    }
    if (rec_.state == REC_TAKING) {
        recorder_.recStop();
        return Toast::None;
    }
    // AUTO STOP may have ended it unnoticed: the press meant to stop it must not lose it
    if (rec_.state == REC_DONE) {
        if (!sure(Toast::RecAgainDrops)) return asked_;
        recorder_.recDiscard();
    }
    forget();
    ofLast_ = false;
    // at REC, not at OK: a take that can't be kept is not recorded at all
    if (sampleCount >= kMaxSamples) return Toast::SampleListFull;
    waits_ = set_.bars;
    if (!recorder_.recStart(set_, from())) {
        if (set_.need && kRecBars[set_.bars] > 1) return Toast::NoRoomForBars;
        const Toast why = recorder_.recNoRoom();
        return why != kNoToast ? why : Toast::NoRoomForTakes;
    }
    seen_ = set_.need || set_.autoCapture ? REC_ARMED : REC_TAKING;
    recorder_.recStatus(rec_);
    if (set_.need) return Toast::WaitingForBar;
    return set_.autoCapture ? Toast::WaitingForSound : Toast::Recording;
}

bool RecordSession::sure(Toast question) {
    const bool again = asked_ == question;
    asked_ = again ? Toast::None : question;
    return again;
}

Toast RecordSession::drop(bool& dropped) {
    refresh();
    dropped = false;
    if (rec_.state != REC_DONE) return Toast::None;
    if (!sure(Toast::ClearAgainDrops)) return asked_;
    dropped = discard();
    return Toast::None;
}

Toast RecordSession::last(int sampleCount) {
    refresh();
    if (!recorder_.recHasLast(set_)) return Toast::NothingHeardYet;
    if (sampleCount >= kMaxSamples) return Toast::SampleListFull;
    if (rec_.state == REC_TAKING || rec_.state == REC_DONE) {
        if (!sure(Toast::DotAgainDrops)) return asked_;
        recorder_.recDiscard();
    } else if (rec_.state == REC_ARMED) recorder_.recStop();
    forget();
    ofLast_ = recorder_.recLast(set_);
    refresh();
    seen_ = rec_.state;
    fit();
    return ofLast_ ? Toast::None : Toast::NoRoomForTakes;
}

// The window's end stays where it is while BARS is turned
void RecordSession::fit() {
    if (!ofLast() || !rec_.took) return;
    const int asked = kRecBars[set_.bars], n = asked && asked < rec_.took ? asked : rec_.took;
    if (n == rec_.bars) return;
    const int from = rec_.from + rec_.bars - n;
    recorder_.recWindow(from > 0 ? from : 0, n);
    refresh();
}

bool RecordSession::move(int bars) {
    refresh();
    if (!ofLast() || !rec_.took) return false;
    const int most = rec_.took - rec_.bars, from = rec_.from + bars;
    if (from >= 0 && from <= most) recorder_.recWindow(from, rec_.bars);
    refresh();
    return true;
}

ToastMsg RecordSession::saveNote() {
    const int err = recorder_.recSaveError();
    if (err == 0) return ToastMsg{};
    const Toast why = card_.cardProblem();
    if (err > 0 && why == Toast::None) return ToastMsg{Toast::CardErrorNum, err};
    return ToastMsg{why != Toast::None ? why : Toast::NoCard};
}

bool RecordSession::poll(uint32_t now, Toast& msg) {
    msg = Toast::None;
    if (now - last_ < kPollMs) return false;
    last_ = now;
    recorder_.recStatus(rec_);
    level_ = rec_.peak > level_ ? rec_.peak : level_ * 0.8f;
    if (rec_.state != seen_) {
        if (rec_.state == REC_TAKING && seen_ == REC_ARMED) msg = Toast::Recording;
        if (rec_.state == REC_DONE)
            msg = rec_.clipped ? Toast::TakeClipped : set_.need && !rec_.bars ? Toast::TakeOffBars : Toast::None;
        seen_ = rec_.state;
    }
    return true;
}

SampleBrowser::Turn SampleBrowser::turn(const Pick& p, int dir) {
    Turn t;
    if (!lib_.count) return t;
    const int now = p.own;
    if (now < 0 && dir < 0) return t;   // LANE is the step knob's left stop
    if (now < 0 || moved(p)) return put(shown(p));
    const int to = lib_.catNext(now, dir);
    if (to >= 0) return put(to);
    // past the folder's first: the step goes back to the lane's sample
    if (p.step >= 0 && dir < 0) return put(-1);
    t.kind = Turn::Say;
    t.msg = ToastMsg{dir > 0 ? Toast::LastIn : Toast::FirstIn, 0, 0, lib_.cats[lib_.items[now].cat]};
    return t;
}

ToastMsg SampleBrowser::folderTurn(const Pick& p, int dir) {
    if (!lib_.count) return ToastMsg{};
    const int was = folder(p), cat = lib_.catStep(was, dir, false);
    if (cat == was) return ToastMsg{};
    const int own = p.own;
    if (p.step < 0) laneFolder_[p.lane] = lib_.items[own].cat == cat ? 0 : (uint8_t)cat;
    else {
        stepFolder_[p.lane] = (uint8_t)cat;
        stepMoved_ = own >= 0 && lib_.items[own].cat != cat ? p.place : -1;
    }
    auditionWait_ = shown(p);
    auditionAt_ = clock_.nowMs() + kPreviewDelayMs;
    return ToastMsg{Toast::FolderSamples, lib_.catSize(cat), 0, lib_.cats[cat]};
}

ToastMsg SampleBrowser::note(const Pick& p, int sample) {
    if (sample < 0) return ToastMsg{Toast::StepFollowsLane, p.step + 1};
    const SampleItem& it = lib_.items[sample];
    remember(sample);
    return ToastMsg{Toast::PickedSample, lib_.catPlace(sample) + 1, lib_.catSize(it.cat), it.name};
}

bool ExportSession::start() {
    status_ = ExportStatus();
    status_.kind = (uint8_t)kind_;
    setNote(ToastMsg{});
    if (!exporter_.exportStart(kind_, song_)) {
        const Toast why = exporter_.exportWhy();
        setNote(ToastMsg{why != Toast::None ? why : Toast::NotExported, 0, 0, exporter_.exportWhere()});
        return false;
    }
    running_ = true;
    return true;
}

ExportSession::Pump ExportSession::pump() {
    if (!running_) return Pump::Idle;
    const uint8_t was = status_.percent;
    if (exporter_.exportStep(status_)) return status_.percent != was ? Pump::Progress : Pump::Running;
    running_ = false;
    if (status_.result == EXPORT_DONE && status_.missing) {
        const Toast lacks = status_.kind != EXPORT_PACK ? Toast::ExportMissing
            : status_.missing == 1                      ? Toast::PackMissesOne
                                                        : Toast::PackMisses;
        setNote(ToastMsg{lacks, status_.missing});
    } else if (status_.result == EXPORT_DONE) {
        const Toast saved = status_.kind == EXPORT_MIDI ? Toast::MidiSaved
            : status_.kind == EXPORT_PACK               ? Toast::SongPacked
            : status_.kind == EXPORT_STEMS              ? Toast::StemsSaved
                                                        : Toast::SongSaved;
        setNote(ToastMsg{saved, 0, 0, exporter_.exportWhere()});
    } else if (status_.result == EXPORT_STOPPED) {
        setNote(ToastMsg{Toast::ExportStopped});
    } else {
        const Toast why = exporter_.exportWhy();
        setNote(ToastMsg{why != Toast::None ? why : Toast::ExportFailed, 0, 0, exporter_.exportWhere()});
    }
    return Pump::Finished;
}

}   // namespace app
