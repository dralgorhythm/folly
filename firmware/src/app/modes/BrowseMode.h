#ifndef __APP_MODES_BROWSEMODE_H
#define __APP_MODES_BROWSEMODE_H

#include <bitset>

#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/NearField.h"
#include "app/PanelState.h"
#include "app/Picker.h"
#include "app/Roles.h"
#include "app/modes/ModeController.h"

namespace app {

// SOUNDS: presets (a synth lane) or samples (a sampler lane), or a stop of the ENGINE knob left of ALL: ALTERNATES, then KITS.
// ALTERNATES: the project's kit's sounds for the lane's role, held ready in RAM (app/HotSet.h). OK puts one on the lane on the bar (SHIFT + OK: now); the lane
// keeps its MIDI, mute and PAN.
// KITS: the factory's, then the card's; OK swaps every lane's sound and the effects (app/KitSwap.h). With a card's bank the last row, KEEP AS KIT, writes the
// song's sounds and effects to the card. The small ring twice deletes a kit the player kept; UNDO straight after puts it back.
struct KitPlace { int group = 0, at = 0, of = 0; };   // `at` from 1, in the group

// TYPE, with the knob key held, is the lane's engine. Once the knob rests the lane starts there on a plain sound for its role (Panel::startOf), keeping its
// notes, COLOUR, movers and effects. While the page stays on the lane, the engine it came with gives back its own sound and the steps' locks that went
// with it. The whole choice is one UNDO.
class BrowseMode final : public ModeController {
   public:
    // past the shared tags (Binding.h)
    enum Tag : int16_t { Bank = B::Mode, Category, BrowseLane, Instrument, Scroll, Scroll3, BrowseOk, BrowsePreview, Bright, Length, LaneRole };

    static constexpr uint32_t kAskMs = 4000;   // how long a second press still answers the first one's question
    explicit BrowseMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool naming() const { return kits_ && keepRow(idx_); }
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == Scroll || b.id == Scroll3; }
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;
    static Bind type() { return Bind::of(Instrument, 0); }
    void typeCell(Cell& c) const;
    bool typeTurn(int way);

    int cat() const { return cat_; }      // a synth lane's ROLE (0 ALL) or the sample folder
    int role() const { return smp_ ? (srole_ <= 0 ? 0 : (int)soundRoleAt(srole_ - 1)) : cat_ <= 0 ? 0 : (int)soundRoleAt(cat_ - 1); }
    int idx() const { return idx_; }
    bool kits() const { return kits_; }
    bool alts() const { return alts_; }
    int altRole() const;                  // 0: none
    const HotSound* alt(int row) const;
    int altOn() const { return altOn_; }  // -1: none since they were shown
    const char* kitName(int row) const;
    KitPlace kitPlace(int row) const { return placeIn(kitAt(row)); }
    int kitAt(int row) const;             // by number: the factory's, then the bank's, then the KEEP row; -1: none
    bool keepRow(int row) const;          // the last row, with a card's bank
    bool kitOwn(int row) const;           // a kit the player kept
    bool kitIsOn(int row) const { return kitOn_ >= 0 && kitAt(row) == kitOn_; }
    int kitOn() const { return kitOn_ < 0 ? -1 : rowOf(kitOn_); }  // -1: none since KITS was shown
    void kitCalledOff();                  // UNDO took that swap back before it landed
    bool kitWaiting() const;
    void emptyLine(Text& why, Text& todo) const;   // why, and the knob that helps
    void show(int id);                    // the cursor on this preset (ENGINE and ROLE at ALL when they would hide it)
    int count() const;
    int item(int row) const;              // -1: none
    bool sounds() const;                  // the list is synth sounds, which BRIGHT and LENGTH walk
    template <class F>
    void eachSound(F f) const {
        const SampleRows& r = rows();
        for (int row = 0; row < r.count(); ++row) f(row, presetRowAt(r.at(row)));
    }
    static constexpr int kHeard = 5;
    int heard(int k) const { return k < heardN_ ? heard_[k] : -1; }   // the preset ids tried since SOUNDS opened, the newest first; -1: none
    uint32_t heardAt() const { return heardAt_; }
    void hears(int id, uint32_t now);
    const NearField& field() const;       // by BRIGHT and LENGTH; empty when not sounds()
    int catCount() const;
    const char* catName(int c) const;
    void open(bool kits = false);                          // FILE: where the sample knobs are, the folder of the lane's sample, on that sample
    void fix();

