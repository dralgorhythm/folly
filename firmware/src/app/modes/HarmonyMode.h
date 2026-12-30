#ifndef __APP_MODES_HARMONYMODE_H
#define __APP_MODES_HARMONYMODE_H

#include "app/Finds.h"
#include "app/Knock.h"
#include "app/modes/ModeController.h"

namespace app {

// One chord of a Ground's progression as the jetty shows it: the notes a CHORD lane on the key note plays, led as
// Harmony::chordVoicing leads them.
struct ChordLook {
    int8_t note[kMaxChordNotes];   // semitones over the key note, rising
    int8_t iv[kMaxChordNotes];   // from its root up, before voicing
    uint8_t n;
    int8_t root, bass;   // as note
    uint8_t scale, degree;
    bool borrow;
    uint8_t turn;
    int16_t at, steps;   // from the progression's start; its length
    int8_t push;   // steps its change lands before `at`
};
// out: cap::kChordSlots. Returns the progression's length
int chordLooks(const Project& pj, const Progression& pg, ChordLook* out);
void chordTitle(const Project& pj, const ChordLook& c, Str<12>& roman, Str<16>& name);   // "VIm7", "Fmaj7/A"

// HARMONY, the jetty: every chord of the Ground is a boat, and you stand at one. Past the last is the NEXT berth, where
// a lane key ties up one more (app/Ui.cpp chordKey). The knobs are the chord you stand at; with the knob key held, the
// whole Ground's.
class HarmonyMode final : public ModeController {
   public:
    enum Face : uint8_t {
        HARMONY,
        KNOCK,   // no key opens it: the first start does (app/UiKnock.cpp)
        FINDS,
        CREDITS,
        CABLES,   // the sockets, and what each lane hears and sends (ProjectMode)
        LANES,
        TAUGHT
    };   // app/Learned.h
    enum Tag : int16_t { Advance = B::Mode, Chord, Stack, Bars, Push, Bass, Voicing, Spread, Octave, Turnaround };

    explicit HarmonyMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int first() const { return wired() ? (int)CABLES : face_ >= FINDS ? (int)FINDS : (int)face_; }
    int face() const { return face_ - first(); }
    int spot() const { return face_; }
    bool wired() const { return face_ >= CABLES; }
    void open(int spot);
    void setFace(int f) { open(f + first()); }
    // a boat, or the progression's length for the NEXT berth
    int cursor() const;
    int slot() const;   // the chord the knobs turn
    bool atNext() const;   // you stand at the NEXT berth, past the last chord: no chord there for a knob to turn
    bool upper() const { return upper_; }
    void level(bool on) { upper_ = on; }   // Ui::openLevel redraws
    void jump(int boat);
    // at the cursor, which steps on; at NEXT it adds one. The slot written, -1: no room
    int writeSlot(int degree, bool borrow = false);
    // the row was changed here: the boat that sounds shows it, unlit till it sounds (Ui::keysTick)
    bool takeEdit() {
        const bool e = edit_;
        edit_ = false;
        return e;
    }
    bool takeHear() {
        const bool h = hear_;
        hear_ = false;
        return h;
    }

   private:
    Panel& p_;
    void to(int at);
    uint8_t face_ = HARMONY, at_ = 0, ground_ = 0;   // ground_: the one at_ was set on
    bool upper_ = false, hear_ = false, edit_ = false, held_ = false;
    ChordSlot heldSlot_{};
    ChordOwn heldOwn_{};
};

}   // namespace app

#endif
