#include "app/Finds.h"

#if DBOY_FINDS
#include "app/FxParams.h"
#include "app/Transport.h"
#include "core/Id.h"

namespace app {
namespace {

constexpr int kSparseHits = 4;    // hits a bar a slow part has at most
constexpr int kWetSend = 24;      // of 127: a send that can be heard

template <class F> LaneBits lanesWhere(F&& does) {
    LaneBits b = 0;
    for (int l = 0; l < cap::kLanes; ++l) if (does(l)) b |= (LaneBits)(1u << l);
    return b;
}
template <UnitId Engine> LaneBits onEngine(const FindsIn& in) { return lanesWhere([&](int l) { return in.pj.sounds[l].engine == Engine; }); }

UnitId worldOf(const FindsIn& in, int slot) { return slot < cap::kWorldSlots ? in.pj.grounds[in.ground].worlds[slot].type : core::kNoUnit; }
template <UnitId World> LaneBits givenTo(const FindsIn& in) {
    return lanesWhere([&](int l) {
        const LaneHead& h = in.pj.grounds[in.ground].lanes[l];
        return h.source == SRC_WORLD && worldOf(in, h.world) == World;
    });
}
LaneBits moved(const FindsIn& in) {   // by a World, through LISTEN
    return lanesWhere([&](int l) {
        for (const Mover& m : in.pj.sounds[l].movers)
            if (moverSlot(m.source) >= 0 && m.depth && worldOf(in, moverSlot(m.source)) != core::kNoUnit) return true;
        return false;
    });
}
bool sounds(const FindsIn& in, SlotEffect e, int slot) { return in.pj.fx.slots[slot] == e && !(in.pj.grounds[in.ground].fxOff >> e & 1); }
LaneBits echoed(const FindsIn& in) {
    LaneBits b = 0;
    for (int s = 0; s < cap::kSendSlots; ++s) if (sounds(in, SLOT_DELAY, s)) b |= (LaneBits)in.thrown[s];
    return b;
}
LaneBits slowChorus(const FindsIn& in) {
    LaneBits b = 0;
    for (int s = 0; s < cap::kSendSlots; ++s)
        if (sounds(in, SLOT_CHORUS, s)) b |= lanesWhere([&](int l) { return sendOf(in.pj, l, s) >= kWetSend; });
    return b & in.sparse;
}
LaneBits ownTake(const FindsIn& in) {
    return lanesWhere([&](int l) {
        const Sound& s = in.pj.sounds[l];
        const int smp = s.params[0];
        return core::playsSample(s.engine) && smp >= 0 && smp < in.lib.count && !strcmp(in.lib.cats[in.lib.items[smp].cat], "REC");
    });
}
LaneBits bent(const FindsIn& in) { return in.bent ? (LaneBits)((1u << cap::kLanes) - 1) : 0; }

constexpr int kBar = cap::kStepsPerBar, kBeat = cap::kStepsPerBeat;

}  // namespace

using R = FindRow;
// In each place the order of the lane keys. Names and hints may change; an id may not.
const FindRow kFindRows[kFinds] = {
    {1, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "LIGHTHOUSE", "Let a World turn one of your knobs.", "LISTEN", moved},
    {2, FindPlace::Beach, R::Hand, R::AsItIsLetGo, kBeat, "KITE", "Hold TEMP, bend some knobs, let go.", nullptr, bent},
    {3, FindPlace::Beach, R::Hand, R::AsItLasts, 0, "SAILBOAT", "Throw a lane into the echo.", "FX", echoed},
    {4, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "TURTLE", "Put CHORUS on something slow.", "FX", slowChorus},
    {5, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "BUOY", "Play a lane on the MODAL engine.", "SOUNDS", onEngine<core::unit::Modal>},
    {6, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "JELLYFISH", "Play a lane on the FM engine.", "SOUNDS", onEngine<core::unit::Fm>},
    {7, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "SANDCASTLE", "Give a lane to Sandpile.", "WORLD", givenTo<core::unit::Sandpile>},
    {8, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "FERN", "Record a sound and play it back.", "REC", ownTake},
};

int Finds::at(uint8_t id) const {
    for (int i = 0; i < n_; ++i) if (kept_[i].id == id) return i;
    return -1;
}

bool Finds::keep(uint8_t id, const char* song) {
    if (!id || n_ == kKept || at(id) >= 0) return false;
    Entry& e = kept_[n_++];
    e.id = id;
    int k = 0;
    for (; k < (int)sizeof(e.song) - 1 && song[k] && song[k] != '\n' && song[k] != '\r'; ++k) e.song[k] = song[k];
    e.song[k] = 0;
    return true;
}

void Finds::rests() {
    for (Going& g : going_) g = Going{};
    for (auto& bar : hits_) for (uint8_t& h : bar) h = 0;
    bar_ = -1;
}

void Finds::songCame(const Project& pj, const SampleLib& lib) {
    // (a slow part under CHORUS: any part may turn slow, so what counts as given is the CHORUS)
    FindsIn in{pj, lib, 0, (LaneBits)~0u, {}, false};
    for (int g = 0; g < cap::kGrounds; ++g) {
        in.ground = g;
        for (int r = 0; r < kFinds; ++r) given_[g][r] = kFindRows[r].when == FindRow::Kept ? kFindRows[r].lanes(in) : 0;
    }
    rests();
}

void Finds::tick(const FindsIn& now, const Transport& tp, bool heard) {
    const int32_t step = tp.gstep;
    if (!heard || !tp.playing || step < 0 || tp.playGen != playGen_) {
        playGen_ = tp.playGen;
        rests();
        for (int l = 0; l < cap::kLanes; ++l) hitAt_[l] = tp.hitAtMs[l];
        return;
    }
    LaneBits struck = 0;
    if (const int32_t bar = step / kBar; bar != bar_) {
        for (int l = 0; l < cap::kLanes; ++l) { hits_[1][l] = bar == bar_ + 1 ? hits_[0][l] : 0; hits_[0][l] = 0; }
        bar_ = bar;
    }
    for (int l = 0; l < cap::kLanes; ++l) {
        const uint32_t at = tp.hitAtMs[l];
        if (at == hitAt_[l]) continue;
        hitAt_[l] = at;
        struck |= (LaneBits)(1u << l);
        if (hits_[0][l] < 255) ++hits_[0][l];
    }
    FindsIn in = now;
    in.sparse = lanesWhere([&](int l) { return hits_[1][l] && hits_[1][l] <= kSparseHits && hits_[0][l] <= kSparseHits; });
    // while the song's own kit, knob moves or cards are on, what a lane does may be the song's doing
    const bool songs = tp.songKit.on || (tp.songPlaying && (tp.knobs.n || tp.cards.any()));
    for (int r = 0; r < kFinds; ++r) {
        const FindRow& row = kFindRows[r];
        if (at(row.id) >= 0) continue;
        Going& g = going_[r];
        LaneBits does = row.when == FindRow::Kept && songs ? 0 : row.lanes(in);
        if (row.when == FindRow::Kept) does &= (LaneBits)~given_[in.ground][r];
        const bool lasted = g.lanes && step - g.since >= row.steps && (g.lanes & g.struck);
        bool won = false;
        if (g.lanes && !(g.lanes & does)) {   // over
            won = lasted && row.end == FindRow::AsItIsLetGo;
            g = Going{};
        } else if (g.lanes) {
            g.lanes &= does;
            g.struck |= (LaneBits)(struck & does);
            won = row.end == FindRow::AsItLasts && step - g.since >= row.steps && (g.lanes & g.struck);
        } else if (does) {
            g = Going{step, does, (LaneBits)(struck & does)};
            won = row.end == FindRow::AsItLasts && !row.steps && g.struck;
        }
        if (won && keep(row.id, in.pj.name)) { untold_ |= 1u << r; due_ = true; g = Going{}; }
    }
}

int Finds::tell() {
    for (int r = 0; r < kFinds; ++r) if (untold(r)) { untold_ &= ~(1u << r); return r; }
    return -1;
}

void Finds::print(Str<kText>& o) const {
    o.clear();
    for (int i = 0; i < n_; ++i) o.num(kept_[i].id).ch(' ').add(kept_[i].song).ch('\n');
}

void Finds::parse(const char* t) {
    constexpr int kMostId = 255;   // (an id is a byte)
    while (*t) {
        int id = 0;
        for (; *t >= '0' && *t <= '9' && id <= kMostId; ++t) id = id * 10 + (*t - '0');
        if (*t == ' ' && id > 0 && id <= kMostId) keep((uint8_t)id, t + 1);   // (another build's id too: it is written back)
        while (*t && *t++ != '\n') {}
    }
}

}  // namespace app
#endif
