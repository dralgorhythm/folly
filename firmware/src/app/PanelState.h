#ifndef __APP_PANELSTATE_H
#define __APP_PANELSTATE_H

#include <stdint.h>

#include "app/KeyFeel.h"
#include "app/Params.h"

// The panel state the modes share: the page on screen, the selected lane, the cursor, SHIFT, the open lock, the held
// layer key. Change the lock and the hold only through their transitions (openLock, moveLock, closeLock, Hold::start,
// off).
namespace app {

// A page is one row: its Mode (append-only: the web state names modes by number), the name in the pill, its Place on
// the panel map (app/modes/Views.h; Count: no key opens it), its controller (a member of Ui; second faces and a sound
// page's Place are chosen in Ui::controller and Ui::place), its drawing (gfx/pages) and its accent.
#define FOLLY_MODES(X) \
    X(Play, "PLAY", Home, playMode_, drawPlay, 0x5cb8b0) \
    X(Step, "STEPS", Step, stepMode_, drawStepMode, 0xf0b89c) \
    X(Sound, "SOUND", Excite, soundMode_, drawSound, \
      0x5cb8b0) /* its accent is its sound page's (Screen.cpp accent()) */ \
    X(Mixer, "MIX", Mix, mixerMode_, drawMixer, 0xf4c868) \
    X(Browse, "SOUNDS", File, browseMode_, drawBrowse, 0xd08a50) \
    X(ProjectM, "PROJECTS", Memory, projectMode_, drawProject, 0xd8ccb8) \
    X(Song, "DECK", Deck, tableMode_, drawDeck, 0xa8c4c8) /* the hand and its table; and the song */ \
    X(Fx, "FX", Fx, slotPages_, drawSlots, 0xa894d0) \
    X(Save, "SAVE", Count, saveMode_, drawSave, 0xd08a50) \
    X(Record, "REC", Rec, recordMode_, drawRecord, 0xd4604e) \
    X(Info, "INFO", Info, harmonyMode_, drawInfo, 0xd8ccb8) /* HARMONY, FINDS, MIDI */ \
    X(World, "WORLD", World, worldMode_, drawWorld, \
      0xf0c060) /* the scene is views::kWorld's (drawScreen); this draws what sits on it */ \
    X(Movers, "MOD", Movers, moversMode_, drawMovers, 0x9cc67b) \
    X(Notes, "NOTES", Notes, stepMode_, drawStepMode, 0xe8c07a) /* STEPS: when the lane plays; NOTES: which notes */

#define X(mode, name, place, controller, draw, accent) mode,
enum class Mode : uint8_t { FOLLY_MODES(X) Count };
#undef X
static_assert((int)Mode::Play == 0 && (int)Mode::Song == 6 && (int)Mode::Save == 8 && (int)Mode::Notes == 13,
              "a Mode's number is in saved web states: append only");

// Whose the ten lane keys are: the lanes', until a held key borrows them or nine dots with one of four keys turns them
// (Ui::keysAre). Doors: the things of the World on show (worlds/World.h HANDS)
enum class KeysAre : uint8_t { Lanes, Steps, Notes, Chords, Doors };

enum class Key : uint8_t {
    Stop,
    Play,
    Rec,
    Up,
    Add,
    Down,
    Left,
    Ok,
    Right,
    Copy,
    Clear,
    Paste,
    Mute,
    Fill,
    StepK,   // left keypad
    File,
    PartK,
    Mixer,
    Osc1,
    Osc2,
    Sub,
    Flt1,
    Flt2,
    Grit,
    Amp,
    ModK,
    Glob,
    Lane,
    Info,
    SongK,
    Shift,   // right keypad
    Spare,
    Count
};
static_assert((int)Key::Count <= 32, "a bit a key (PlayKeys::plain)");

// The two keypads, three keys a row from the top, the last alone in the corner. The place in the list is also the key's
// bit on the keypad's chip.
constexpr int kKeysABlock = 16;
inline constexpr Key kLeftKeys[kKeysABlock] = {Key::Stop, Key::Play, Key::Rec,   Key::Add,  Key::Up,   Key::Clear,
                                               Key::Left, Key::Ok,   Key::Right, Key::Copy, Key::Down, Key::Paste,
                                               Key::Mute, Key::Fill, Key::StepK, Key::Spare};
inline constexpr Key kRightKeys[kKeysABlock] = {Key::File, Key::PartK, Key::Glob,  Key::Osc1, Key::Osc2, Key::Sub,
                                                Key::Flt1, Key::Flt2,  Key::Grit,  Key::Amp,  Key::ModK, Key::Mixer,
                                                Key::Lane, Key::Info,  Key::SongK, Key::Shift};

#if DBOY_BOARD_SESSION   // for a card's log (board/PassLog.h): the last Key pressed, or 100 + the knob
inline int gLastControl = -1;
#endif

constexpr int kNoSlot = -128;   // Beside::slot (app/Undo.h): not loaded from anywhere

struct PanelState {
    Mode mode = Mode::Play;
    int page = PG_OSC1;
    Mode backMode = Mode::Play;
    int backPage = PG_OSC1;
    int sel = 0, stepPage = 0, cursor = 0;   // sel: the selected lane, whose sound every sound page edits
    bool shift = false;
    bool knobKey = false;   // the knobs behind are on show: held, or tapped (Ui::knobKeyUp)

