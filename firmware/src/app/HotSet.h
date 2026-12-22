#pragma once
// Role scroll's sounds, held ready (design 16.5, T43): "nothing on a landing path reads the card", so the alternates a lane can scroll to are
// built before anyone asks. Two parts:
//   KitAlts  the alternates each factory kit names per role (content/kits/factory.json "alts", tools/engine_presets.py gen writes the card's
//            /FOLLY/KITS/ALTS.TXT), read once at start-up.
//   HotSet   the project's kit's alternates for the roles its lanes play, each a whole Sound built from its preset. Filled in the main loop when
//            the project's kit or its lanes' roles change (a project load, a kit swap, a preset load), which reads the card: never while a
//            landing waits on it, and one preset a pass, because a kit lands while the song plays and thirty files are 50 to 100 ms. A scroll copies one into a lane through the kit-swap landing.
#include <stddef.h>
#include <stdint.h>

#include "core/capacity/Kits.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"

namespace app {

struct KitAltRow {
    uint8_t kit, role;                    // a factory kit id (app/FactoryKits.h), an app::Role
    uint16_t ids[cap::kKitAlts];          // preset ids (app/Params.h), 0 past the last
};

// The alternates table: a fixed array the caller gives (main.cpp news it on the SDRAM heap).
class KitAlts {
   public:
    void init(KitAltRow* rows, int capacity) { rows_ = rows; cap_ = capacity; n_ = 0; }
    // ALTS.TXT's text: one line a kit and role, "<kit> <role> <id> <id> ..." in decimal, anything after a '#' a comment. A line that is not
    // that (a kit or role out of range, no id) is skipped and counted. Replaces what was there. Returns the rows read.
    int parse(const char* text, size_t n, int* skipped = nullptr);
    // kit's alternates for `role` into out (cap::kKitAlts of them at most): how many.
    int alternates(int kit, int role, uint16_t* out) const;
    int count() const { return n_; }

   private:
    KitAltRow* rows_ = nullptr;
    int cap_ = 0, n_ = 0;
};

struct HotSound {
    uint16_t id;      // the preset it was built from
    uint8_t role;     // the role it stands in for
    Sound sound;      // ready to land: the lane's MIDI, mute and PAN are put on as it lands
};

// The project's kit's alternates, built. The preset library (app/Params.h) gives each sound: fill() loads its file (main loop only).
class HotSet {
   public:
    void init(HotSound* slots, int capacity) { slots_ = slots; cap_ = capacity; n_ = 0; kit_ = 0; roles_ = 0; filled_ = missed_ = false; role_ = kRoleCount; }
    static uint32_t rolesOf(const Project& pj);   // a bit per role the project's lanes play (a silent lane's is not counted)
    bool stale(const Project& pj) const { return !filled_ || pj.kit != kit_ || rolesOf(pj) != roles_; }
    // Builds the kit's alternates for each role the project's lanes play, in the table's order (a preset that cannot be read or is for an
    // engine this build lacks is left out): one of them a call, so at most one file of the card. Starts over when the set is stale. False: all held.
    bool step(const Project& pj, const KitAlts& alts);
    int fill(const Project& pj, const KitAlts& alts) { filled_ = false; while (step(pj, alts)) {} return n_; }   // all at once, at start-up: the sounds held
    void cardBack() { if (missed_) filled_ = false; }   // a card pulled while a kit landed left sounds out: they are read now
    int count(int role) const {                      // the sounds held for `role`
        int c = 0;
        for (int i = 0; i < n_; ++i) c += slots_[i].role == role;
        return c;
    }
    const HotSound* at(int role, int i) const {      // the i-th of them, nullptr past the last
        for (int j = 0; j < n_; ++j)
            if (slots_[j].role == role && i-- == 0) return &slots_[j];
        return nullptr;
    }
    int size() const { return n_; }
    bool add(const HotSound& h) { return n_ < cap_ ? (slots_[n_++] = h, true) : false; }   // one more (fill's, or a test's); false: full

   private:
    HotSound* slots_ = nullptr;
    int cap_ = 0, n_ = 0;
    uint8_t kit_ = 0;
    uint32_t roles_ = 0;
    bool filled_ = false;        // the set was begun for kit_ and roles_
    bool missed_ = false;        // ... and a sound of it could not be read
    int role_ = kRoleCount, alt_ = 0;   // the next one to build: the alt_-th of role_; kRoleCount: none left
};

}  // namespace app
