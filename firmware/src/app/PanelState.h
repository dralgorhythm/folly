#ifndef __APP_PANELSTATE_H
#define __APP_PANELSTATE_H

#include <stdint.h>

#include "app/KeyFeel.h"
#include "app/Params.h"   // PG_OSC1 (the sound page the panel opens on)

// The shared mutable state of the panel: which mode and page are on screen, the selected lane, the step cursor and page, SHIFT, the open step
// lock and the held layer key. Before this it was ~a dozen raw fields of app::Ui that every mode (a friend) read and wrote directly; now it is one value
// the panel hands each mode by reference, with typed transitions (openLock/moveLock/closeLock, Hold::start/off) in place of the scattered field writes so
// the lock/hold state machine has one owner (GitHub issue #33). It holds no pointers and no behaviour of its own: the Project, the Transport and the
// collaborators live on app::Panel around it.
namespace app {

// Song: unreachable since the L11 cut (no SONG key); the value stays so the web state's mode numbers hold until X07 renumbers them
// A page is one row here: its Mode (this order is the enum's and is append-only: the web state names modes by number), the name in the pill,
// its Place on the panel map (app/modes/Views.h; Count: no key opens it), its controller (a member of Ui; INFO's and DECK's second faces
// and a sound page's Place are chosen in Ui::controller and Ui::place), its drawing (gfx/pages, called from gfx/Screen.cpp) and its accent.
// A new page: one row, its controller as a Ui member and its draw function.
#define FOLLY_MODES(X)                                           \
    X(Play, "PLAY", Home, playMode_, drawPlay, 0x5cb8b0)         \
    X(Step, "STEPS", Step, stepMode_, drawStepMode, 0xf0b89c)    \
    X(Sound, "SOUND", Excite, soundMode_, drawSound, 0x5cb8b0)   /* its accent is its sound page's (Screen.cpp accent()) */ \
    X(Mixer, "MIX", Mix, mixerMode_, drawMixer, 0xf4c868)        \
    X(Browse, "SOUNDS", File, browseMode_, drawBrowse, 0xd08a50) \
    X(ProjectM, "PROJECTS", Memory, projectMode_, drawProject, 0xd8ccb8) \
    X(Song, "DECK", Deck, tableMode_, drawDeck, 0xa8c4c8)        /* DECK: the hand and its table, then the song (design 13.1, 13.2; the old SONG mode's number) */ \
    X(Fx, "FX", Fx, slotPages_, drawSlots, 0xa894d0)             \
    X(Save, "SAVE", Count, saveMode_, drawSave, 0xd08a50)        \
    X(Record, "REC", Rec, recordMode_, drawRecord, 0xd4604e)     \
    X(Info, "INFO", Info, harmonyMode_, drawInfo, 0xd8ccb8)      /* INFO: HARMONY, then the list */ \
    X(World, "WORLD", World, worldMode_, drawWorld, 0xf0c060)    /* the scene itself is views::kWorld's (drawScreen); its row draws what sits on it */ \
    X(Movers, "MOD", Movers, moversMode_, drawMovers, 0x9cc67b) \
    X(Notes, "NOTES", Notes, stepMode_, drawStepMode, 0xe8c07a)  /* the same house: when the lane plays, then which notes */

#define X(mode, name, place, controller, draw, accent) mode,
enum class Mode : uint8_t { FOLLY_MODES(X) Count };
#undef X
static_assert((int)Mode::Play == 0 && (int)Mode::Song == 6 && (int)Mode::Save == 8 && (int)Mode::Notes == 13, "a Mode's number is in saved web states: append only");

enum class Key : uint8_t {
    Stop, Play, Rec, Up, Add, Down, Left, Ok, Right, Copy, Clear, Paste, Mute, Fill, StepK,   // left keypad
    File, PartK, Mixer, Osc1, Osc2, Sub, Flt1, Flt2, Grit, Amp, ModK, Glob, Lane, Info, SongK, Shift,   // right keypad
    Spare, Count
};
static_assert((int)Key::Count <= 32, "a bit a key (PlayKeys::plain)");

#if DBOY_BOARD_SESSION   // a card's log names what was pressed last before its longest pass (board/PassLog.h): a Key, or 100 and the knob
inline int gLastControl = -1;
#endif

constexpr int kNoSlot = -128;   // Beside::slot (app/Undo.h): what is in memory was not loaded from anywhere

struct PanelState {
    Mode mode = Mode::Play;
    int page = PG_OSC1;
    Mode backMode = Mode::Play;
    int backPage = PG_OSC1;
    int sel = 0, stepPage = 0, cursor = 0;   // sel: the selected lane, whose sound every sound page edits (there is no PART state)
    bool shift = false;
    bool knobKey = false;   // the knob key is held

    // the open step lock (p-locks): the step at [lockPat][lockLane].st[lockIdx], edited while open
    bool lockOn = false, lockEdited = false;
    int lockPat = 0, lockLane = 0, lockIdx = 0;

