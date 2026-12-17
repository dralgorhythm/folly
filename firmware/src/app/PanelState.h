#ifndef __APP_PANELSTATE_H
#define __APP_PANELSTATE_H

#include <stdint.h>

#include "app/Params.h"   // PG_OSC1 (the sound page the panel opens on)

// The shared mutable state of the panel: which mode and page are on screen, the selected lane and part, the step cursor and page, SHIFT, the open step
// lock and the held layer key. Before this it was ~a dozen raw fields of app::Ui that every mode (a friend) read and wrote directly; now it is one value
// the panel hands each mode by reference, with typed transitions (openLock/moveLock/closeLock, Hold::start/off) in place of the scattered field writes so
// the lock/hold state machine has one owner (GitHub issue #33). It holds no pointers and no behaviour of its own: the Project, the Transport and the
// collaborators live on app::Panel around it.
namespace app {

enum class Mode : uint8_t { Play, Step, Sound, Mixer, Browse, ProjectM, Song, Fx, Save, Record };

enum class Key : uint8_t {
    Stop, Play, Rec, Up, Add, Down, Left, Ok, Right, Copy, Clear, Paste, Mute, Fill, StepK,   // left keypad
    File, PartK, Mixer, Osc1, Osc2, Sub, Flt1, Flt2, Grit, Amp, ModK, Glob, Lane, Info, SongK, Shift,   // right keypad
    Spare, Count
};

constexpr int kNoSlot = -128;   // Panel::loadedSlot_: what is in memory was not loaded from anywhere

struct PanelState {
    Mode mode = Mode::Play;
    int page = PG_OSC1;
    Mode backMode = Mode::Play;
    int backPage = PG_OSC1;
    int sel = 0, part = 0, stepPage = 0, cursor = 0;
    bool shift = false;

    // the open step lock (p-locks): the step at [lockPat][lockLane].st[lockIdx], edited while open
    bool lockOn = false, lockEdited = false;
    int lockPat = 0, lockLane = 0, lockIdx = 0;

    // the held layer key: the step it was pressed on is selected at once, a turn edits THAT step, a release taps it or opens its lock
    struct Hold {
        bool on = false;
        int i = 0, idx = 0;
        bool latch = false, edited = false, lng = false;
        uint32_t at = 0;
        bool tracker = false;   // on the tracker `i` is a lane, and it holds one cell
        void start(int key, int step, uint32_t now, bool tr = false) { *this = Hold{}; on = true; i = key; idx = step; at = now; tracker = tr; }
        void off() { on = false; }
    } held;

    // ---- typed transitions for the lock (one owner, no raw field writes scattered across Ui and the modes)
    void openLock(int pat, int lane, int idx) { lockOn = true; lockPat = pat; lockLane = lane; lockIdx = idx; lockEdited = false; }
    void moveLock(int pat, int lane, int idx) { lockPat = pat; lockLane = lane; lockIdx = idx; }   // a tap moves the open lock to another step
    void closeLock() { lockOn = false; }
    bool lockedHere(int pat) const { return lockOn && lockPat == pat; }   // a lock open on the pattern now playing / on screen
};

}  // namespace app

#endif
