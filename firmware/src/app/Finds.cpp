#include "app/Finds.h"

#include "app/FxSettings.h"
#include "app/Harmony.h"
#include "app/Transport.h"
#include "core/Id.h"
#include "fx/lane/LaneFx.h"

namespace app {
namespace {

constexpr int kSparseHits = 4;   // hits a bar, at most
constexpr int kBeatTaps = 4;   // taps that make a beat
constexpr int kMischief = 90;   // of 127
constexpr int kWetSend = 24;   // of 127: a send that can be heard
constexpr int kWetLane = 190;   // of 1000

template <class F>
LaneBits lanesWhere(F&& does) {
    LaneBits b = 0;
    for (int l = 0; l < cap::kLanes; ++l)
        if (does(l)) b |= (LaneBits)(1u << l);
    return b;
}
template <UnitId Engine>
LaneBits onEngine(const FindsIn& in) {
    return lanesWhere([&](int l) { return in.pj.sounds[l].engine == Engine; });
}

UnitId worldOf(const FindsIn& in, int slot) {
    return slot < cap::kWorldSlots ? in.pj.grounds[in.ground].worlds[slot].type : core::kNoUnit;
}
template <UnitId World>
LaneBits givenTo(const FindsIn& in) {
    return lanesWhere([&](int l) {
        const LaneHead& h = in.pj.grounds[in.ground].lanes[l];
        return heardFrom(h) == SRC_WORLD && worldOf(in, h.world) == World;
    });
}
LaneBits moved(const FindsIn& in) {   // by a World, on MOD
    return lanesWhere([&](int l) {
        for (const Mover& m : in.pj.sounds[l].movers)
            if (moverSlot(m.source) >= 0 && m.depth && worldOf(in, moverSlot(m.source)) != core::kNoUnit) return true;
        return false;
    });
}
bool sounds(const FindsIn& in, SlotEffect e, int slot) {
    return in.pj.fx.slots[slot] == e && !(in.pj.grounds[in.ground].fxOff >> e & 1);
}
LaneBits echoed(const FindsIn& in) {
    LaneBits b = 0;
    for (int s = 0; s < cap::kSendSlots; ++s)
        if (sounds(in, SLOT_DELAY, s)) b |= (LaneBits)in.thrown[s];
    return b;
}
LaneBits slowChorus(const FindsIn& in) {   // the lane's own, or the shared one
    LaneBits b = lanesWhere([&](int l) {
        const auto& rec = in.pj.sounds[l].slots.rec;
        for (int i = 0; i < cap::kLaneFx; ++i)
            if (rec[i].effect == core::unit::LaneChorus && rec[i].v[fx::lane::WET] >= kWetLane &&
                !(in.pj.grounds[in.ground].laneFxOff & laneFxBit(l, i)))
                return true;
        return false;
    });
    for (int s = 0; s < cap::kSendSlots; ++s)
        if (sounds(in, SLOT_CHORUS, s)) b |= lanesWhere([&](int l) { return sendOf(in.pj, l, s) >= kWetSend; });
    return b & in.sparse;
}
LaneBits ownTake(const FindsIn& in) {
    return lanesWhere([&](int l) {
        const Sound& s = in.pj.sounds[l];
        const int smp = s.params[0];
        return core::playsSample(s.engine) && smp >= 0 && smp < in.lib.count &&
            !strcmp(in.lib.cats[in.lib.items[smp].cat], "REC");
    });
}
LaneBits together(const FindsIn& in) {   // two Worlds, each with a lane that plays
    LaneBits by[cap::kWorldSlots] = {}, all = 0;
    int n = 0;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        by[s] = lanesWhere([&](int l) {
                    const LaneHead& h = in.pj.grounds[in.ground].lanes[l];
                    return heardFrom(h) == SRC_WORLD && h.world == s && worldOf(in, s) != core::kNoUnit;
                }) &
            in.played;
        all |= by[s];
        n += by[s] != 0;
    }
    return n > 1 ? all : 0;
}
LaneBits rewritten(const FindsIn& in) { return in.rewritten; }
LaneBits otherLength(const FindsIn& in) {   // of two lengths as common, the longer is the usual one
    const auto& lanes = in.pj.grounds[in.ground].lanes;
    int most = 0, usual = 0;
    for (const LaneHead& h : lanes) {
        int n = 0;
        for (const LaneHead& o : lanes) n += o.len == h.len;
        if (n > most || (n == most && h.len > usual)) {
            most = n;
            usual = h.len;
        }
    }
    return lanesWhere([&](int l) {
        return heardFrom(lanes[l]) != SRC_WORLD && heardFrom(lanes[l]) != SRC_FOLLOW && lanes[l].len != usual;
    });
}
LaneBits mischievous(const FindsIn& in) {
    return lanesWhere([&](int l) {
        const LaneHead& h = in.pj.grounds[in.ground].lanes[l];
        return heardFrom(h) == SRC_WORLD && worldOf(in, h.world) != core::kNoUnit &&
            in.pj.grounds[in.ground].worlds[h.world].mischief >= kMischief;
    });
}
LaneBits borrowing(const FindsIn& in) {
    return in.borrowed ? lanesWhere([&](int l) {
        return Harmony::followOf(in.pj.grounds[in.ground].lanes[l], in.pj.sounds[l].role) != Follow::Free;
    })
                       : 0;
}
LaneBits locked(const FindsIn& in) {
    const Ground& g = in.pj.grounds[in.ground];
    LaneBits b = 0;
    // a chord is kept as locks too
    for (int i = 0; i < g.nLocks; ++i)
        if (lockStep(g.locks[i].key) < 0) b |= (LaneBits)(1u << g.locks[i].pos / cap::kMaxSteps);
    return b & lanesWhere([&](int l) { return heardFrom(g.lanes[l]) == SRC_STEPS; });
}
constexpr LaneBits kAllLanes = (LaneBits)((1u << cap::kLanes) - 1);
LaneBits ownSong(const FindsIn& in) { return in.ownSong ? kAllLanes : 0; }
LaneBits ownCard(const FindsIn& in) { return in.ownCard ? kAllLanes : 0; }
LaneBits swapped(const FindsIn& in) { return in.swapped ? kAllLanes : 0; }
LaneBits keptSound(const FindsIn& in) { return in.kept; }
LaneBits tappedIn(const FindsIn& in) {
    return lanesWhere(
        [&](int l) { return in.tapped >> l & 1 && heardFrom(in.pj.grounds[in.ground].lanes[l]) == SRC_STEPS; });
}
LaneBits backAgain(const FindsIn& in) { return in.redone ? kAllLanes : 0; }
LaneBits bent(const FindsIn& in) { return in.bent ? kAllLanes : 0; }

struct Sum {   // FNV-1a
    uint32_t h = 2166136261u;
    void add(const void* p, size_t n) {
        for (const uint8_t* b = static_cast<const uint8_t*>(p); n--; ++b) h = (h ^ *b) * 16777619u;
    }
};
uint32_t sumOf(const Ground& g, int lane) {
    Sum s;
    s.add(&g.lanes[lane].len, sizeof(g.lanes[lane].len));
    s.add(&stepAt(g, lane, 0), sizeof(StepCore) * g.lanes[lane].len);
    for (int i = 0; i < g.nLocks; ++i)
        if (g.locks[i].pos >= stepPos(lane, 0) && g.locks[i].pos < stepPos(lane + 1, 0))
            s.add(&g.locks[i], sizeof(StepLock));
    return s.h;
}
uint32_t rowOf(const Project& pj) {
    Sum s;
    s.add(pj.row, sizeof(pj.row[0]) * pj.rowLen);
    return s.h;
}

constexpr int kBar = cap::kStepsPerBar, kBeat = cap::kStepsPerBeat;

}   // namespace

