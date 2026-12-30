#ifndef __AUDIO_RENDERER_H
#define __AUDIO_RENDERER_H

// The song's bar line in the block just rendered (audio/Recorder.h counts in bars).
struct BarNow {
    bool playing = false;
    int at = -1;   // where in the block a bar begins; -1: nowhere
    int bar = 0;   // counted from PLAY
};

// A take of the lane Folly listens to, going round in that lane's place (audio/Recorder.h)
class LaneTake {
   public:
    // Audio interrupt, within render(): adds it to the lanes' sum, before what the song's mix does to all of them.
    // `gain`: that lane's fader. `main`: MAIN, which comes after it
    virtual void inMix(float* left, float* right, int frames, const BarNow& now, float gain, float main) = 0;

   protected:
    ~LaneTake() {}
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
    // Before every render(): what to play in that lane's place
    virtual void giveTake(LaneTake* take) {}
    // Whether that lane goes on to the outputs. Told after every block, for the next
    virtual void laneGoesOut(bool yes) {}
};

#endif
