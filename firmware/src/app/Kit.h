#pragma once
// A kit: the ten lane sounds and the effect settings, no rhythm. A kit file is the project file's KIT and FX sections (v10::encodeKit), so any project file also
// reads as a kit. The bank is in RAM, so no landing reads the card.
#include <string.h>

#include "core/capacity/Kits.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

// Ids are in kit files: append only. Tools read the names here (tools/starters.py KIT_GROUPS).
constexpr const char* kKitGroups[] = {"YOURS", "CLUB", "BEATS", "POP", "TAPE", "HANDS"};   // 0: none given
constexpr int kKitGroupCount = (int)(sizeof(kKitGroups) / sizeof(kKitGroups[0]));

struct Kit {
    char name[sizeof(Project::name)];
    Sound sounds[cap::kLanes];
    FxSettings fx;
    Mover mixMovers[cap::kMovers];
    uint8_t kit;   // the factory kit it is or grew from (FactoryKits.h id); 0 none
    uint8_t group;   // kKitGroups
};

void kitOf(const Project& pj, const char* name, Kit& out);
template <class To, class From>
inline void copyMix(To& to, const From& from) {
    to.fx = from.fx;
    memcpy(to.mixMovers, from.mixMovers, sizeof(to.mixMovers));
}
// Many kits have sounds for fewer than ten lanes: the others keep theirs.
inline bool kitHas(const Kit& k, int lane) { return k.sounds[lane].engine != core::kNoUnit; }
// Kit `k`'s sounds, effects and factory id onto the project. A lane keeps its MIDI channel, note and mute; one whose engine changes loses its engine locks in
// every Ground. Bounded, no allocation, no card: the main loop under an AudioHold, or the sequencer at a landing.
void applyKit(Project& pj, const Kit& k);
void applyKitSound(Project& pj, int lane, const Sound& s);
// Another effect (or none) in a lane's record: the old one's locks go, and it is on, in every Ground. The caller holds the audio.
void putLaneEffect(Project& pj, int lane, int record, const fx::lane::Record& r);
int laneEffects(const Project& pj);
// False: one more than cap::kLaneFxRunning. Ask before an effect is chosen: none ever goes to make room.
bool laneEffectFits(const Project& pj, int lane, int record);
// After a sound came with effects of its own: the last go while the song holds too many. Returns the records that lost theirs, for clearEngineLocks.
LockLoss dropLaneEffects(Project& pj, int lane);
// For a landing (app/KitSwap.h), which clears locks in the Grounds that can play before the main loop sees it.
void putKitSound(Sound& s, const Sound& in);
// Onto the song's. A lane the kit has none for keeps its own (`home`: takes that one's), less the effects there is no room for. Returns the records that lost
// theirs.
LockLoss putKitPart(Project& pj, const Kit& k, const Kit* home = nullptr);
LockLoss kitEngineLanes(const Project& pj, const Kit& k);
void clearEngineLocks(Ground& g, LockLoss lanes);             // and the effects' off marks: one pass over the pool

// A kit swap on the bar: the main loop stages the kit and posts LandKind::KitSwap; the sequencer lands it on its step line. Each writes only its own counter.
// While posted != landed the staged kit is the interrupt's to read: stage the next only once they are equal. The main loop then clears the engine locks in the
// Grounds the landing did not, and only then sets settled == landed.
struct KitSwapLog {
    volatile uint8_t posted = 0;        // the main loop's
    volatile uint8_t landed = 0;        // the sequencer's
    volatile uint8_t settled = 0;       // the main loop's: landings whose other Grounds are cleared
    volatile LockLoss engineLanes = 0;  // lanes the last landing changed the engine of; written before `landed`
    Kit* staged = nullptr;              // waiting to land (SDRAM heap, from main.cpp)
    volatile bool unread = false;       // its samples are still on the card: it stays posted past its line until the sample feed (main loop) clears this
};
// The song's kit (RowSlot::kit), on while the song plays on other sounds than the player's (app/KitSwap.h).
class KitBank;
struct SongKitLog {
    const KitBank* bank = nullptr;   // beside the factory's; the main loop gives it once a song names one
    volatile uint8_t missing = 0;    // a bit per Project::rowKits name the bank lacks (main loop): the slot plays the player's own sounds
    // Where a card reads the samples (`feeds`): the main loop counts each kit it stages in `asks`; the sample feed copies that to `fed` once they are in memory or
    // will not fit, and only then is the kit `ready`.
    bool feeds = false;
    uint8_t asks = 0, fed = 0;
    uint8_t asked = 0;               // the slot kit in KitSwapLog::staged waiting for samples, 0 none (main loop)
    Kit* home = nullptr;             // the player's own sounds and effects while the song's are on, without cards and TEMP (SDRAM heap)
    volatile uint8_t ready = 0;      // the slot kit KitSwapLog::staged holds, 0 none (main loop)
    volatile uint8_t on = 0;         // the slot kit sounding, 0 the player's own (sequencer)
    volatile LockLoss lanes = 0;     // lanes and records it changes: their locks are for the player's own, and rest (sequencer)
    volatile uint32_t moved = 0;     // counted at each change (sequencer)
    uint32_t epoch() const { return on ? moved : 0; }   // whose values the sounds are: 0 the player's
};
inline bool kitPending(const KitSwapLog& k) { return k.posted != k.landed; }

// A fixed array the caller gives, filled at start.
class KitBank {
   public:
    void init(Kit* kits, int capacity) {
        kits_ = kits;
        cap_ = capacity;
        n_ = 0;
        own_ = 0;
    }
    void clear() { n_ = 0; own_ = 0; }
    Kit* next() { return n_ < cap_ ? &kits_[n_] : nullptr; }   // read a file into it
    // `own`: kept from the panel, which may replace and delete it
    bool add(bool own = false) {
        if (n_ >= cap_) return false;
        own_ = (own_ & ~(1ull << n_)) | (uint64_t)own << n_;
        ++n_;
        return true;
    }
    int count() const { return n_; }
    const Kit& at(int i) const { return kits_[i]; }
    bool own(int i) const { return i >= 0 && i < n_ && (own_ >> i & 1); }
    int find(const char* name) const {
        for (int i = 0; i < n_; ++i)
            if (strncmp(kits_[i].name, name, sizeof(kits_[i].name)) == 0) return i;
        return -1;
    }
    // Over the player's own of that name, else at the end. -1: no room, or the name is a kit's they did not keep.
    int put(const Kit& k) {
        int i = find(k.name);
        if (i >= 0 && !own(i)) return -1;
        if (i < 0) {
            if (n_ >= cap_) return -1;
            i = n_++;
        }
        kits_[i] = k;
        own_ |= 1ull << i;
        return i;
    }
    void remove(int i) {
        if (i < 0 || i >= n_) return;
        for (int k = i; k + 1 < n_; ++k) kits_[k] = kits_[k + 1];
        const uint64_t low = own_ & ((1ull << i) - 1);
        own_ = low | (own_ >> i >> 1 << i);
        --n_;
    }

   private:
    Kit* kits_ = nullptr;
    int cap_ = 0, n_ = 0;
    uint64_t own_ = 0;
};
static_assert(cap::kKitBank <= 64, "KitBank::own_ has a bit a kit");
static_assert(cap::kRowKits <= 8, "SongKitLog::missing has a bit a name");


}  // namespace app
