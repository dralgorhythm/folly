#ifndef __APP_ROLES_RECORDER_H
#define __APP_ROLES_RECORDER_H

#include <stdint.h>

#include "app/Toast.h"

namespace app {

// Recording: what the REC screen's knobs say, and how it is going. (audio/Recorder.h does the work on the board.)
struct RecSettings {
    uint8_t source = 0;       // 0 the line input, 1 what the Drumboy is playing
    uint8_t channel = 0;      // 0 L+R, 1 L, 2 R
    uint8_t autoCapture = 1;  // 1: wait for the input to pass the threshold, so a take starts on its sound and not on the wait before it
    uint8_t gain = 0;         // the line input's gain: 0..15, 1.5 dB each
    uint8_t monitor = 0;      // 0..127: how much of the line input goes on to the outputs
    uint8_t stop = 0;         // index into kRecStops
    int8_t thresholdDb = -30; // -60..-6
    uint8_t bars = 2;         // index into kRecBars
    uint32_t need = 0;        // the frames those bars take at the song's tempo. 0: BARS is FREE or the song is stopped, and the take is not in bars
};
constexpr int kRecStopChoices = 5;
static const float kRecStops[kRecStopChoices] = {0.0f, 0.5f, 1.0f, 2.0f, 4.0f};   // seconds below the threshold that end a take (0: off)
constexpr int kRecBarChoices = 5;
static const uint8_t kRecBars[kRecBarChoices] = {0, 1, 2, 4, 8};   // bars a take lasts (0: FREE)
enum RecState : uint8_t { REC_IDLE, REC_ARMED, REC_TAKING, REC_DONE };
struct RecStatus {
    uint8_t state = REC_IDLE;
    bool clipped = false;
    float peak = 0.0f;        // 0..1, since the last look
    uint32_t frames = 0, capacity = 0, rate = 44100;
    const int16_t* data = nullptr;
    uint8_t bars = 0;         // the take is this many bars, from a line to a line (0: it is not)
    int playing = -1;         // the frame of a finished take that sounds now, going round with the song; -1 none
};

// Line-in recording. A client without a recorder keeps the defaults (recAvailable false).
class Recorder {
   public:
    virtual ~Recorder() {}
    virtual bool recAvailable() { return false; }
    virtual void recListen(const RecSettings& s, bool on) {}   // the screen is open: the meter runs, the line input is on with this gain and monitor
    virtual bool recStart(const RecSettings& s) { return false; }   // false: no memory free, or not enough for `need`
    virtual Toast recNoRoom() { return kNoToast; }   // what a refused recStart means here (none: NO ROOM FOR TAKES)
    virtual void recStop() {}                            // waiting: gives up. Taking: the take ends
    virtual void recStatus(RecStatus& out) {}
    virtual int recKeep() { return -1; }                 // the take becomes a sample (saved to the card if there is one): its number, or -1
    virtual void recDiscard() {}
    virtual int recSaveError() { return 0; }             // why the last kept take is not on the card: 0 it is, -1 no card, else a card error
};

}  // namespace app

#endif
