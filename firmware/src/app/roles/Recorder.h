#ifndef __APP_ROLES_RECORDER_H
#define __APP_ROLES_RECORDER_H

#include <stdint.h>

#include "app/Toast.h"

namespace app {
struct SpreadRoom;

// The REC screen's settings and the recording's state (audio/Recorder.h records).
// audio::Recorder::Source, in its order; which lane: Project::hears
enum RecFrom : uint8_t { REC_LINE, REC_FOLLY, REC_LANE };
struct RecSettings {
    uint8_t folly = 0;   // 1: the next take is of all that Folly plays, not of what it hears (app/Hears.h)
    uint8_t autoCapture = 1;   // 1: a take starts when the input passes the threshold
    uint8_t monitor = 0;   // 0..127: the line input's share in the outputs
    uint8_t laneOpen = 0;   // 1: a LIVE lane lets it be heard already, a little late, so MONITOR is silent
    uint8_t stop = 0;
    int8_t thresholdDb = -30;
    uint8_t bars = 2;
    uint8_t three = 0;   // MAKES. 1: the low, middle and high sounds of a take in bars go to a lane each
    uint32_t need = 0;   // frames those bars take at the song's tempo; 0: BARS is FREE or the song is stopped
};
constexpr int kRecStopChoices = 5;
// seconds below the threshold that end a take (0: off)
static const float kRecStops[kRecStopChoices] = {0.0f, 0.5f, 1.0f, 2.0f, 4.0f};
constexpr int kRecBarChoices = 5;
static const uint8_t kRecBars[kRecBarChoices] = {0, 1, 2, 4, 8};   // 0: FREE
enum RecState : uint8_t { REC_IDLE, REC_ARMED, REC_TAKING, REC_DONE };
struct RecStatus {
    uint8_t state = REC_IDLE;
    bool clipped = false;
    float peak = 0.0f;   // 0..1, since the last look. 1: as loud as a take holds
    uint32_t frames = 0, capacity = 0, rate = 44100;
    const int16_t* data = nullptr;
    uint8_t bars = 0;   // from a line to a line; 0: not in bars
    uint8_t took = 0, from = 0;   // a take of recLast in bars: how many it has, and the first of the `bars` that count
    int8_t lane = -1;   // the one the take is of; -1: LINE IN or FOLLY
    float gain = 0.0f;   // over 0: it has parts of more than one, heard with this and no lane's faders
    float whole = 1.0f;   // how loud 32767 is in `data`, `gain` apart. After recKeep: in the sample it became
    int playing = -1;   // the frame of a finished take that sounds now; -1 none
};

// The defaults: no recorder.
class Recorder {
   public:
    virtual ~Recorder() {}
    virtual bool recAvailable() { return false; }
    // on while the screen is open: the meter and the line input run
    virtual void recListen(const RecSettings& s, RecFrom from, bool on) {}
    // false: no memory, or not enough for `need`
    virtual bool recStart(const RecSettings& s, RecFrom from) { return false; }
    virtual Toast recNoRoom() { return kNoToast; }   // why recStart was refused (none: NO ROOM FOR TAKES)
    // What Folly heard (LINE IN, or the lane it listens to) before the press, as a finished take: is there any; make it
    // (false: no room for it); let these of its bars count
    virtual bool recHasLast(const RecSettings& s) { return false; }
    virtual bool recLast(const RecSettings& s) { return false; }
    virtual void recWindow(int from, int bars) {}
    virtual void recStop() {}   // waiting: gives up; taking: the take ends
    virtual void recStatus(RecStatus& out) {}
    // the take becomes a sample, on the card if there is one: its number, or -1
    virtual int recKeep(const char* song) { return -1; }
    virtual void recDiscard() {}
    // where a kept take is told apart (app/Spread.h). Null: it makes one lane
    virtual SpreadRoom* recSpread() { return nullptr; }
    // the last kept take: 0 on the card, -1 no card, else a card error
    virtual int recSaveError() { return 0; }
};

}   // namespace app

#endif
