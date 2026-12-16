#ifndef __APP_SERVICES_H
#define __APP_SERVICES_H

#include "app/roles/CardStore.h"
#include "app/roles/Clock.h"
#include "app/roles/EngineControl.h"
#include "app/roles/EngineStatus.h"
#include "app/roles/Exporter.h"
#include "app/roles/Random.h"
#include "app/roles/Recorder.h"
#include "app/roles/SamplePreview.h"

// What the UI needs from the rest of the instrument, as the set of role interfaces in app/roles/: time and dice, sound previews, line-in
// recording, song export, the SD card's project slots, and the audio engine (its status, and what the UI asks of it). The board
// implements the composed Services over the drivers and the audio engine; the host tests implement it in memory.
//
// Services is only the composition, for wiring: Ui is built over one Services, and hands each collaborator / mode controller just the
// roles it uses. A unit that takes a role interface (Clock&, CardStore&, ...) runs against a fake of that role alone.
namespace app {

class Services : public Clock, public Random, public SamplePreview, public Recorder, public Exporter, public CardStore, public EngineStatus, public EngineControl {
   public:
    // (what an export that did not start or failed says, when the implementation has nothing better: the card's problem)
    const char* exportWhy() override { return cardProblem(); }
};

}  // namespace app

#endif
