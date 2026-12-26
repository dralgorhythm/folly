#pragma once
// A kit (design 16.3, issue C07 #335): the ten lane sounds and the effect settings, with no rhythm. Loading one swaps every sound and keeps the
// Grounds. A kit file is the project file's KIT and FX sections on their own (app/ProjectFile.h v10::encodeKit): no new format, so any
// project file also reads as a kit. The kit bank is the kits the device holds in RAM, read from the card when it starts, so nothing on a
// landing path reads the card (16.5).
#include <string.h>

#include "core/capacity/Kits.h"
#include "app/FxSettings.h"
#include "app/Model.h"
#include "core/Capacity.h"

namespace app {

// What a kit is for: KITS lists them group by group and its GROUP knob steps from one to the next. Ids are in kit files: append only.
// Tools read the names here (tools/starters.py KIT_GROUPS).
constexpr const char* kKitGroups[] = {"YOURS", "CLUB", "BEATS", "POP", "TAPE", "HANDS"};   // 0: none given (the player's own, and files from before): last in the list
constexpr int kKitGroupCount = (int)(sizeof(kKitGroups) / sizeof(kKitGroups[0]));

struct Kit {
    char name[sizeof(Project::name)];
    Sound sounds[cap::kLanes];
    FxSettings fx;
    Mover mixMovers[cap::kMovers];   // what moves the mix goes with its effects
    uint8_t kit;   // the factory kit it is (FactoryKits.h id), or grew from (a project's), 0 none: a kit file's (its META holds only the name)
    uint8_t group;   // kKitGroups
};

// The project's sounds and effects (and its factory kit id) as a kit named `name`.
void kitOf(const Project& pj, const char* name, Kit& out);
// The mix's effects and what moves them, a kit's onto a project or the other way.
template <class To, class From>
inline void copyMix(To& to, const From& from) {
    to.fx = from.fx;
    memcpy(to.mixMovers, from.mixMovers, sizeof(to.mixMovers));
}
// Whether the kit has a sound for the lane. Many have fewer than ten: put on a song, they leave the other lanes the sounds they have.
inline bool kitHas(const Kit& k, int lane) { return k.sounds[lane].engine != core::kNoUnit; }
// Kit `k` onto the project: the sounds it has and the effects. What the player set on the lane stays: its MIDI channel and note, and its
// mute (a performance state, like a Ground's). A lane whose engine changes loses its engine locks in every Ground (they named the old
// engine's values), as setEngine. Bounded (a pass over each Ground's lock pool at most once a lane), no allocation, no card: the main loop
// under an AudioHold, or the sequencer at a landing.
void applyKit(Project& pj, const Kit& k);   // (the project takes the kit's factory id)
void applyKitSound(Project& pj, int lane, const Sound& s);   // one lane of it, by the same rules
// Another effect (or none) in a lane's record, with its values: the old one's locks go, in every Ground, and it is on in all of them. The caller holds the audio
void putLaneEffect(Project& pj, int lane, int record, const fx::lane::Record& r);
int laneEffects(const Project& pj);   // how many the song's lanes hold
// Whether that record may hold an effect: it does already, or the song holds fewer than cap::kLaneFxRunning, which a file keeps too. Asked before an
// effect is chosen, by a player's hand or a preset's: none ever goes to make room
bool laneEffectFits(const Project& pj, int lane, int record);
// After a sound came to `lane` with effects of its own: the last of them go while the song holds too many. Returns the records that lost theirs, for clearEngineLocks
LockLoss dropLaneEffects(Project& pj, int lane);
// The parts of those for a landing (app/KitSwap.h), which clears locks in the Grounds that can play before the main loop sees it land:
void putKitSound(Sound& s, const Sound& in);                  // `in` onto `s`, keeping the lane's MIDI channel, note and mute
// The kit's sounds onto the song's, and its effects. A lane it has none for keeps its own (`home`: takes that one's), less the lane effects there is no room for
// beside the kit's. Returns the records that lost theirs.
LockLoss putKitPart(Project& pj, const Kit& k, const Kit* home = nullptr);
LockLoss kitEngineLanes(const Project& pj, const Kit& k);     // the lanes whose engine and the records whose effect `k` changes
void clearEngineLocks(Ground& g, LockLoss lanes);             // the locks those lost, and the off marks of the effects: one pass over the pool, however many lanes

// A kit swap on the bar (C07b): the main loop stages the kit and posts LandKind::KitSwap; the sequencer lands it on its step line. Each side
// writes only its own counter. The staged kit is the interrupt's to read from the post until it has landed (posted == landed), so the main loop
// stages the next one only then. engineLanes: the lanes the last landing changed the engine of; the main loop clears their engine locks in
// the Grounds the landing did not (settled == landed after that).
struct KitSwapLog {
    volatile uint8_t posted = 0;        // swaps posted (main loop); a landing's `v`
    volatile uint8_t landed = 0;        // swaps landed (sequencer)
    volatile uint8_t settled = 0;       // landings whose other Grounds the main loop has cleared (main loop)
    volatile LockLoss engineLanes = 0;  // lockLoss; written before `landed`
    Kit* staged = nullptr;              // the kit waiting to land (main.cpp gives it a slot on the SDRAM heap)
    volatile bool unread = false;       // its samples are still on the card: it stays posted past its line until the sample feed clears this (main loop)
};
// The song's kit (a song slot may name one, RowSlot::kit): on while the song plays on other sounds than the player's (app/KitSwap.h).
class KitBank;
struct SongKitLog {
    const KitBank* bank = nullptr;   // the kits a slot may name beside the factory's: the card's and the player's own (the main loop gives it once a song names one)
    volatile uint8_t missing = 0;    // a bit per name of Project::rowKits the bank has no kit for (main loop): such a slot plays the player's own sounds
    // The staged kit's samples, where a card reads them (`feeds`, the board): the main loop counts each kit it stages for the song in `asks`,
    // the sample feed copies the count to `fed` once they are in memory or will not fit, and only then is the kit `ready`.
    bool feeds = false;
    uint8_t asks = 0, fed = 0;
    uint8_t asked = 0;               // the slot kit in KitSwapLog::staged that waits for its samples, 0 none (main loop)
    Kit* home = nullptr;             // the player's own sounds and effects while the song's are on, without what cards and TEMP add (a slot on the SDRAM heap)
    volatile uint8_t ready = 0;      // KitSwapLog::staged holds this slot kit (RowSlot::kit) for the song, 0 nothing (main loop)
    volatile uint8_t on = 0;         // the slot kit sounding, 0 the player's own (sequencer)
    volatile LockLoss lanes = 0;     // the lanes it changes the engine of and the records it changes the effect of: their engine locks are the player's engine's, and rest (sequencer)
    volatile uint32_t moved = 0;     // counted at each change of it (sequencer)
    uint32_t epoch() const { return on ? moved : 0; }   // whose values the sounds and the effects are: 0 the player's
};
inline bool kitPending(const KitSwapLog& k) { return k.posted != k.landed; }

// The kits in RAM: a fixed array the caller gives (main.cpp news it on the SDRAM heap), filled when the device starts.
class KitBank {
   public:
    void init(Kit* kits, int capacity) {
        kits_ = kits;
        cap_ = capacity;
        n_ = 0;
        own_ = 0;
    }
    void clear() { n_ = 0; own_ = 0; }
    Kit* next() { return n_ < cap_ ? &kits_[n_] : nullptr; }   // the slot the next add() fills (read a file straight into it)
    // `own`: the player kept it from the panel (CardStore::keepKit), so the panel may replace it and delete it; the rest came with a release or from a computer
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
    // A kit the player keeps: over their own of that name, else at the end. Where it is, or -1: no room, or the name is a kit's they did not keep.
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
    void remove(int i) {   // the ones after it move up
        if (i < 0 || i >= n_) return;
        for (int k = i; k + 1 < n_; ++k) kits_[k] = kits_[k + 1];
        const uint64_t low = own_ & ((1ull << i) - 1);
        own_ = low | (own_ >> i >> 1 << i);
        --n_;
    }

   private:
    Kit* kits_ = nullptr;
    int cap_ = 0, n_ = 0;
    uint64_t own_ = 0;   // a bit an entry
};
static_assert(cap::kKitBank <= 64, "KitBank::own_ has a bit a kit");
static_assert(cap::kRowKits <= 8, "SongKitLog::missing has a bit a name");   // count-ok: the bits of missing   // count-ok: the bits of own_


}  // namespace app
