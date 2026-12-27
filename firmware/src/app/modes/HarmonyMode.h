#ifndef __APP_MODES_HARMONYMODE_H
#define __APP_MODES_HARMONYMODE_H

#include "app/Finds.h"
#include "app/Knock.h"
#include "app/modes/ModeController.h"

namespace app {

// One chord of a Ground's progression as the jetty shows it and its knobs name it (#1923): the notes a CHORD lane on the key note plays in it, led from
// the chord before as Harmony::chordVoicing leads them (from the first chord, in root position), and where it lies along the line.
struct ChordLook {
    int8_t note[kMaxChordNotes];   // semitones over the key note, rising
    int8_t iv[kMaxChordNotes];     // the chord from its root up, before it is voiced
    uint8_t n;
    int8_t root, bass;             // semitones over the key note (the bass at its nearest place to the root)
    uint8_t scale, degree;
    bool borrow;
    uint8_t turn;                  // the inversion it ended in: 0 root position
    int16_t at, steps;             // steps from the progression's start, and its length
    int8_t push;                   // steps its change lands before `at`
};
int chordLooks(const Project& pj, const Progression& pg, ChordLook* out);   // out: cap::kChordSlots. Returns the progression's length
void chordTitle(const Project& pj, const ChordLook& c, Str<12>& roman, Str<16>& name);   // "VIm7", "Fmaj7/A"

// HARMONY, the jetty (#1923): face one of the INFO key, the evening is face two, FINDS (FindsMode) face three, CREDITS (CreditsMode) after it; the MIDI pages (ProjectMode) stand behind nine dots. Every chord of the Ground is a boat
// tied up along a jetty, and you stand at one: ◁ ▷ walk and stop at the ends (nine dots + an arrow: INFO's other faces), the lane keys write the
// chord there (app/Ui.cpp chordKey). Held with OK, C holds the chord, P ties it up after where you stand, the small ring unties the one there. OK borrows it from the parallel scale, SHIFT + OK is the Ground's TURNAROUND. Past the
// last boat is the NEXT berth: a lane key there ties up one more. The knobs are the chord you stand at: CHORD STACK BARS PUSH, then BASS VOICING SPREAD
// OCTAVE. With the knob key held (a tap leaves it so) they are a level up: KEY, the Ground's own STACK and RATE, ADVANCE, then SCALE WANDER SPREAD TURNAROUND.
// gfx/pages/Info.cpp draws it.
class HarmonyMode final : public ModeController {
   public:
    enum Face : uint8_t { HARMONY,
        KNOCK,   // the evening shore (app/UiKnock.cpp)
        FINDS,
        CREDITS,   // whose work this is (CreditsMode)
        FACES,
        CABLES = FACES,   // behind nine dots: how the sockets are used, and what each lane hears and sends (ProjectMode)
        LANES,
        TAUGHT };         // the controllers that have learned a knob (app/Learned.h)
    enum Tag : int16_t { Advance = B::Mode, Chord, Stack, Bars, Push, Bass, Voicing, Spread, Octave, Turnaround };

    explicit HarmonyMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;   // count-ok: ModeController's eight knobs
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    int face() const { return face_ - (wired() ? FACES : 0); }   // counted from its half's first
    int spot() const { return face_; }
    bool wired() const { return face_ >= FACES; }   // the half behind nine dots
    void open(int spot);
    void setFace(int f) { open(f + (wired() ? FACES : 0)); }
    int cursor() const;   // where you stand: a boat, or the progression's length for the NEXT berth. On another Ground than the one it was moved on: the first
    int slot() const;     // the chord the knobs turn: the boat you stand at, the last one from the NEXT berth
    bool upper() const { return upper_; }   // the knobs are a level up
    void level(bool on) { upper_ = on; }   // (Ui::openLevel redraws)
    void jump(int boat);
    int writeSlot(int degree, bool borrow = false);   // a lane key: the chord where you stand is `degree`, and you step on; at NEXT one more is tied up. The slot written, -1: no berth left
    bool takeEdit() { const bool e = edit_; edit_ = false; return e; }   // the row was changed here: the boat that sounds shows what it holds now, unlit till it sounds (Ui::keysTick)
    bool takeHear() { const bool h = hear_; hear_ = false; return h; }   // a knob changed the chord: it is heard (Ui::keysTick)

   private:
    Panel& p_;
    void to(int at);
    uint8_t face_ = HARMONY, at_ = 0, ground_ = 0;   // ground_: the Ground at_ was set on
    bool upper_ = false, hear_ = false, edit_ = false, held_ = false;
    ChordSlot heldSlot_{};   // C's chord, for P on any Ground of any song
    ChordOwn heldOwn_{};
};

}  // namespace app

#endif
