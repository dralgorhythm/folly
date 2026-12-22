#ifndef __APP_ROLES_SAMPLEPREVIEW_H
#define __APP_ROLES_SAMPLEPREVIEW_H

#include "app/Toasts.h"

namespace app {

// Sound previews (BROWSE, the sample knobs). Every call has a silent default: a client that cannot preview just does not.
class SamplePreview {
   public:
    virtual ~SamplePreview() {}
    virtual void auditionSample(int sample) {}
    virtual Toast auditionProblem() { return Toast::None; }   // why the last auditionSample stayed silent, for the screen
    virtual void auditionSlice(int sample, int slice) {}
    virtual void previewPreset(int part, int preset) {}  // the lane plays it in place of its own sound (the project is not changed) ...
    virtual void previewOver() {}                        // ... until this
};

}  // namespace app

#endif
