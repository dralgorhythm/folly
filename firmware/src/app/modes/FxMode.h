#ifndef __APP_MODES_FXMODE_H
#define __APP_MODES_FXMODE_H

#include "app/modes/ModeController.h"

namespace app {

// FX (design 12.2, X10b): two faces on ◁ ▷, no tabs. DESK is the one to play: four knobs of the effect in send slot A, three of slot B's, PUNCH
// on the last. SLOTS is the list to set up: ▲ ▼ pick a row (SETUP: what the slots hold; SEND A, SEND B, the lane's INSERT, DUCK, the MIX's
// PUNCH and WIDTH, COMP) and the knobs are that row's. OK on the desk opens the row of the knob last turned; OK on SLOTS goes back to the desk;
// SHIFT + OK there switches the row's effect off for the Ground on show. A step's lock opens
// on the desk, and every knob locks that the registry lets (app/ParamIds.h kFxLocks). The FX key itself is Ui's: a tap opens the page, held
// with a lane key it THROWS (Ui::layerDown).
class FxMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    // (+ 1 is MixerMode's MixComp, bound beside FxParam). LaneColour: value `arg` of the selected lane's COLOUR (engines/ColourParams.h), or of its open step lock
    enum Tag : int16_t { FxParam = B::Mode, LaneColour = B::Mode + 2 };
    enum Face : uint8_t { DESK, SLOTS };
    enum Row : uint8_t { ROW_SETUP, ROW_SEND_A, ROW_SEND_B, ROW_INSERT, ROW_DUCK, ROW_MIX, ROW_COMP, ROWS };
    static constexpr int kKnobs = 8;   // count-ok: the panel's eight knobs
    // A knob names one effect value: its FxView and index, packed into Bind::arg (view * kArgStride + index; the largest, 7 * 16 + 9, fits a byte)
    static constexpr int kArgStride = 16;   // count-ok: past the largest value index (kFxValues - 1)
    static constexpr int pack(int view, int i) { return view * kArgStride + i; }
    static int viewOf(int arg) { return arg / kArgStride; }
    static int indexOf(int arg) { return arg % kArgStride; }

    explicit FxMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool gap(const Bind& b, float& g) const override;
    float bar(const Bind& b) const override;
    bool key(Key k) override;

    int face() const { return face_; }
    void setFace(int f);
    int row() const { return row_; }
    int laneColour(int param) const;   // LaneColour's value now: the step's lock, else the lane's own
    int lockKey(int arg) const;   // the knob's key in the Ground's lock pool (-1: it does not lock)
    bool anyDuck() const;
    bool stepsBring(int key) const;   // a step of the Ground on show holds this lock
    int shown(int arg) const;        // FxParam `arg`'s value now: the step's lock, else the song's
    void put(int arg, int v);        // ... written there, for a knob that turns two of them at once
    void switchOff(int fx, const char* name);   // that effect (FxOff) off while the Ground on show plays, or on again
    static const char* rowName(int row);
    // The knobs of a SLOTS row, packed as above (-1: an empty knob, e.g. MODEL while the slot holds the chorus). Returns how many.
    static int rowKnobs(const Project& pj, int row, int out[kKnobs]);
    static int rowOff(const Project& pj, int row);   // the effect the row can switch off for a Ground (FxOff), -1: none
    static int deskKnobs(const Project& pj, int out[kKnobs]);
    void entered();   // the FX key from another mode: a step's lock opens on the desk; the toast names the face

   private:
    int partOf(int view) const;   // the amp's row is the lane's (a step's lock: its lane's), every other view is shared
    void lockTo(int key, int v);  // the open step's own value for a knob
    void reset();
    void stepsKeep(int arg);      // says so when the Ground's steps hold the value just turned
    void announce();

    Panel& p_;
    uint8_t face_ = DESK, row_ = ROW_SEND_A, lastRow_ = ROW_SEND_A;
};

}  // namespace app

#endif
