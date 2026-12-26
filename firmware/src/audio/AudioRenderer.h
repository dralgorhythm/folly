#ifndef __AUDIO_RENDERER_H
#define __AUDIO_RENDERER_H

// The song's bar line in the block just rendered, for what is counted in bars (audio/Recorder.h).
struct BarNow {
    bool playing = false;
    int at = -1;    // where in the block a bar begins, -1: in another one
    int bar = 0;    // ... and which, counted from PLAY as a loop on SYNC is
};

// Anything that can fill one block of stereo float samples in [-1, 1]. The CATHODE voice engine and the whole instrument plug in
// behind this; the first milestone used a test tone. No HAL: the same renderers run in the host tests.
class AudioRenderer {
   public:
    virtual ~AudioRenderer() {}
    // Called once at the start of every block, in the audio interrupt, before render(). The place to apply queued control
    // changes (MIDI): it runs in the same context as render(), so the engine needs no locking.
    virtual void beginBlock() {}
    virtual void render(float* left, float* right, int frames) = 0;
    virtual BarNow barNow(int frames) const { return {}; }   // of the block of `frames` just rendered
};

#endif