using R = FindRow;
// Names and hints may change; an id may not.
const FindRow kFindRows[kFinds] = {
    {1, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "LIGHTHOUSE", "Let a World turn one of your knobs.", "MOD",
     moved},
    {2, FindPlace::Beach, R::Hand, R::AsItIsLetGo, kBeat, "KITE", "Hold TEMP, bend some knobs, let go.", nullptr, bent},
    {3, FindPlace::Beach, R::Hand, R::AsItLasts, 0, "SAILBOAT", "Throw a lane into the echo.", "FX", echoed},
    {4, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "TURTLE", "Put CHORUS on something slow.", "FX", slowChorus},
    {5, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "BUOY", "Play a lane on the MODAL engine.", "SOUNDS",
     onEngine<core::unit::Modal>},
    {6, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "JELLYFISH", "Play a lane on the FM engine.", "SOUNDS",
     onEngine<core::unit::Fm>},
    {7, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "SANDCASTLE", "Give a lane to Sandpile.", "WORLD",
     givenTo<core::unit::Sandpile>},
    {8, FindPlace::Beach, R::Kept, R::AsItLasts, kBar, "FERN", "Record a sound and play it back.", "REC", ownTake},
    {9, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "BELLS", "Give a lane to Ringing.", "WORLD",
     givenTo<core::unit::Ringing>},
    {10, FindPlace::Village, R::Hand, R::AsItLasts, kBar, "BRIDGE", "Print what a World played. Change it.", "STEPS",
     rewritten},
    {11, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "WINDMILL", "Have two Worlds play at once.", "WORLD",
     together},
    {12, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "LAST BUS", "Give a lane to Traffic.", "WORLD",
     givenTo<core::unit::Traffic>},
    {13, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "WHEAT", "Play a lane on the GRAIN engine.", "SOUNDS",
     onEngine<core::unit::Grain>},
    {14, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "WASHING", "Play a lane on the STRING engine.", "SOUNDS",
     onEngine<core::unit::String>},
    {15, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "RUG", "Give a lane to Loom.", "WORLD",
     givenTo<core::unit::Loom>},
    {16, FindPlace::Village, R::Kept, R::AsItLasts, kBar, "LUCKY DIP", "Give a lane to Tombola.", "WORLD",
     givenTo<core::unit::Tombola>},
    {17, FindPlace::Woods, R::Kept, R::AsItLasts, kBar, "OWL", "Give a lane to Owls.", "WORLD",
     givenTo<core::unit::Owls>},
    {18, FindPlace::Woods, R::Hand, R::AsItLasts, 0, "SWING", "Undo something, then bring it back.", nullptr,
     backAgain},
    {19, FindPlace::Woods, R::Kept, R::AsItLasts, kBar, "FIREFLIES", "Give a lane to Fireflies.", "WORLD",
     givenTo<core::unit::Fireflies>},
    {20, FindPlace::Woods, R::Hand, R::AsItLasts, kBar, "TENT", "Keep a sound you made.", "EXCITE", keptSound},
    {21, FindPlace::Woods, R::Hand, R::AsItLasts, kBar, "CAMPFIRE", "Play a beat you tapped in yourself.", "STEPS",
     tappedIn},
    {22, FindPlace::Woods, R::Kept, R::AsItLasts, 2 * kBar, "MILO", "Turn MISCHIEF up. Leave it there.", "WORLD",
     mischievous},
    {23, FindPlace::Woods, R::Kept, R::AsItLasts, kBar, "FROG", "Give two lanes different lengths.", "STEPS",
     otherLength},
    {24, FindPlace::Woods, R::Kept, R::AsItLasts, kBeat, "FOX", "Borrow a chord from the other scale.", "HARMONY",
     borrowing},
    {25, FindPlace::Lake, R::Kept, R::AsItLasts, kBar, "LIGHTS", "Play a lane on the PRISM engine.", "SOUNDS",
     onEngine<core::unit::Prism>},
    {26, FindPlace::Lake, R::Kept, R::AsItLasts, kBar, "STARS", "Give a lane to Constellation.", "WORLD",
     givenTo<core::unit::Constellation>},
    {27, FindPlace::Lake, R::Hand, R::AsTheSongEnds, 0, "MOON", "Play a song of yours to its end.", "SONG", ownSong},
    {28, FindPlace::Lake, R::Kept, R::AsItLasts, kBar, "CABIN", "Play a lane on the METAL engine.", "SOUNDS",
     onEngine<core::unit::Metal>},
    {29, FindPlace::Lake, R::Kept, R::AsItLasts, kBar, "STONES", "Give a lane to Aftershock.", "WORLD",
     givenTo<core::unit::Aftershock>},
    {30, FindPlace::Lake, R::Hand, R::AsItLasts, kBar, "TELESCOPE", "Make a card of your own, and play it.", "HAND",
     ownCard},
    {31, FindPlace::Lake, R::Kept, R::AsItLasts, kBar, "BALLOON", "Give one step a knob of its own.", "STEPS", locked},
    {32, FindPlace::Lake, R::Hand, R::AsItLasts, kBar, "HARE", "Swap the whole kit while it plays.", "SOUNDS", swapped},
};

