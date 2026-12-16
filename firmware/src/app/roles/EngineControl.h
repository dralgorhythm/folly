#ifndef __APP_ROLES_ENGINECONTROL_H
#define __APP_ROLES_ENGINECONTROL_H

namespace app {

// What the UI asks of the audio engine.
class EngineControl {
   public:
    virtual ~EngineControl() {}
    virtual void setAutoDegrade(bool on) {}
    virtual void wavesChanged() {}                       // a part's oscillators may play other wavetable banks now: load them without waiting for the sweep
    virtual void stopAllSound() {}                       // STOP / project load: release every voice
    // A few microseconds in which the audio interrupt does not run: for an edit the sequencer must see whole (a song row removed and
    // the playing position moved with it). Nothing slow inside.
    virtual void holdAudio(bool hold) {}
};

}  // namespace app

#endif
