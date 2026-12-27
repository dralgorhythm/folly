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

// BROWSE: the list of presets (a synth part: every engine's, by ENGINE and ROLE) or samples (a sampler part, by ROLE and folder), or KITS (the first
// stop of the ENGINE/BANK knob, turned left: the factory kits, then the card's, C07). A kit swaps every lane's sound and the effects on the
// bar (SHIFT + OK: now), from RAM (app/KitSwap.h); BROWSE stays open, so the next kit is a scroll and an OK away. The category and the row on show are its view-state. The part on
// screen (PanelState::part) and the loaded-preset tags (Panel::loaded_) are the panel's: the other screens read them. The FILE key opens BROWSE from any mode, so it
// stays in Ui::pressKey; here it is the way back.
// ALTERNATES (the knob's stop between ALL and KITS; role scroll, design 16.5): the project's kit's alternates for the role the lane's sound plays,
// held ready in RAM (app/HotSet.h). OK puts one on the lane on the bar (SHIFT + OK: now) through the kit-swap landing: the lane keeps its
// MIDI, mute and PAN; the other lanes and the effects are untouched.
// Kits of the player's own (W12): with a card's bank, KITS ends in a KEEP AS KIT row. Its name starts as the song's and the second and third
// knobs type another (CURSOR, CHARACTER, as a song's on PROJECTS); OK writes the song's sounds and effects to the card under it and into the
// list (CardStore::keepKit), over the player's own kit of that name after a second press. The small ring twice deletes a kit the player kept,
// and UNDO straight after puts it back; on any other row it says why not, and the lane is left alone.
struct KitPlace { int group = 0, at = 0, of = 0; };   // kKitGroups, and the kit's place among the group's, from 1

