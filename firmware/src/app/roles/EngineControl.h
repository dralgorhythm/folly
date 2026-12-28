#ifndef __APP_ROLES_ENGINECONTROL_H
#define __APP_ROLES_ENGINECONTROL_H

namespace app {

class EngineControl {
   public:
    virtual ~EngineControl() {}
    virtual void setAutoDegrade(bool on) {}
    // a part may play other wavetable banks: load them now, not at the sweep
    virtual void wavesChanged() {}
    virtual void stopAllSound() {}
    // the same, but returns once it has faded: before another song comes in
    virtual void quiet() { stopAllSound(); }
    // The audio interrupt does not run meanwhile: for an edit the sequencer must see whole. A few microseconds, nothing
    // slow inside, and only through AudioHold. Must allow nesting.
    virtual void holdAudio(bool hold) {}
    // THROW: while on, the lane's send on `slot` (0 A, 1 B) is full; off, it glides back. Any thread; applied at the
    // next block.
    virtual void throwSend(int lane, int slot, bool on) {}
    // MIDI's switches, the device's and not the project's. A slot that is off hears nothing and its tail rings out;
    // `insertOn`: the lane's amp. Any thread; applied at the next block.
    virtual void slotOn(int slot, bool on) {}
    virtual void insertOn(int lane, bool on) {}
};

#if DBOY_BOARD_SESSION   // the longest hold's caller, for the log
inline const void* gHeldFrom = nullptr;
#endif
// The only way to hold the audio: an early return can't leave it held. Never inlined: tools/pack_image.py finds what
// runs in a hold by these two calls.
class AudioHold {
   public:
    __attribute__((noinline)) explicit AudioHold(EngineControl& e) : e_(e) {
#if DBOY_BOARD_SESSION
        if (!gHeldFrom) gHeldFrom = __builtin_return_address(0);
#endif
        e_.holdAudio(true);
    }
    __attribute__((noinline)) ~AudioHold() { e_.holdAudio(false); }
    AudioHold(const AudioHold&) = delete;
    AudioHold& operator=(const AudioHold&) = delete;

   private:
    EngineControl& e_;
};

}   // namespace app

#endif