    // the open step lock
    bool lockOn = false, lockEdited = false;
    int lockPat = 0, lockLane = 0, lockIdx = 0;

    // the held layer key: its step is selected at once, a turn edits that step, a release taps it or opens its lock
    struct Hold {
        bool on = false;
        int i = 0, idx = 0;
        bool latch = false, edited = false, lng = false;
        uint32_t at = 0;
        // the key wrote a note there: let go, the cursor stays on it and the next key writes past it (Wrote)
        bool note = false;
        uint8_t steps = 1;   // how many steps the arrows made it, while held
        void start(int key, int step, uint32_t now) {
            *this = Hold{};
            on = true;
            i = key;
            idx = step;
            at = now;
        }
        void off() { on = false; }
        void markEdited() { edited = true; }   // the release must not tap it
        void markLong() { lng = true; }   // held past the long-press time
    } held;

    // The note a key of a KEY or CHORD lane wrote last, stopped. While the cursor is on it the knobs are its own.
    struct Wrote {
        int lane = -1, pat = 0, idx = 0, steps = 1;
        bool is(int l, int p, int cursor) const { return lane == l && pat == p && idx == cursor; }
    } wrote;

    // ---- the subsets of modes. They differ on purpose.
    // The lock stays open on these, so it survives hopping between the step pages and SOUND, FX to set its locks; any
    // other mode closes it.
    static bool modeHoldsLock(Mode m) { return modeIsHouse(m) || modeLocksOnPages(m); }
    // The two pages of a lane's steps (app/modes/StepMode.h). Not in modeLocksOnPages: they edit the step itself, and
    // there the lane keys are steps.
    static bool modeIsHouse(Mode m) { return m == Mode::Step || m == Mode::Notes; }
    // With NOTES, the pages of one lane: its notes come along from one to the next (app/PlayKeys.h).
    static bool modeHasKeys(Mode m) {
        return m == Mode::Sound || m == Mode::Movers || m == Mode::Fx || m == Mode::Browse;
    }
    // The open lock is edited through the page's knobs, and the lane keys pick the locked step.
    static bool modeLocksOnPages(Mode m) { return m == Mode::Sound || m == Mode::Fx || m == Mode::Mixer; }

    // ---- the lock
    void openLock(int pat, int lane, int idx) {
        lockOn = true;
        lockPat = pat;
        lockLane = lane;
        lockIdx = idx;
        lockEdited = false;
    }
    void moveLock(int pat, int lane, int idx) {
        lockPat = pat;
        lockLane = lane;
        lockIdx = idx;
    }
    void closeLock() { lockOn = false; }
    void markLockEdited() { lockEdited = true; }

    // ---- the mode and its BACK target
    // pg < 0 keeps the page. BACK goes to where it came from, except within SOUND (one place) and on PLAY (nothing
    // behind it).
    void enterMode(Mode m, int pg) {
        if (!modeHoldsLock(m)) closeLock();
        const bool same = m == mode && (pg < 0 || pg == page);
        if (!same && !(mode == Mode::Sound && m == Mode::Sound)) {
            backMode = mode;
            backPage = page;
        }
        if (m == Mode::Play) {
            backMode = Mode::Play;
            backPage = page;
        }
        mode = m;
        if (pg >= 0) page = pg;
    }
    Mode backTarget(int& pg) const {
        if (backMode != mode) {
            pg = backPage;
            return backMode;
        }
        pg = page;
        return Mode::Play;
    }
    void goBack(Mode m, int pg) {
        if (!modeHoldsLock(m)) closeLock();
        mode = m;
        page = pg;
        backMode = Mode::Play;
        backPage = page;
    }
    bool lockedHere(int pat) const { return lockOn && lockPat == pat; }
};

}   // namespace app

#endif
