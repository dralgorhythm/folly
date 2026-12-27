#ifndef __APP_ROLES_SAMPLEPREVIEW_H
#define __APP_ROLES_SAMPLEPREVIEW_H

#include "app/Toast.h"

namespace app {

// A client that cannot preview keeps the silent defaults.
class SamplePreview {
   public:
    virtual ~SamplePreview() {}
    virtual void auditionSample(int sample) {}
    virtual Toast auditionProblem() { return kNoToast; }   // why the last auditionSample stayed silent
    virtual void auditionSlice(int sample, int slice) {}
    // the lane plays it until previewOver; the project is not changed
    virtual void previewPreset(int part, int preset) {}
    virtual void previewOver() {}
};

}   // namespace app

#endif
