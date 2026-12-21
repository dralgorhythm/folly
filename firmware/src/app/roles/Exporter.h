#ifndef __APP_ROLES_EXPORTER_H
#define __APP_ROLES_EXPORTER_H

#include <stdint.h>

#include "app/Toasts.h"

namespace app {

// EXPORT on PROJECT: a song to files
enum ExportKind : uint8_t { EXPORT_WAV, EXPORT_STEMS, EXPORT_MIDI };
constexpr int kExportKinds = 3;
enum ExportResult : uint8_t { EXPORT_RUNNING, EXPORT_DONE, EXPORT_STOPPED, EXPORT_FAILED };
struct ExportStatus {
    uint8_t kind = 0, result = EXPORT_RUNNING, percent = 0, stem = 0, stems = 0;
    uint16_t missing = 0;     // samples the project uses that could not be loaded
};

class Exporter {
   public:
    virtual ~Exporter() {}
    virtual bool exportStart(int kind, int song) { return false; }   // false: it did not start, and exportWhy may say why
    virtual bool exportStep(ExportStatus& out) { return false; }     // some more of it, from the main loop. False: it is over, out.result says how
    virtual void exportCancel() {}
    virtual Toast exportWhy() { return Toast::None; }                  // why it did not start, or failed (None: no reason known)
    virtual const char* exportWhere() { return "FOLDER EXPORT"; }      // for the message at the end
    virtual const char* exportPlace() { return "It goes to the card, in Export, in a folder with the project's name."; }
};

}  // namespace app

#endif
