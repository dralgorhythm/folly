#ifndef __APP_SERVICES_H
#define __APP_SERVICES_H

#include "app/roles/Brightness.h"
#include "app/roles/CardStore.h"
#include "app/roles/Clock.h"
#include "app/roles/EngineControl.h"
#include "app/roles/EngineStatus.h"
#include "app/roles/Exporter.h"
#include "app/roles/Random.h"
#include "app/roles/Recorder.h"
#include "app/roles/SamplePreview.h"

// What the UI needs from the rest of the instrument, as the set of role interfaces in app/roles/: time and dice, sound previews, line-in
// recording, song export, the SD card's project slots, the audio engine (its status, and what the UI asks of it), and the lights. The board
// implements the composed Services over the drivers and the audio engine; the host tests implement it in memory.
//
// Services is only the composition, for wiring: Ui is built over one Services, and hands each collaborator / mode controller just the
// roles it uses. A unit that takes a role interface (Clock&, CardStore&, ...) runs against a fake of that role alone.
namespace app {

class Services : public Clock, public Random, public SamplePreview, public Recorder, public Exporter, public CardStore, public EngineStatus, public EngineControl, public Lights {
   public:
    // KNOWN SEAM: this bridges the Exporter role to the CardStore role (an export that failed for want of the card says the card's problem).
    // It lives here, on the composition, precisely because only Services inherits both roles — the Exporter role cannot name CardStore, so its
    // own default stays nullptr. A unit given a bare Exporter& (a test fake, a future standalone exporter) therefore does NOT get this bridge and
    // must say its own "why"; the wiring that wants the card's problem surfaced is the board's, kept in one place, here.
    Toast exportWhy() override { return cardProblem(); }
};

}  // namespace app

#endif
