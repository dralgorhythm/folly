#ifndef __APP_EXPORTSESSION_H
#define __APP_EXPORTSESSION_H

#include <stdint.h>

#include "app/Fmt.h"
#include "app/Toast.h"
#include "app/roles/Exporter.h"

// The song export's session (docs/EXPORT.md): what to make, the running render, how the last one ended. Whether there
// is anything to play, stopping the transport first, the toast and the redraw are Ui's. Main loop only.
namespace app {

class ExportSession {
   public:
    enum class Pump : uint8_t {
        Idle,
        Running,   // nothing to redraw
        Progress,   // the percentage has moved
        Finished,   // note() says how
    };

    explicit ExportSession(Exporter& ex) : exporter_(ex) {}

    int song() const { return song_; }
    void setSong(int s) { song_ = s; }
    int kind() const { return kind_; }
    void setKind(int k) { kind_ = k; }

    bool running() const { return running_; }   // only STOP does anything meanwhile
    const ExportStatus& status() const { return status_; }
    const ToastMsg& note() const { return note_; }   // how the last one ended
    const char* noteText() const { return noteText_.c_str(); }   // as words, until the next

    // False: it did not start, note() says why.
    bool start();

    const char* place() const { return exporter_.exportPlace(); }
    void cancel() { exporter_.exportCancel(); }   // the render ends on a later pump

    Pump pump();

   private:
    Exporter& exporter_;
    int song_ = 0, kind_ = EXPORT_WAV;
    bool running_ = false;
    ExportStatus status_;
    void setNote(const ToastMsg& m) {
        note_ = m;
        toastInto(noteText_, m);
    }
    ToastMsg note_;
    Text noteText_;
};

}   // namespace app

#endif
