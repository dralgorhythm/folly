#ifndef __APP_MODES_BROWSEMODE_H
#define __APP_MODES_BROWSEMODE_H

#include <bitset>

#include "app/SongNames.h"
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/NearField.h"
#include "app/PanelState.h"
#include "app/Picker.h"
#include "app/Roles.h"
#include "app/modes/Dig.h"
#include "app/modes/ModeController.h"

namespace app {

// SOUNDS: presets (a synth lane) or samples (a sampler lane). Left of ALL on the ENGINE knob: YOURS, ALTERNATES, KITS,
// then FILES (app/modes/Dig.h).
// YOURS: every sound the player kept, a synth's or a sampler's, on any lane; it brings its engine along. The small ring
// twice deletes one, never its WAV; UNDO straight after puts it back.
// ALTERNATES: the project's kit's sounds for the lane's role, held in RAM (app/HotSet.h); OK puts one on the lane on
// the bar. KITS: the factory's, then the card's; OK swaps every lane's sound and the effects (app/KitSwap.h). The last
// row, KEEP AS KIT, writes the song's to the card. The small ring twice deletes a kept kit; UNDO straight after puts it
// back.
struct KitPlace {
    int group = 0, at = 0, of = 0;
};   // `at` from 1, in the group

// VARY, with the knob key, behind LENGTH: the preset on trial, else the lane's own sound, further from home as it turns
// (app/Vary.h). On trial like any sound here: three bars keeps it. At 0 it is home, and the next turn goes another way.
// TYPE, with the knob key held, is the lane's engine. Once the knob rests the lane starts on a plain sound for its role
// (Panel::startOf), keeping its notes, COLOUR, movers and effects. While the page stays on the lane, its first engine
// gives back its own sound and the steps' locks. The whole choice is one UNDO.
class BrowseMode final : public ModeController {
   public:
    // past the shared tags (Binding.h)
    enum Tag : int16_t {
        Bank = B::Mode,
        Category,
        BrowseLane,
        Instrument,
        Scroll,
        Scroll3,
        BrowseOk,
        BrowsePreview,
        Bright,
        Length,
        LaneRole,
        Vary,
        FileFolder,   // FILES' knobs, in Dig::Knob's order
        FileLetter,
        FileScroll,
        FileScroll3,
        FileOk,
        FileRoom,
        FileChar
    };

    static constexpr uint32_t kAskMs = 4000;   // a second press answers within this
    explicit BrowseMode(Panel& p) : dig_(p), p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool toKeep();   // to KITS' last row, with a name; false: not on KITS, or no card
    bool naming() const { return kits_ && keepRow(idx_); }
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override {
        return b.id == Scroll || b.id == Scroll3 || b.id == FileScroll || b.id == FileScroll3;
    }
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;
    static Bind type() { return Bind::of(Instrument, 0); }
    void typeCell(Cell& c) const;
    bool typeTurn(int way);

    int cat() const { return cat_; }   // a synth lane's ROLE (0 ALL) or the sample folder
    int role() const {
        return smp_ ? (srole_ <= 0 ? 0 : (int)soundRoleAt(srole_ - 1)) : cat_ <= 0 ? 0 : (int)soundRoleAt(cat_ - 1);
    }
    int idx() const { return files_ ? dig_.row() : idx_; }
    bool kits() const { return kits_; }
    bool alts() const { return alts_; }
    bool files() const { return files_; }
    bool yours() const { return yours_; }
    bool ofSamples() const;   // its rows are the library's
    int shownSample();   // Panel::shownSample
    bool onTried() const { return files_ ? dig_.stands() : !kits_ && !alts_ && spot() == triedAt_; }   // Panel::onTried
    const Dig& dig() const { return dig_; }
    int altRole() const;   // 0: none
    const HotSound* alt(int row) const;
    int altOn() const { return altOn_; }   // -1: none
    const char* kitName(int row) const;
    KitPlace kitPlace(int row) const { return placeIn(kitAt(row)); }
    int kitAt(int row) const;   // the factory's, then the bank's, then the KEEP row; -1: none
    bool keepRow(int row) const;   // the last row, with a card's bank
    bool kitOwn(int row) const;   // kept by the player
    bool kitIsOn(int row) const { return kitOn_ >= 0 && kitAt(row) == kitOn_; }
    int varied() const { return vary_; }   // of kVaryFull; 0: the sound is as it was
    // The lane plays what it doesn't have, or is about to: three bars keeps it, UNDO ends it.
    bool tries() const;
    bool variesOwn() const { return vary_ && varyOf_ < 0; }
    int kitOn() const { return kitOn_ < 0 ? -1 : rowOf(kitOn_); }   // -1: none since KITS was shown
    void kitCalledOff();   // UNDO took the swap back before it landed
    bool kitWaiting() const;
    void emptyLine(Text& why, Text& todo) const;   // and the knob that helps
    void show(int id);   // puts the cursor on this preset (ENGINE and ROLE at ALL if they would hide it)
    int count() const;
    int item(int row) const;   // -1: none
    bool sounds() const;   // the list is synth sounds, which BRIGHT and LENGTH walk
    template <class F>
    void eachSound(F f) const {
        const SampleRows& r = rows();
        for (int row = 0; row < r.count(); ++row) f(row, presetRowAt(r.at(row)));
    }
    static constexpr int kHeard = 5;
    // the preset ids tried since SOUNDS opened, newest first; -1: none
    int heard(int k) const { return k < heardN_ ? heard_[k] : -1; }
    uint32_t heardAt() const { return heardAt_; }
    void hears(int id, uint32_t now);
    const NearField& field() const;   // by BRIGHT and LENGTH; empty when not sounds()
    int catCount() const;
    const char* catName(int c) const;
    // FILE: on the lane's sample, in its folder
    void open(bool kits = false);
    void fix();

