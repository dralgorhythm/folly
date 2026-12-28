#ifndef __BOARD_CARD_SOAK_H
#define __BOARD_CARD_SOAK_H

#include <stdint.h>

#include "app/Model.h"
#include "app/SampleLib.h"

// The card under load, for a TEST CARD ONLY, in debug builds (tools/board_script.py). It stops at the first fault and
// leaves the card as it is. Writes to /MY FOLLY/SOAK, project slot 8 and a preset called SOAK TEST.
namespace board {

enum class SoakError : uint32_t {
    None,
    Refused,
    Open,
    Write,
    Close,
    ReadBack,
    Mismatch,
    EarlierFile,
    ProjectSave,
    ProjectLoad,
    ProjectDiffers,
    PresetSave,
    Remove,
    CardCheck
};

struct SoakStatus {   // the mailbox's soak words, in this order
    uint32_t running, rounds, target, fileWrites, fileReads, projectSaves, presetSaves, cardChecks, megabytes, error,
        errorRound, errorDetail;
};

extern SoakStatus soakStatus;

void soakInit();   // before the heap is sealed
void soakStart(uint32_t rounds);
// Main loop, once a pass: one round if one is due. `scratch`: a project's room for the load.
void soakStep(const app::Project& pj, app::Project& scratch, const app::SampleLib& lib);

}   // namespace board

#endif
