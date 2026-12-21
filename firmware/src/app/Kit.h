#pragma once
// A kit (design 16.3, issue C07 #335): the ten lane sounds and the effect settings, with no rhythm. Loading one swaps every sound and keeps the
// Grounds. A kit file is the project file's KIT and FX sections on their own (app/ProjectFile.h v10::writeKit): no new format, so any
// project file also reads as a kit. The kit bank is the kits the device holds in RAM, read from the card when it starts, so nothing on a
// landing path reads the card (16.5).
#include <string.h>

#include "app/FxParams.h"
#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

struct Kit {
    char name[sizeof(Project::name)];
    Sound sounds[cap::kLanes];
    FxSettings fx;
};

// The project's sounds and effects as a kit named `name`.
void kitOf(const Project& pj, const char* name, Kit& out);
// Kit `k` onto the project: every lane's sound and the effects. What the player set on the lane stays: its MIDI channel and note, and its
// mute (a performance state, like a Ground's). A lane whose engine changes loses its engine locks in every Ground (they named the old
// engine's values), as setEngine. Bounded (a pass over each Ground's lock pool at most once a lane), no allocation, no card: the main loop
// under an AudioHold, or the sequencer at a landing.
void applyKit(Project& pj, const Kit& k);
void applyKitSound(Project& pj, int lane, const Sound& s);   // one lane of it, by the same rules

// The kits in RAM: a fixed array the caller gives (main.cpp news it on the SDRAM heap), filled when the device starts.
class KitBank {
   public:
    void init(Kit* kits, int capacity) {
        kits_ = kits;
        cap_ = capacity;
        n_ = 0;
    }
    void clear() { n_ = 0; }
    Kit* next() { return n_ < cap_ ? &kits_[n_] : nullptr; }   // the slot the next add() fills (read a file straight into it)
    bool add() { return n_ < cap_ ? (++n_, true) : false; }
    int count() const { return n_; }
    const Kit& at(int i) const { return kits_[i]; }
    int find(const char* name) const {
        for (int i = 0; i < n_; ++i)
            if (strncmp(kits_[i].name, name, sizeof(kits_[i].name)) == 0) return i;
        return -1;
    }

   private:
    Kit* kits_ = nullptr;
    int cap_ = 0, n_ = 0;
};

}  // namespace app
