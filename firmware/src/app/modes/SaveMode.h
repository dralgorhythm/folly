#ifndef __APP_MODES_SAVEMODE_H
#define __APP_MODES_SAVEMODE_H

#include "app/Roles.h"
#include "app/modes/ModeController.h"
#include "app/PresetFile.h"

namespace app {

// SAVE PRESET (SHIFT + OK in BROWSE or on the sound pages): the part's sound goes to the card as a new preset or over the one it was loaded from. The name
// being typed, the cursor in it, the category, whether it replaces and the replace's two-press arming are its view-state. The arrows edit the name, OK
// saves, L cancels, and nothing else reaches the project from here: key() swallows the rest.
// The character `d` steps on from `c` in the ones a name can have (a character not among them counts as the first, a space).
char nameChar(char c, int d);

class SaveMode final : public ModeController {
   public:
    // this mode's own knobs (Bind::id): its vocabulary, read by nobody else. They start at B::Mode, past the shared tags (Binding.h)
    enum Tag : int16_t { SvCursor = B::Mode, SvChar, SvCat, SvMode, SvTarget, SvVoices, SvPart };

    explicit SaveMode(Panel& p) : p_(p) {}

    void bindings(Bind out[8]) const override;
    bool describe(const Bind& b, int i, Cell& c) const override;
    bool apply(const Bind& b, int d) override;
    bool place(const Bind& b, int& value, int& lo, int& hi) const override;
    bool key(Key k) override;

    void open();                                   // SHIFT + OK on BROWSE or a sound page
    void touch() { touched_ = true; }              // a knob turned
    const char* name() const { return name_; }     // 20 characters, padded with spaces
    int cursor() const { return cur_; }
    int category() const { return (int)soundRoleAt(cat_); }   // the ROLE it is saved with (app::Role)
    int source() const { return src_; }
    bool replaces() const { return over_ && canReplace(); }
    int targetId() const { return replaces() ? src_ : presetNextId(); }   // -1: no room or no card

   private:
    bool canReplace() const { return presetExists(src_); }
    void initName();
    void stepChar(int d);
    void record(PresetRecord& rec) const;
    PresetSave write(int len, int over, int& id) const;
    void commit();

    Panel& p_;
    char name_[kPresetNameMax + 1] = {};
    int cur_ = 0, cat_ = 0, src_ = -1;   // cat_: ROLE, an index into the sound roles (soundRoleAt)
    bool over_ = false, edited_ = false, touched_ = false;
    uint32_t armUntil_ = 0, openedAt_ = 0;         // a replace asks for OK twice, within a few seconds
};

}  // namespace app

#endif
