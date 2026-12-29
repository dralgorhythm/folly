#ifndef __AUDIO_RENDERER_H
#define __AUDIO_RENDERER_H

// The song's bar line in the block just rendered (audio/Recorder.h counts in bars).
struct BarNow {
    bool playing = false;
    int at = -1;   // where in the block a bar begins; -1: nowhere
    int bar = 0;   // counted from PLAY
};

// Fills blocks of stereo float samples in [-1, 1]. No HAL: the host tests run the same renderers.
class AudioRenderer {
   public:
    virtual ~AudioRenderer() {}
    // Called by the audio interrupt before every render(): queued control changes (MIDI) need no lock here.
    virtual void beginBlock() {}
    virtual void render(float* left, float* right, int frames) = 0;
    virtual BarNow barNow(int frames) const { return {}; }   // for the block just rendered
    // In that block, of 32 frames at most, the lane Folly listens to, as one side. Null: none, or silence.
    virtual const float* heardLane() const { return nullptr; }
    virtual float heardGain() const { return 1.0f; }   // from there to the outputs: its LEVEL and MAIN
    // Whether that lane goes on to the outputs. Told after every block, for the next
    virtual void laneGoesOut(bool yes) {}
};

#endif
