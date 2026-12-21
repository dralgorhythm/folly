#ifndef __APP_EXPORTSESSION_H
#define __APP_EXPORTSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toasts.h"
#include "app/roles/Exporter.h"

// The song export's session, split out of Ui (docs/EXPORT.md): which song and what to make (EXPORT on PROJECT's knobs), whether a render is
// running, its progress, and how the last one ended. It drives the Exporter role (exportStart, exportStep, exportCancel,
// exportWhy, exportWhere). Whether the song has anything to play, stopping the transport first, the toast and the redraw stay with Ui,
// which is handed each message and says it. Main loop only. Header only.
namespace app {

class ExportSession {
public:
    // What one pump of the render came to.
    enum class Pump : uint8_t {
        Idle,       // no render is running
        Running,    // it goes on, nothing to redraw
        Progress,   // it goes on, and the percentage has moved
        Finished,   // it has just ended: note() says how
    };

    explicit ExportSession(Exporter& ex) : exporter_(ex) {}

    // ---- the knobs
    int song() const { return song_; }
    void setSong(int s) { song_ = s; }
    int kind() const { return kind_; }
    void setKind(int k) { kind_ = k; }

    // ---- the render
    bool running() const { return running_; }   // the whole instrument is busy: only STOP does anything meanwhile
    const ExportStatus& status() const { return status_; }
    const ToastMsg& note() const { return note_; }        // how the last one ended (a toast)
    const char* noteText() const { return noteText_.c_str(); }   // ... as words, on EXPORT until the next

    // Starts the render of the chosen song as the chosen kind. False: it did not start, and note() says why.
    bool start() {
        status_ = ExportStatus();
        status_.kind = (uint8_t)kind_;
        setNote(ToastMsg{});
        if (!exporter_.exportStart(kind_, song_)) {
            const Toast why = exporter_.exportWhy();
            setNote(ToastMsg{why != Toast::None ? why : Toast::NotExported});
            return false;
        }
        running_ = true;
        return true;
    }

    const char* place() const { return exporter_.exportPlace(); }   // where an export goes, for the PROJECT screen
    void cancel() { exporter_.exportCancel(); }   // STOP: the render ends on a later pump, as stopped

    // A slice more of the render, from the main loop.
    Pump pump() {
        if (!running_) return Pump::Idle;
        const uint8_t was = status_.percent;
        if (exporter_.exportStep(status_)) return status_.percent != was ? Pump::Progress : Pump::Running;
        running_ = false;
        if (status_.result == EXPORT_DONE && status_.missing) setNote(ToastMsg{Toast::SamplesMissing, status_.missing});
        else if (status_.result == EXPORT_DONE) {
            const Toast saved = status_.kind == EXPORT_MIDI ? Toast::MidiSaved : status_.kind == EXPORT_STEMS ? Toast::StemsSaved : Toast::SongSaved;
            setNote(ToastMsg{saved, 0, 0, exporter_.exportWhere()});
        } else if (status_.result == EXPORT_STOPPED) {
            setNote(ToastMsg{Toast::ExportStopped});
        } else {
            const Toast why = exporter_.exportWhy();
            setNote(ToastMsg{why != Toast::None ? why : Toast::ExportFailed});
        }
        return Pump::Finished;
    }

private:
    Exporter& exporter_;
    int song_ = 0, kind_ = EXPORT_WAV;
    bool running_ = false;
    ExportStatus status_;
    void setNote(const ToastMsg& m) {
        note_ = m;
        toastText(noteText_, m);
    }
    ToastMsg note_;
    Text noteText_;

};

}  // namespace app

#endif
