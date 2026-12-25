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
    virtual void quiet() { stopAllSound(); }             // the same, and back once it has faded: before another song comes in
    // A few microseconds in which the audio interrupt does not run: for an edit the sequencer must see whole (a song row removed and
    // the playing position moved with it). Nothing slow inside.
    // Pair every hold with its release through AudioHold below, never by hand. An implementation must allow nesting (a hold inside a hold).
    virtual void holdAudio(bool hold) {}
    // THROW (design 12.2): while on, lane `lane`'s send on send slot `slot` (0 A, 1 B) is full, whatever its knob; off, it glides back and the
    // echoes ring out. Any thread; the audio applies it at its next block.
    virtual void throwSend(int lane, int slot, bool on) {}
    // MIDI DIN control (#400): send slot `slot` switched on or off (off: it hears nothing, its tail rings out), lane `lane`'s insert (its amp)
    // likewise. The device's switches, not the project's. Any thread; the audio applies them at its next block.
    virtual void slotOn(int slot, bool on) {}
    virtual void insertOn(int lane, bool on) {}
};

#if DBOY_BOARD_SESSION   // a card's log names the longest hold (board/BoardServices.cpp)
inline const void* gHeldFrom = nullptr;
#endif
// The audio held for the scope: `{ const AudioHold hold(engine); ...edit the sequencer must see whole... }`. The one way to hold it, so a hold
// can never be left open by an early return, and every copy the audio interrupt reads goes through the same rule. Never inlined:
// tools/pack_image.py finds what runs in a hold by these two calls.
class AudioHold {
   public:
    __attribute__((noinline)) explicit AudioHold(EngineControl& e) : e_(e) {
#if DBOY_BOARD_SESSION
        if (!gHeldFrom) gHeldFrom = __builtin_return_address(0);   // (the outermost)
#endif
        e_.holdAudio(true);
    }
    __attribute__((noinline)) ~AudioHold() { e_.holdAudio(false); }
    AudioHold(const AudioHold&) = delete;
    AudioHold& operator=(const AudioHold&) = delete;

   private:
    EngineControl& e_;
};

}  // namespace app

#endif