   private:
    struct Passed {};   // TYPE keeps nothing of the stops it passes
    struct Own {
        Sound sound;
        struct {
            uint8_t root, gate;
        } head[cap::kGrounds];
    };   // a lane as the player had it
    // all but COLOUR, movers, effects, mute and MIDI
    static void engineOf(Sound& s, const Sound& from);
    bool typeHere() const;
    // each pass, before every input: TYPE's stop lands once the hand rests, and leaving its lane ends the choice
    void choosing();
    uint32_t typeStamp() const;   // changes with another song or kit
    static UnitId typeAt(int at) { return at <= 0 ? core::unit::Sampler : presetEngineAt(at - 1); }
    static int typeOf(UnitId engine);   // -1: no sound, or one this build lacks
    int typeNow() const;
    void catMove(int dir);
    void move(int dir);
    void preview();
    uint32_t spot() const { return (uint32_t)(bankNow() + 4) << 24 | (uint32_t)cat_ << 16 | (uint32_t)idx_; }
    uint32_t triedAt_ = 0;   // spot() as a sample was last heard
    void load();
    void varyTurn(int to);
    void varySound(Sound& so, FxSettings& fx) const;   // the sound `vary_` makes
    void hearVaried();
    void keepVaried();
    void varyOver();
    void ownAgain();
    void loadKit();
    void keepKit();
    NameTurn made_;
    void clearKit();
    bool kitBack();
    void keepNamed();
    void loadAlt();
    void clearOwn();
    bool ownBack();
    void setBank(int to);   // -4 FILES, -3 KITS, -2 ALTERNATES, -1 YOURS, 0 ALL, then each engine (or role)
    int bankNow() const;
    bool list() const { return !files_ && !kits_ && !alts_ && !yours_; }   // the lane's own shelf
    static bool isFile(const Bind& b) { return b.id >= FileFolder && b.id <= FileChar; }
    static Dig::Knob fileKnob(const Bind& b) { return (Dig::Knob)(b.id - FileFolder); }
    int factoryKits() const;
    int allKits() const;
    int groupOf(int kit) const;
    int kitsIn(int group) const;
    int firstOf(int group) const;
    KitPlace placeIn(int kit) const;
    int rowOf(int kit) const;
    void groupStep(int dir);
    const KitBank* bank() const;
    UnitId engineFilter() const;   // kNoUnit: ALL
    bool any(int cat) const;
    // by place: presets of this ENGINE and ROLE, or samples of this folder and ROLE
    const SampleRows& rows() const;
    int sampleRow(int i) const;   // 0 also when it is not in the list

    Dig dig_;
    bool files_ = false;
    Panel& p_;
    int16_t heard_[kHeard] = {};
    uint8_t heardN_ = 0;
    uint32_t heardAt_ = 0;
    mutable NearField field_;   // kept, so it holds still while the page is open
    mutable int fieldOf_[3] = {-1, -1, -1};   // the ENGINE, ROLE and presets field_ was made for
    mutable SampleRows rows_;   // kept: a picture asks for a row hundreds of times
    // sampler lane or not, the category, the ENGINE or ROLE, which samples or presets
    mutable int rowsOf_[4] = {-1, -1, -1, -1};
    // categories with something in them (a synth lane's 0: a sound of no role, only in ALL)
    mutable std::bitset<kMaxSampleCats> rowsCats_;
    Picker<Passed, 15> type_;   // every engine and room for more (held by tests/app/test_app.cpp)
    Own own_{};   // while away_: the lane's own sound
    int16_t ownLoaded_ = -1;
    bool away_ = false;
    // crc of the knobs as rest() left them: if turned since, they are what TYPE goes back to
    uint32_t left_ = 0;
    int lost_ = 0;   // the steps' locks kept with it
    int8_t typeLane_ = -1, lane_ = -1;   // lane_: whose shelf it is
    Mode typeOn_ = Mode::Browse;   // each page's choice is its own
    UnitId typeIs_ = core::kNoUnit;   // what the choice left on the lane: anything else is UNDO's
    uint32_t typeIn_ = 0;
    bool smp_ = false;
    int cat_ = 0, idx_ = 0;
    int eng_ = 0;   // 0 ALL, then presetEngineAt(eng_ - 1)
    int asked_ = 0;   // the category wanted, when cat_ is at ALL because this ENGINE or ROLE has none of it
    int srole_ = 0;   // 0 ALL, then soundRoleAt(srole_ - 1)
    uint8_t vary_ = 0;
    bool varyWaits_ = false;   // turned, and not heard yet
    bool varyOn_ = false;   // the lane's own sound, varied, is on trial
    int16_t varyOf_ = -1;   // the preset on trial it began from; -1: the lane's own sound
    uint32_t varySeed_ = 0, varyAt_ = 0;
    bool kits_ = false;
    int kitOn_ = -1, kitWas_ = -1;
    bool alts_ = false, yours_ = false;
    int altOn_ = -1, altWas_ = -1;
    char keepName_[sizeof(Kit::name)] = "";
    uint8_t keepCur_ = 0;
    int ask_ = -1;   // the row (YOURS: the sound) a second press replaces or deletes, until askUntil_
    uint32_t askUntil_ = 0;
    bool hasGone_ = false;   // nothing undoable done since (goneAt_, goneIn_): UNDO puts gone_ back
    bool ownGone_ = false;   // a sound of YOURS, when the newest UNDO was ownGoneAt_
    uint32_t ownGoneAt_ = 0;
    int goneAt_ = 0;
    uint32_t goneIn_ = 0;
    Kit gone_{};
    Kit kit_{};   // the swap copies it again
};

}   // namespace app

#endif