    // the held layer key: the step it was pressed on is selected at once, a turn edits THAT step, a release taps it or opens its lock
    struct Hold {
        bool on = false;
        int i = 0, idx = 0;
        bool latch = false, edited = false, lng = false;
        uint32_t at = 0;
        bool note = false;      // the key wrote a note there (a KEY or CHORD lane): let go, the cursor stays on it and the next key writes past it (Wrote)
        uint8_t steps = 1;      // how many steps the arrows made it, while held
        void start(int key, int step, uint32_t now) { *this = Hold{}; on = true; i = key; idx = step; at = now; }
        void off() { on = false; }
        void markEdited() { edited = true; }   // a turn while held edited the step: the release does not tap it
        void markLong() { lng = true; }        // held past the long-press time
    } held;

    // The note a key of a KEY or CHORD lane wrote last, stopped. While the cursor is on it the knobs are its own, and the next note goes past its end.
    struct Wrote {
        int lane = -1, pat = 0, idx = 0, steps = 1;
        bool is(int l, int p, int cursor) const { return lane == l && pat == p && idx == cursor; }
    } wrote;

    // ---- which modes carry the step lock (the lock owner answers, so there is one definition of the subset, not four open-coded `m == Sound || ...` lists)
    //
    // Two subsets that genuinely differ, not an accident to preserve:
    //  * modeHoldsLock  {Step, Sound, Fx, Mixer}: the lock stays open while on any of these and closes on a switch to any other (setMode/goBack). A lock opened by
    //    holding a step survives hopping between the STEP grid and the SOUND/FX pages to set its p-locks; dropping STEP would slam the lock shut on the way
    //    back to the grid.
    //  * modeLocksOnPages  {Sound, Fx, Mixer}: the subset whose open lock is *edited through the page's knobs* — a held step + a knob turn writes that step's
    //    lock, and layer keys 1-8 pick the locked cell instead of a lane. STEP carries a lock but edits it on its own step grid (a held turn edits the step
    //    itself, the layer keys page the grid), so STEP must stay out of this one or those grid gestures would misroute into lock editing.
    static bool modeHoldsLock(Mode m) { return modeIsHouse(m) || modeLocksOnPages(m); }
    //  * modeIsHouse       {Step, Notes}: STEPS and NOTES, the two pages of a lane's steps (app/modes/StepMode.h).
    static bool modeIsHouse(Mode m) { return m == Mode::Step || m == Mode::Notes; }
    //  * modePlaysLanes    {Play, Sound, Movers, Browse, Fx, Mixer}: HOME, MIX and the pages that shape a sound — a lane key plays the lane as it selects it. The
    //    others (the lists) select in silence, so no hit strays into the song; so does MIX while the song plays (Ui::pressLayer).
    static bool modePlaysLanes(Mode m) { return m == Mode::Play || m == Mode::Sound || m == Mode::Movers || m == Mode::Browse || m == Mode::Fx || m == Mode::Mixer; }
    //  * modeHasKeys       {Sound, Movers, Fx, Browse}: the pages of one lane, where KEYS plays it (app/PlayKeys.h). NOTES is a keyboard by itself.
    static bool modeHasKeys(Mode m) { return m == Mode::Sound || m == Mode::Movers || m == Mode::Fx || m == Mode::Browse; }
    static bool modeLocksOnPages(Mode m) { return m == Mode::Sound || m == Mode::Fx || m == Mode::Mixer; }

    // ---- typed transitions for the lock (one owner, no raw field writes scattered across Ui and the modes)
    void openLock(int pat, int lane, int idx) { lockOn = true; lockPat = pat; lockLane = lane; lockIdx = idx; lockEdited = false; }
    void moveLock(int pat, int lane, int idx) { lockPat = pat; lockLane = lane; lockIdx = idx; }   // a tap moves the open lock to another step
    void closeLock() { lockOn = false; }
    void markLockEdited() { lockEdited = true; }   // a knob wrote into the open lock

    // ---- typed transitions for the mode (and the BACK target it records)
    // Switch to m (page < 0 keeps the page). The BACK target becomes where it came from, except within SOUND (its pages are one place) and on PLAY
    // (the main screen has nothing behind it). A lock closes on a mode that does not carry it.
    void enterMode(Mode m, int pg) {
        if (!modeHoldsLock(m)) closeLock();
        const bool same = m == mode && (pg < 0 || pg == page);
        if (!same && !(mode == Mode::Sound && m == Mode::Sound)) { backMode = mode; backPage = page; }
        if (m == Mode::Play) { backMode = Mode::Play; backPage = page; }
        mode = m;
        if (pg >= 0) page = pg;
    }
    // Where BACK goes from here: the recorded target, or PLAY with the page kept.
    Mode backTarget(int& pg) const {
        if (backMode != mode) { pg = backPage; return backMode; }
        pg = page;
        return Mode::Play;
    }
    // Go to the BACK target; behind it is only PLAY.
    void goBack(Mode m, int pg) {
        if (!modeHoldsLock(m)) closeLock();
        mode = m;
        page = pg;
        backMode = Mode::Play;
        backPage = page;
    }
    bool lockedHere(int pat) const { return lockOn && lockPat == pat; }   // a lock open on the pattern now playing / on screen
};

}  // namespace app

#endif
