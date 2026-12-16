#ifndef __APP_ROLES_ENGINESTATUS_H
#define __APP_ROLES_ENGINESTATUS_H

namespace app {

// What the audio engine reports (read only): for the voice meters and the MIXER's cost bars.
class EngineStatus {
   public:
    virtual ~EngineStatus() {}
    virtual int activeVoices(int part) { return 0; }
    virtual float cpuLoad() { return 0.0f; }             // smoothed, 0..1+
    virtual int degradeLevel() { return 0; }             // steps of the ladder applied now
};

}  // namespace app

#endif
