#ifndef __APP_ROLES_EXPORTER_H
#define __APP_ROLES_EXPORTER_H

#include <stdint.h>

#include "app/Toast.h"

namespace app {

enum ExportKind : uint8_t { EXPORT_WAV, EXPORT_STEMS, EXPORT_MIDI, EXPORT_PACK };
constexpr int kExportKinds = 4;
// Writes from the song as it lies in memory: what plays plays on.
constexpr bool exportsBeside(int kind) { return kind >= EXPORT_MIDI; }
enum ExportResult : uint8_t { EXPORT_RUNNING, EXPORT_DONE, EXPORT_STOPPED, EXPORT_FAILED };
struct ExportStatus {
    uint8_t kind = 0, result = EXPORT_RUNNING, percent = 0, stem = 0, stems = 0;
    uint16_t missing = 0;   // samples the project uses that could not be loaded
};

class Exporter {
   public:
    virtual ~Exporter() {}
    virtual bool exportStart(int kind, int song) { return false; }   // false: it did not start; exportWhy may say why
    // main loop: call until false; then out.result says how it ended
    virtual bool exportStep(ExportStatus& out) { return false; }
    virtual void exportCancel() {}
    virtual Toast exportWhy() { return kNoToast; }
    virtual const char* exportWhere() { return "FOLDER EXPORT"; }   // for the message at the end
    virtual const char* exportPlace() { return "It goes to the card, in Export, in a folder with the project's name."; }
};

}   // namespace app

#endif
