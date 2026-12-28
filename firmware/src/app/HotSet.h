#pragma once
// Role scroll's sounds, built ahead, as nothing on a landing path may read the card.
// KitAlts: the alternates each factory kit names per role (/FOLLY/KITS/ALTS.TXT), read once at start-up.
// HotSet: those for the roles the kit's lanes play. The main loop fills it, never while a landing waits on it, one
// preset a pass: thirty files take 50 to 100 ms.
#include <stddef.h>
#include <stdint.h>

#include "core/capacity/Kits.h"
#include "app/Model.h"
#include "app/Roles.h"
#include "core/Capacity.h"

namespace app {

struct KitAltRow {
    uint8_t kit, role;   // app/FactoryKits.h id, app::Role
    uint16_t ids[cap::kKitAlts];   // 0 past the last
};

// The caller gives the array (on the SDRAM heap).
class KitAlts {
   public:
    void init(KitAltRow* rows, int capacity) {
        rows_ = rows;
        cap_ = capacity;
        n_ = 0;
    }
    // One line a kit and role, "<kit> <role> <id> <id> ..." in decimal, '#' starts a comment. A bad line is skipped and
    // counted. Returns the rows read.
    int parse(const char* text, size_t n, int* skipped = nullptr);
    // At most cap::kKitAlts; returns how many.
    int alternates(int kit, int role, uint16_t* out) const;
    int count() const { return n_; }

   private:
    KitAltRow* rows_ = nullptr;
    int cap_ = 0, n_ = 0;
};

struct HotSound {
    uint16_t id;
    uint8_t role;   // it stands in for
    Sound sound;   // the lane's MIDI, mute and PAN are put on as it lands
};

// fill() and step() load files: main loop only.
class HotSet {
   public:
    void init(HotSound* slots, int capacity) {
        slots_ = slots;
        cap_ = capacity;
        n_ = 0;
        kit_ = 0;
        roles_ = 0;
        filled_ = missed_ = false;
        role_ = kRoleCount;
    }
    static uint32_t rolesOf(const Project& pj);   // a bit per role, silent lanes left out
    bool stale(const Project& pj) const { return !filled_ || pj.kit != kit_ || rolesOf(pj) != roles_; }
    // At most one card file a call; starts over when the set is stale. Leaves out one that can't be read. False: all
    // held.
    bool step(const Project& pj, const KitAlts& alts);
    // at start-up
    int fill(const Project& pj, const KitAlts& alts) {
        filled_ = false;
        while (step(pj, alts)) {}
        return n_;
    }
    void cardBack() {
        if (missed_) filled_ = false;
    }   // a pulled card left sounds out
    int count(int role) const {
        int c = 0;
        for (int i = 0; i < n_; ++i) c += slots_[i].role == role;
        return c;
    }
    const HotSound* at(int role, int i) const {   // nullptr past the last
        for (int j = 0; j < n_; ++j)
            if (slots_[j].role == role && i-- == 0) return &slots_[j];
        return nullptr;
    }
    int size() const { return n_; }
    bool add(const HotSound& h) { return n_ < cap_ ? (slots_[n_++] = h, true) : false; }   // false: full

   private:
    HotSound* slots_ = nullptr;
    int cap_ = 0, n_ = 0;
    uint8_t kit_ = 0;
    uint32_t roles_ = 0;
    bool filled_ = false;   // the set is for kit_ and roles_
    bool missed_ = false;   // a sound of it could not be read
    int role_ = kRoleCount, alt_ = 0;   // the next to build: the alt_-th of role_; kRoleCount: none left
};

}   // namespace app