// TYPE, with the knob key held, is the lane's engine: the sampler, then the synth engines in ENGINE's order. The names move with the knob; once it rests the
// lane starts there on a plain sound for its role (Panel::startOf) and keeps its notes, COLOUR, movers and effects. While the page stays on the lane,
// the way back to the engine it came with gives back its own sound, and the steps' locks that went with it. The whole choice is one UNDO.
class BrowseMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { Bank = B::Mode, Category, BrowseLane, Instrument, Scroll, Scroll3, BrowseOk, BrowsePreview, Bright, Length, LaneRole };

    static constexpr uint32_t kAskMs = 4000;   // how long a second press still means the first one's question (as SAVE PRESET's REPLACE)
    explicit BrowseMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool naming() const { return kits_ && keepRow(idx_); }   // the row that keeps a kit, where knobs type its name
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool clicks(const Bind& b) const override { return b.id == Scroll || b.id == Scroll3; }
    bool key(Key k) override;
    uint32_t visit(const Bind& b) const override;
    void rest() override;                 // the engine TYPE is at comes now
    static Bind type() { return Bind::of(Instrument, 0); }   // TYPE's knob: EXCITE has it too, with the knob key held (SoundMode)
    void typeCell(Cell& c) const;
    bool typeTurn(int way);

    int cat() const { return cat_; }      // ROLE (a synth lane: 0 ALL, then soundRoleAt(cat - 1)) or the sample folder
    int role() const { return smp_ ? (srole_ <= 0 ? 0 : (int)soundRoleAt(srole_ - 1)) : cat_ <= 0 ? 0 : (int)soundRoleAt(cat_ - 1); }   // the ROLE filter as an app::Role (0: ALL)
    int idx() const { return idx_; }
    bool kits() const { return kits_; }   // the list is KITS
    bool alts() const { return alts_; }   // the list is the lane's ALTERNATES
    int altRole() const;                  // the role they stand in for (the lane's sound's; 0: none)
    const HotSound* alt(int row) const;   // an ALTERNATES row's sound (nullptr: none)
    int altOn() const { return altOn_; }  // the row last put on the lane (-1: none since BROWSE showed them)
    const char* kitName(int row) const;   // a KITS row's name (nullptr: none)
    KitPlace kitPlace(int row) const { return placeIn(kitAt(row)); }   // the group a row stands in, and its place there
    int kitAt(int row) const;             // the kit on a row: the factory's, then the bank's, by number (the KEEP row's is one past them; -1: none)
    bool keepRow(int row) const;          // the KITS list's last row, with a card's bank: KEEP AS KIT (W12)
    bool kitOwn(int row) const;           // a kit the player kept: theirs to replace and to delete
    bool kitIsOn(int row) const { return kitOn_ >= 0 && kitAt(row) == kitOn_; }   // it was the last swapped in
    int kitOn() const { return kitOn_ < 0 ? -1 : rowOf(kitOn_); }  // the row last swapped in (-1: none since BROWSE showed KITS)
    void kitCalledOff();                  // UNDO took that swap back before it landed: the tag is where it was
    bool kitWaiting() const;              // that swap has not landed yet
    void emptyLine(Text& why, Text& todo) const;   // what the page says when the list on show is empty (nothing to list, and the knob that helps)
    void show(int id);                    // the cursor on this preset (ENGINE and ROLE at ALL when they would hide it)
    int count() const;                    // rows in the list on screen
    int item(int row) const;              // preset or sample index of a row (-1: none)
    bool sounds() const;                  // the list is synth sounds: they have a field, and BRIGHT and LENGTH walk it
    template <class F>
    void eachSound(F f) const {           // f(row, app::PresetRow) down the list of synth sounds
        const SampleRows& r = rows();
        for (int row = 0; row < r.count(); ++row) f(row, presetRowAt(r.at(row)));
    }
    static constexpr int kHeard = 5;
    int heard(int k) const { return k < heardN_ ? heard_[k] : -1; }   // the sounds played on trial since SOUNDS opened, the newest first (preset ids; -1: none)
    uint32_t heardAt() const { return heardAt_; }
    void hears(int id, uint32_t now);     // Ui::tick: this one plays now
    const NearField& field() const;       // the list's sounds by BRIGHT and LENGTH (synth sounds; empty for samples, KITS and ALTERNATES)
    int catCount() const;
    const char* catName(int c) const;
    void open(bool kits = false);                          // FILE: where the sample knobs are, the folder of the lane's sample, on that sample
    void fix();                           // the category and the row made valid for the part on screen (Panel::settle)

   private:
    struct Passed {};                     // (what a lane passes on the way has nothing of the player's to keep)
    struct Own { Sound sound; struct { uint8_t root, gate; } head[cap::kGrounds]; };   // a lane as the player had it
    static void engineOf(Sound& s, const Sound& from);   // what a change of engine takes from a sound, back: all but COLOUR, movers, effects, and the lane's own mute and MIDI
    bool typeHere() const;                // a page with TYPE on it: SOUNDS' list of sounds, and EXCITE
    void choosing();                      // each pass, before every input: what TYPE is at lands once the hand rests, and a choice ends where its lane is left
    uint32_t typeStamp() const;           // another song or kit since
    static UnitId typeAt(int at) { return at <= 0 ? core::unit::Sampler : presetEngineAt(at - 1); }
    static int typeOf(UnitId engine);     // -1: no sound, or one this build lacks
    int typeNow() const;
    void catMove(int dir);
    void move(int dir);
    void preview();
    void load();
    void loadKit();
    void keepKit();                       // the three bars on the KEEP row: the song's sounds and effects to the card, under the name on the row
    void clearKit();                      // the small ring on the KITS list: twice deletes a kit the player kept
    bool kitBack();                       // UNDO straight after that: the kit is on the card again. false: there is nothing of the kind to undo
    void keepNamed();                     // the KEEP row's name starts as the song's
    void loadAlt();
    void setBank(int to);                 // the ENGINE/BANK knob's stop: -2 KITS, -1 ALTERNATES, then ALL and each engine (or role)
    int factoryKits() const;
    int allKits() const;                  // the factory's and the bank's
    int groupOf(int kit) const;           // kKitGroups
    int kitsIn(int group) const;
    int firstOf(int group) const;         // the row of its first kit
    KitPlace placeIn(int kit) const;
    int rowOf(int kit) const;             // the row it stands on
    void groupStep(int dir);
    const KitBank* bank() const;
    UnitId engineFilter() const;          // kNoUnit: ALL
    bool any(int cat) const;              // the list has something in that category: ENGINE a preset of that role, or the folder a sample of ROLE
    const SampleRows& rows() const;       // the list on show: a synth lane's presets of this ENGINE and ROLE, by their place (Params.h), a sampler lane's samples of this folder and ROLE
    int sampleRow(int i) const;           // sample `i`'s row in the list on show (0: not in it)

    Panel& p_;
    int16_t heard_[kHeard] = {};
    uint8_t heardN_ = 0;
    uint32_t heardAt_ = 0;
    mutable NearField field_;             // of this ENGINE and ROLE and these presets (fieldOf_: none yet), so it holds still while the page is open
    mutable int fieldOf_[3] = {-1, -1, -1};   // count-ok: those three
    mutable SampleRows rows_;             // of rowsOf_ (none yet): a picture asks for a row hundreds of times
    mutable int rowsOf_[4] = {-1, -1, -1, -1};    // count-ok: a sampler lane's or not, the category, the ENGINE or ROLE beside it, and which samples or presets there are
    mutable std::bitset<kMaxSampleCats> rowsCats_;   // the categories with something in them, a bit each (a synth lane's 0: a sound of no role, in ALL alone)
    Picker<Passed, 15> type_;             // count-ok: the engines, with room (typeAt: tests/app/test_app.cpp holds it)
    Own own_{};                           // while away_: the lane's own sound
    int16_t ownLoaded_ = -1;              // its tag in the list (Beside::loaded)
    bool away_ = false;
    uint32_t left_ = 0;                   // the sound's knobs as rest() left them: turned since, they are the player's, and the way back is to them
    int lost_ = 0;                        // the steps' locks that wait with it
    int8_t typeLane_ = -1, lane_ = -1;    // lane_: whose shelf it is
    Mode typeOn_ = Mode::Browse;          // the page it began on: each page's choice is its own
    UnitId typeIs_ = core::kNoUnit;       // what the choice left on the lane: something else is UNDO's
    uint32_t typeIn_ = 0;
    bool smp_ = false;                    // the part type the category was picked for
    int cat_ = 0, idx_ = 0;
    int eng_ = 0;                         // ENGINE: 0 ALL, then presetEngineAt(eng_ - 1)
    int asked_ = 0;                       // the category as asked for: cat_ follows it, or stands at ALL where the first knob's stop has nothing in it
    int srole_ = 0;                       // a sampler lane's ROLE (the ENGINE knob's place): 0 ALL, then soundRoleAt(srole_ - 1)
    bool kits_ = false;                   // KITS: the ENGINE/BANK knob's stop left of the rest
    int kitOn_ = -1, kitWas_ = -1;        // by number (kitAt): a row moves when the bank changes
    bool alts_ = false;                   // ALTERNATES: the stop between ALL and KITS
    int altOn_ = -1, altWas_ = -1;
    char keepName_[sizeof(Kit::name)] = "";   // the KEEP row's name, as typed (CURSOR and CHARACTER, as a song's on PROJECTS)
    uint8_t keepCur_ = 0;
    int ask_ = -1;                        // the row a second press replaces (KEEP) or deletes (a kept kit), until askUntil_
    uint32_t askUntil_ = 0;
    bool hasGone_ = false;                // a kit deleted and nothing undoable done since (goneAt_, goneIn_): UNDO puts gone_ back
    int goneAt_ = 0;
    uint32_t goneIn_ = 0;
    Kit gone_{};
    Kit kit_{};                           // the kit being posted (built from flash or copied from the bank; the swap copies it again)
};

}  // namespace app

#endif