int Finds::at(uint8_t id) const {
    for (int i = 0; i < n_; ++i)
        if (kept_[i].id == id) return i;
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

void Finds::turnsUp(int row, const char* song) {
    if (!keep(kFindRows[row].id, song)) return;
    untold_ |= 1u << row;
    due_ = true;
}

void Finds::rests() {
    for (Going& g : going_) g = Going{};
    for (auto& bar : hits_)
        for (uint8_t& h : bar) h = 0;
    bar_ = step_ = -1;
}

void Finds::songCame(const Project& pj, const SampleLib& lib) {
    printGround_ = tapGround_ = -1;
    saved_ = 0;
    redone_ = swapped_ = false;
    rewritten_ = 0;
    rowGiven_ = rowOf(pj);
    for (int g = 0; g < cap::kGrounds; ++g) groundCame(pj, lib, g);
}

void Finds::groundCame(const Project& pj, const SampleLib& lib, int ground) {
    // Any part may turn slow, so what counts as given is the CHORUS alone.
    FindsIn in{pj, lib};
    in.sparse = in.played = (LaneBits)~0u;
    in.ground = ground;
    borrowGiven_[ground] = 0;
    for (int s = 0; s < cap::kChordSlots; ++s)
        if (pj.grounds[ground].prog.slots[s].flags & kSlotBorrow)
            borrowGiven_[ground] = (uint16_t)(borrowGiven_[ground] | 1u << s);
    for (int r = 0; r < kFinds; ++r)
        given_[ground][r] = kFindRows[r].when == FindRow::Kept ? kFindRows[r].lanes(in) : 0;
    rests();
}

void Finds::printed(const Project& pj, int ground, int lane) {
    printGround_ = (int8_t)ground;
    printLane_ = (int8_t)lane;
    printSum_ = sumOf(pj.grounds[ground], lane);
    rewritten_ = 0;
}

void Finds::tapped(int ground, int pos, bool on) {
    if (ground != tapGround_) {
        tapGround_ = (int8_t)ground;
        for (uint64_t& t : taps_) t = 0;
    }
    uint64_t& t = taps_[pos / cap::kMaxSteps];
    const uint64_t bit = (uint64_t)1 << pos % cap::kMaxSteps;
    t = on ? t | bit : t & ~bit;
}

void Finds::undone(const Project& pj, bool again) {
    redone_ = again;
    if (printGround_ >= 0 &&
        (heardFrom(pj.grounds[printGround_].lanes[printLane_]) != SRC_STEPS ||
         sumOf(pj.grounds[printGround_], printLane_) != printSum_))
        printGround_ = -1;
}

void Finds::tick(const FindsIn& now, const Transport& tp, bool heard) {
    const int32_t step = tp.gstep;
    if (tp.songEnds != songEnds_) {
        songEnds_ = tp.songEnds;
        FindsIn in = now;
        in.ownSong = now.ownSong || rowOf(now.pj) != rowGiven_;
        for (int r = 0; heard && r < kFinds; ++r)
            if (kFindRows[r].end == FindRow::AsTheSongEnds && kFindRows[r].lanes(in)) turnsUp(r, now.pj.name);
    }
    if (!heard || !tp.playing || step < 0 || tp.playGen != playGen_) {
        playGen_ = tp.playGen;
        rests();
        for (int l = 0; l < cap::kLanes; ++l) hitAt_[l] = tp.hitAtMs[l];
        return;
    }
    LaneBits struck = 0;
    const bool looks = step != step_;   // once a step is enough for what reads a lane's steps
    step_ = step;
    if (const int32_t bar = step / kBar; bar != bar_) {
        for (int l = 0; l < cap::kLanes; ++l) {
            hits_[1][l] = bar == bar_ + 1 ? hits_[0][l] : 0;
            hits_[0][l] = 0;
        }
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
    in.sparse =
        lanesWhere([&](int l) { return hits_[1][l] && hits_[1][l] <= kSparseHits && hits_[0][l] <= kSparseHits; });
    in.played = lanesWhere([&](int l) { return hits_[0][l] || hits_[1][l]; });
    if (looks && printGround_ >= 0) {
        const Ground& g = in.pj.grounds[printGround_];
        rewritten_ = heardFrom(g.lanes[printLane_]) == SRC_STEPS && sumOf(g, printLane_) != printSum_
            ? (LaneBits)(1u << printLane_)
            : 0;
    }
    in.kept = saved_;
    in.redone = redone_;
    in.swapped = swapped_ && !kitPending(tp.kit);
    in.tapped =
        in.ground == tapGround_ ? lanesWhere([&](int l) { return __builtin_popcountll(taps_[l]) >= kBeatTaps; }) : 0;
    in.borrowed =
        (tp.chordFlags & (kChordBorrow | kChordTurn)) == kChordBorrow && !(borrowGiven_[in.ground] >> tp.chordSlot & 1);
    in.rewritten = in.ground == printGround_ ? rewritten_ : 0;
    // Then what a lane does may be the song's doing.
    const bool songs = tp.songKit.on || (tp.songPlaying && (tp.knobs.n || tp.cards.any()));
    for (int s = 0; s < kTableSlots; ++s) in.ownCard |= !tp.songPlaying && isMinted(tp.cards.idAt((CardSlot)s));
    for (int r = 0; r < kFinds; ++r) {
        const FindRow& row = kFindRows[r];
        if (row.end == FindRow::AsTheSongEnds || at(row.id) >= 0) continue;
        Going& g = going_[r];
        LaneBits does;
        if (row.when == FindRow::Hand) does = row.lanes(in);
        else {   // once a step
            if (looks) says_[r] = songs ? 0 : (LaneBits)(row.lanes(in) & ~given_[in.ground][r]);
            does = says_[r];
        }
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
        if (won) {
            turnsUp(r, in.pj.name);
            g = Going{};
        }
    }
}

int Finds::tell() {
    for (int r = 0; r < kFinds; ++r)
        if (untold(r)) {
            untold_ &= ~(1u << r);
            return r;
        }
    return -1;
}

void Finds::print(Str<kText>& o) const {
    o.clear();
    for (int i = 0; i < n_; ++i) o.num(kept_[i].id).ch(' ').add(kept_[i].song).ch('\n');
}

void Finds::parse(const char* t) {
    constexpr int kMostId = 255;   // a byte
    while (*t) {
        int id = 0;
        for (; *t >= '0' && *t <= '9' && id <= kMostId; ++t) id = id * 10 + (*t - '0');
        // another build's id too: it is written back
        if (*t == ' ' && id > 0 && id <= kMostId) keep((uint8_t)id, t + 1);
        while (*t && *t++ != '\n') {}
    }
}

}   // namespace app
