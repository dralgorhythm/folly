#include "fx/lane/LaneRack.h"

#include <cstring>

#include "core/Cold.h"
#include "memory/FirstFast.h"
#include "nemesis/dsp/ForkConfig.h"   // NEMESIS_FORK_FAST_DATA (the board: DTCM)

namespace fx {
namespace lane {

#ifdef NEMESIS_FORK_FAST_DATA
alignas(LaneRack) NEMESIS_FORK_FAST_DATA static uint8_t room[sizeof(LaneRack)];
#else
constexpr uint8_t* room = nullptr;
#endif
static memory::FirstFast first{room, sizeof(LaneRack), alignof(LaneRack)};
DBOY_COLD void* LaneRack::operator new(size_t bytes) { return first.take(bytes); }
DBOY_COLD void LaneRack::operator delete(void* p) { first.give(p); }

DBOY_COLD void LaneRack::init(float sr, uint32_t* lines, int n) {
    pool_.init(sr, lines, n);
    for (int l = 0; l < cap::kLanes; ++l) {
        chain_[l] = LaneChain();
        chain_[l].init(&pool_);
        chain_[l].set(set_[l], song_);
        look(l);
    }
}

DBOY_COLD void LaneRack::set(int lane, const Settings& s) {
    if (memcmp(&s, &set_[lane], sizeof s) == 0) return;
    set_[lane] = s;
    chain_[lane].set(s, song_);
    timed_ = false;
    for (const Settings& all : set_)
        for (const Record& r : all.rec) {
            const EffectDesc* d = find(r.effect);
            timed_ = timed_ || (d && d->place);
        }
    look(lane);
}

DBOY_COLD void LaneRack::setSong(const Song& song) {
    if (song == song_) return;
    song_ = song;
    for (int l = 0; l < cap::kLanes; ++l) chain_[l].set(set_[l], song);
}

bool LaneRack::ringing() const {
    for (uint32_t m = busy_; m; m &= m - 1)
        if (chain_[__builtin_ctz(m)].ringing()) return true;
    return false;
}

void LaneRack::process(int lane, float* l, float* r, int n, bool sounding) {
    pool_.place.hit = (hits_ >> lane) & 1u;
    memcpy(pool_.place.notes, notes(lane), sizeof pool_.place.notes);
    chain_[lane].process(l, r, n, sounding, (before_ >> lane) & 1u);
    look(lane);
}

void LaneRack::sound(int lane, int midi, bool with) {
    uint8_t* n = notes_[lane];
    if (!with) forget(lane);
    for (int k = 0; k < Place::kNotes; ++k)
        if (!n[k] || n[k] == midi) {
            n[k] = (uint8_t)(midi > 0 && midi < 128 ? midi : 0);
            return;
        }
}

DBOY_COLD void LaneRack::clear(bool sameSong) {
    for (int i = 0; i < cap::kLanes; ++i) forget(i);
    for (LaneChain& c : chain_) c.clear(sameSong);
    pool_.wipe();   // so a new song's effects are there from its first hit
    for (int l = 0; l < cap::kLanes; ++l) look(l);
}

}   // namespace lane
}   // namespace fx
