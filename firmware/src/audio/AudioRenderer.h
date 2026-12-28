#ifndef __AUDIO_RENDERER_H
#define __AUDIO_RENDERER_H

// The song's bar line in the block just rendered (audio/Recorder.h counts in bars).
struct BarNow {
    bool playing = false;
    int at = -1;   // where in the block a bar begins; -1: not in this one
    int bar = 0;   // which bar, counted from PLAY
};

// Fills blocks of stereo float samples in [-1, 1]. No HAL: the same renderers run in the host tests.
class AudioRenderer {
   public:
    virtual ~AudioRenderer() {}
    // Called by the audio interrupt at the start of every block, before render() and in its context: queued control
    // changes (MIDI) need no lock here.
    virtual void beginBlock() {}
    virtual void render(float* left, float* right, int frames) = 0;
    virtual BarNow barNow(int frames) const { return {}; }   // for the block just rendered
};

#endif
