#ifndef __APP_EXPORTSESSION_H
#define __APP_EXPORTSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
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
    const char* note() const { return note_.c_str(); }   // how the last one ended, on EXPORT until the next

    // Starts the render of the chosen song as the chosen kind. False: it did not start, and note() says why.
    bool start() {
        status_ = ExportStatus();
        status_.kind = (uint8_t)kind_;
        note_.clear();
        if (!exporter_.exportStart(kind_, song_)) {
            const char* why = exporter_.exportWhy();
            note_.add("NOT EXPORTED").add(" \xC2\xB7 ").add(why ? why : "NO CARD");
            return false;
        }
        running_ = true;
        return true;
    }

    const char* place() { return exporter_.exportPlace(); }   // where an export goes, for the PROJECT screen
    void cancel() { exporter_.exportCancel(); }   // STOP: the render ends on a later pump, as stopped

    // A slice more of the render, from the main loop.
    Pump pump() {
        if (!running_) return Pump::Idle;
        const uint8_t was = status_.percent;
        if (exporter_.exportStep(status_)) return status_.percent != was ? Pump::Progress : Pump::Running;
        running_ = false;
        note_.clear();
        if (status_.result == EXPORT_DONE) {
            note_.add(status_.kind == EXPORT_MIDI ? "MIDI FILE" : status_.kind == EXPORT_STEMS ? "STEMS" : "SONG").add(" SAVED \xC2\xB7 ").add(exporter_.exportWhere());
            if (status_.missing) note_.add(" \xC2\xB7 ").num(status_.missing).add(status_.missing == 1 ? " SAMPLE MISSING" : " SAMPLES MISSING");
        } else if (status_.result == EXPORT_STOPPED) {
            note_.add("EXPORT STOPPED");
        } else {
            const char* why = exporter_.exportWhy();
            note_.add("EXPORT FAILED").add(" \xC2\xB7 ").add(why ? why : "CARD WRITE FAILED");
        }
        return Pump::Finished;
    }

private:
    Exporter& exporter_;
    int song_ = 0, kind_ = EXPORT_WAV;
    bool running_ = false;
    ExportStatus status_;
    Text note_;
};

}  // namespace app

#endif
