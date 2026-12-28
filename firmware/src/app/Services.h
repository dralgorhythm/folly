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

// What the UI needs from the rest of the instrument: the role interfaces composed, for wiring only. The board
// implements it over the drivers, the host tests in memory. A unit takes just the roles it uses, so a test can fake
// one.
namespace app {

class Services : public Clock,
                 public Random,
                 public SamplePreview,
                 public Recorder,
                 public Exporter,
                 public CardStore,
                 public EngineStatus,
                 public EngineControl,
                 public Lights {
   public:
    // Only Services inherits both roles: an export that failed for want of the card gets the card's reason. A bare
    // Exporter must give its own.
    Toast exportWhy() override { return cardProblem(); }
};

}   // namespace app

#endif