   private:
    struct Passed {};                     // what TYPE passes on the way has nothing to keep
    struct Own { Sound sound; struct { uint8_t root, gate; } head[cap::kGrounds]; };   // a lane as the player had it
    static void engineOf(Sound& s, const Sound& from);   // all but COLOUR, movers, effects, and the lane's own mute and MIDI
    bool typeHere() const;
    void choosing();                      // each pass, before every input: what TYPE is at lands once the hand rests, and a choice ends where its lane is left
    uint32_t typeStamp() const;           // moves with another song or kit
    static UnitId typeAt(int at) { return at <= 0 ? core::unit::Sampler : presetEngineAt(at - 1); }
    static int typeOf(UnitId engine);     // -1: no sound, or one this build lacks
    int typeNow() const;
    void catMove(int dir);
    void move(int dir);
    void preview();
    void load();
    void loadKit();
    void keepKit();
    void clearKit();
    bool kitBack();                       // false: nothing of the kind to undo
    void keepNamed();
    void loadAlt();
    void setBank(int to);                 // -2 KITS, -1 ALTERNATES, 0 ALL, then each engine (or role)
    int factoryKits() const;
    int allKits() const;
    int groupOf(int kit) const;
    int kitsIn(int group) const;
    int firstOf(int group) const;         // the row of its first kit
    KitPlace placeIn(int kit) const;
    int rowOf(int kit) const;
    void groupStep(int dir);
    const KitBank* bank() const;
    UnitId engineFilter() const;          // kNoUnit: ALL
    bool any(int cat) const;
    const SampleRows& rows() const;       // by place: presets (Params.h) of this ENGINE and ROLE, or samples of this folder and ROLE
    int sampleRow(int i) const;           // 0: not in it

    Panel& p_;
    int16_t heard_[kHeard] = {};
    uint8_t heardN_ = 0;
    uint32_t heardAt_ = 0;
    mutable NearField field_;             // kept, so it holds still while the page is open
    mutable int fieldOf_[3] = {-1, -1, -1};   // the ENGINE, ROLE and presets field_ is of
    mutable SampleRows rows_;             // kept: a picture asks for a row hundreds of times
    mutable int rowsOf_[4] = {-1, -1, -1, -1};    // a sampler lane's or not, the category, the ENGINE or ROLE beside it, which samples or presets there are
    mutable std::bitset<kMaxSampleCats> rowsCats_;   // those with something in them (a synth lane's 0: a sound of no role, in ALL alone)
    Picker<Passed, 15> type_;             // the engines, with room (tests/app/test_app.cpp holds it)
    Own own_{};                           // while away_: the lane's own sound
    int16_t ownLoaded_ = -1;
    bool away_ = false;
    uint32_t left_ = 0;                   // crc of the knobs as rest() left them: turned since, they are the player's, and the way back is to them
    int lost_ = 0;                        // the steps' locks that wait with it
    int8_t typeLane_ = -1, lane_ = -1;    // lane_: whose shelf it is
    Mode typeOn_ = Mode::Browse;          // each page's choice is its own
    UnitId typeIs_ = core::kNoUnit;       // what the choice left on the lane: something else is UNDO's
    uint32_t typeIn_ = 0;
    bool smp_ = false;
    int cat_ = 0, idx_ = 0;
    int eng_ = 0;                         // 0 ALL, then presetEngineAt(eng_ - 1)
    int asked_ = 0;                       // cat_ stands at ALL where the first knob's stop has nothing in this one
    int srole_ = 0;                       // 0 ALL, then soundRoleAt(srole_ - 1)
    bool kits_ = false;
    int kitOn_ = -1, kitWas_ = -1;
    bool alts_ = false;
    int altOn_ = -1, altWas_ = -1;
    char keepName_[sizeof(Kit::name)] = "";
    uint8_t keepCur_ = 0;
    int ask_ = -1;                        // the row a second press replaces or deletes, until askUntil_
    uint32_t askUntil_ = 0;
    bool hasGone_ = false;                // nothing undoable done since (goneAt_, goneIn_): UNDO puts gone_ back
    int goneAt_ = 0;
    uint32_t goneIn_ = 0;
    Kit gone_{};
    Kit kit_{};                           // the swap copies it again
};

}  // namespace app

#endif
