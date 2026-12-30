// UNDO covers every change: whatever a key, lane key or knob does on any page and face, one UNDO brings back every byte
// and one REDO every byte again, and the look right after the input saw all of it (app/Undo.h, `wide`).
#include <memory>
#include <random>
#include <vector>

#include "ScreenStates.h"
#include "app/Deck.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {

// Leaves out what the device works out or moves by itself.
struct State {
    Project pj;
    CardTable cards;
    explicit State(const Rig& r) : pj(*r.pj), cards(r.tp.cards) {
        pj.idle = pj.ampHeld = 0;
        memset(pj.loops, 0, sizeof(pj.loops));
        for (int s = 0; s < kTableSlots; ++s)
            memset((uint8_t*)&cards + cards.stepsAt((CardSlot)s), 0, sizeof(uint32_t));
        cards.moved = cards.swapped = 0;
        cards.drumsLanded = cards.replayLanded = 0;   // word to the sequencer, which does not run here to take it
    }
    bool operator==(const State& o) const {
        return !memcmp(&pj, &o.pj, sizeof(pj)) && !memcmp(&cards, &o.cards, sizeof(cards));
    }
    std::string differs(const State& o) const {
        const uint8_t *a = (const uint8_t*)&pj, *b = (const uint8_t*)&o.pj;
        for (size_t i = 0; i < sizeof(pj); ++i)
            if (a[i] != b[i]) {
                const size_t g = offsetof(Project, grounds), s = offsetof(Project, sounds);
                if (i >= g && i < offsetof(Project, slices))
                    return "Ground " + std::to_string((i - g) / sizeof(Ground)) + " byte " +
                        std::to_string((i - g) % sizeof(Ground));
                if (i >= s && i < offsetof(Project, fx))
                    return "sound " + std::to_string((i - s) / sizeof(Sound)) + " byte " +
                        std::to_string((i - s) % sizeof(Sound));
                return "byte " + std::to_string(i);
            }
        return memcmp(&cards, &o.cards, sizeof(cards)) ? "the cards" : "nothing";
    }
};
using Snap = std::unique_ptr<State>;
Snap snap(const Rig& r) { return Snap(new State(r)); }

void blocks(Rig& r, int n) {
    for (int b = 0; b < n; ++b) {
        if (r.seq) r.seq->process(128, r.sv.now);
        if (b % 8 == 7) r.sv.now += 21;
        r.ui->tick();
    }
}
void rest(Rig& r) {
    if (r.tp.playing) blocks(r, 40 * 8);
    else
        for (int i = 0; i < 60; ++i) {
            r.sv.now += 20;
            r.ui->tick();
        }
}
void undo(Rig& r) {
    r.key(Key::SongK);
    if (r.ui->asking()) {
        r.sv.now += 500;
        r.key(Key::SongK);
    }
}
void redo(Rig& r) { r.shiftKey(Key::SongK); }

enum Lane { Synth, Sampler, OnPhrase, kLaneKinds };
bool song = false;
void prepare(Rig& r, int lane, bool playing) {
    static Kit staged;   // a kit waits for its bar while playing
    r.tp.kit.staged = &staged;
    dealDemo(*r.pj);
    r.sv.readsWork = false;
    handDeal(r);
    if (song) {
        r.pj->rowLen = r.pj->nRowEvents = 0;
        for (int i = 0; i < 2; ++i) rowSlotInsert(*r.pj, i, 1 - i);
        rowEventAdd(*r.pj, 0, 4, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
        r.pj->grounds[1].bars = 2;
    }
    r.sv.saveSlot(0, *r.pj);
    r.ui->startedOn({(int16_t)0, false});
    if (lane == OnPhrase) phraseLane(r, 1);
    int at = 0;
    if (lane == Sampler)
        for (int i = 0; i < kLanes; ++i)
            if (r.ui->isSamplerPart(i)) at = i;
    r.ui->keyDown(Key::Shift);
    r.ui->layerDown(at);
    r.ui->layerUp(at);
    r.ui->keyUp(Key::Shift);
    if (playing) r.play(8);
    r.ui->undoing().start();
}
bool open(Rig& r, int place, int face) {
    const ViewRow& row = viewOf((Place)place);
    if (!r.openFace(row, face)) return false;
    if ((Place)place == Place::Memory)
        for (int i = 0; i < 40 && r.ui->slot() < 0; ++i) r.ui->turn(4, 1);
    return true;
}

// `ground`: count only the Ground to play next.
bool waits(Rig& r, bool ground = false) {
    if (r.tp.nextPat >= 0) return true;
    if (ground) return false;
    r.tp.due.take(r.tp.landings);
    bool any = false;
    r.tp.due.each([&](const core::Landing& l) { any = any || canCallOff(l.kind); });
    return any;
}
int changed = 0, inputs = 0, waited = 0;
template <class Fn>
void once(int lane, bool playing, int place, int face, bool shift, const std::string& what, Fn&& input) {
    Rig r;
    prepare(r, lane, playing);
    if (!open(r, place, face)) return;
    r.sv.now += 2000;
    rest(r);
    const std::string name = std::string(viewOf((Place)place).name) + " " + std::to_string(face + 1) +
        (playing ? ", playing" : "") + (shift ? ", SHIFT" : "") + ", lane kind " + std::to_string(lane) + ", " + what;
    const Snap before = snap(r);
    const int had = r.ui->undoing().undos(), late = r.ui->undoing().late();
    if (shift) r.ui->keyDown(Key::Shift);
    input(r);
    if (shift) r.ui->keyUp(Key::Shift);
    if (playing) {
        r.ui->tick();
        if (waits(r)) {   // UNDO before its line: what waits goes, and never lands
            ++waited;
            Rig w;
            prepare(w, lane, playing);
            open(w, place, face);
            w.sv.now += 2000;
            rest(w);
            const Snap was = snap(w);
            if (shift) w.ui->keyDown(Key::Shift);
            input(w);
            if (shift) w.ui->keyUp(Key::Shift);
            w.key(Key::SongK);
            ok(w.ui->toast() &&
                   !strncmp(w.ui->toast(), w.tp.nextPat < 0 && waits(r, true) ? "STAYING ON" : "CALLED OFF", 10),
               name + ": UNDO before its line says " + (w.ui->toast() ? w.ui->toast() : ""));
            blocks(w, 800);
            ok(*snap(w) == *was, name + ": UNDO before its line leaves " + snap(w)->differs(*was));
        }
        if (waits(r)) blocks(r, 800);
    }
    rest(r);
    ++inputs;
    const Snap after = snap(r);
    ok(r.ui->undoing().late() == late, name + ": the look after it missed some of it");
    const int n = r.ui->undoing().undos() - had;
    if (*after == *before) {
        ok(n <= 1, name + ": no change, " + std::to_string(n) + " gestures");
        return;
    }
    ++changed;
    // (a kit on its line leaves its tags at the press: Undo::besidePost takes them back in the same UNDO, held below)
    ok(n == 1 || (n == 2 && playing && what == "key " + std::to_string((int)Key::Ok) && r.ui->browseKits()),
       name + ": one gesture, not " + std::to_string(n));
    undo(r);
    const Snap back = snap(r);
    ok(*back == *before,
       name + ": UNDO leaves " + back->differs(*before) + " (" + (r.ui->toast() ? r.ui->toast() : "") + ")");
    redo(r);
    const Snap again = snap(r);
    ok(*again == *after || playing, name + ": REDO leaves " + again->differs(*after));
}

// Pages that may do something else on a sampler's or a phrase's lane.
bool ofLane(Place p) {
    return p != Place::World && p != Place::Fx && p != Place::Deck && p != Place::Song && p != Place::Finds &&
        p != Place::Memory && p != Place::Info && p != Place::Movers;
}
void everyInput() {
    for (int lane = 0; lane < kLaneKinds; ++lane)
        for (int playing = 0; playing < 2; ++playing)
            for (int v = 0; v < (int)Place::Count; ++v)
                for (int f = 0; f < 2 * kFacesPerKey; ++f) {
                    {
                        Rig r;
                        prepare(r, lane, false);
                        if (!viewOf((Place)v).built || !open(r, v, f)) continue;
                    }
                    if (lane != Synth && !ofLane((Place)v)) continue;
                    song = (Place)v == Place::Song;   // (an empty one has nothing to turn)
                    for (int sh = 0; sh < 2; ++sh) {
                        for (int e = 0; e < 8; ++e)
                            for (int d : {-2, 3})
                                once(lane, playing, v, f, sh,
                                     "knob " + std::to_string(e) + (d < 0 ? " left" : " right"),
                                     [&](Rig& r) { r.ui->turn(e, d); });
                        for (int k = 0; k < (int)Key::Count; ++k) {
                            const Key key = (Key)k;
                            // (what stops, starts, undoes, or belongs to the card is told apart below)
                            if (key == Key::Shift || key == Key::SongK || key == Key::Play || key == Key::Stop ||
                                (key == Key::Ok && (sh || (Place)v == Place::Memory)))
                                continue;
                            if (key == Key::Clear && (Place)v == Place::Memory) continue;
                            once(lane, playing, v, f, sh, "key " + std::to_string(k), [&](Rig& r) { r.key(key); });
                        }
                        for (int i = 0; i < kLanes; ++i)
                            once(lane, playing, v, f, sh, "lane key " + std::to_string(i + 1), [&](Rig& r) {
                                r.ui->layerDown(i);
                                r.ui->layerUp(i);
                            });
                        for (int i = 0; i < cap::kHandSlots; ++i)
                            once(lane, playing, v, f, sh, "HAND " + std::to_string(i + 1), [&](Rig& r) {
                                r.ui->keyDown(Key::Glob);
                                r.ui->layerDown(i);
                                r.ui->layerUp(i);
                                r.ui->keyUp(Key::Glob);
                            });
                    }
                }
    song = false;
    printf("%d inputs, %d changed the song, %d waited for a line\n", inputs, changed, waited);
}

// Whatever is added to the song.
void everyByte() {
    for (int late = 0; late < 2; ++late) {
        std::unique_ptr<Project> pj(new Project), was(new Project);
        std::unique_ptr<Transport> tp(new Transport);
        makeDemo(*pj);
        EngineControl engine;
        Undo u(*pj, *tp, engine);
        memcpy((void*)was.get(), pj.get(), sizeof(Project));
        u.begin(0);
        if (!late) u.name("ALL", true);
        uint8_t* b = (uint8_t*)pj.get();
        const auto own = [](size_t i) {
            return (i >= offsetof(Project, idle) && i < offsetof(Project, sounds)) ||
                (i >= offsetof(Project, loops) && i < offsetof(Project, phrases));
        };
        for (size_t i = 0; i < sizeof(Project); ++i)
            if (!own(i)) b[i] = (uint8_t)~b[i];
        for (uint32_t t = 0; t < 5000; t += 5) u.tick(t);
        ok(u.undos() == 1, "the whole song turned over is one gesture, not " + std::to_string(u.undos()));
        u.ready();
        u.undo();
        ok(!memcmp(was.get(), pj.get(), sizeof(Project)), "and one UNDO brings all of it back");
        u.redo();
        size_t left = 0;
        for (size_t i = 0; i < sizeof(Project); ++i)
            left += !own(i) && b[i] != (uint8_t) ~((const uint8_t*)was.get())[i];
        ok(left == 0, "REDO turns all of it over again, but " + std::to_string(left) + " bytes");
    }
}

// The device cuts a sample by itself after an UNDO: every map is one song's or the other's, never half of each.
void cutsWhole() {
    // as a cut is: even places, few settings, so many bytes of two are the same
    const auto cut = [](SliceMap& m, int sample, int n, uint32_t frames, std::mt19937& rng) {
        memset(&m, 0, sizeof m);
        m.sample = (int16_t)sample;
        m.count = (uint8_t)n;
        m.frames = frames;
        for (int i = 0; i < n; ++i)
            m.s[i] = Slice{frames / (uint32_t)n * (uint32_t)i, 0, (uint8_t)(rng() % 4 ? 127 : 90),
                           (uint8_t)(rng() % 8 ? 0 : SLICE_REVERSE), 0};
    };
    static constexpr int kCuts[] = {4, 8, 16, 32};
    int torn = 0, runs = 0;
    for (uint32_t seed = 0; seed < 400; ++seed) {
        std::mt19937 rng(seed);
        // over: the cut comes to the later of the two, with a later gesture undone
        const bool song = seed & 1, over = seed & 2;
        std::unique_ptr<Project> pj(new Project), a(new Project), b(new Project);
        std::unique_ptr<Transport> tp(new Transport);
        makeDemo(*pj);
        for (SliceMap& m : pj->slices) {
            memset(&m, 0, sizeof m);
            m.sample = -1;
        }
        for (int k = 0; k < (int)(rng() % 4); ++k)
            cut(pj->slices[k], 10 + k, kCuts[rng() % 4], 48000u << rng() % 3, rng);
        EngineControl engine;
        Undo u(*pj, *tp, engine);
        const auto done = [&] {
            for (uint32_t t = 0; t < 2000; t += 5) u.tick(t);
        };
        *a = *pj;
        u.begin(0);
        if (song) {
            u.leaves(0);
            for (SliceMap& m : pj->slices) {
                memset(&m, 0, sizeof m);
                m.sample = -1;
            }
            for (int k = 0; k < (int)(rng() % 4); ++k)
                cut(pj->slices[k], 20 + k, kCuts[rng() % 4], 48000u << rng() % 3, rng);
        }
        const int at = song ? (int)(rng() % 5) : (int)(rng() % 4);
        if (!song) cut(pj->slices[at], 30, kCuts[rng() % 4], 48000u << rng() % 3, rng);
        ++pj->bpm;
        u.name("THIS", true, song ? Undo::Kind::Song : Undo::Kind::Edit);
        done();
        *b = *pj;
        if (over) {
            u.begin(10000);
            ++pj->key;
            u.name("THAT", true);
            done();
        }
        u.ready();
        u.undo();
        Project& now = over ? *b : *a;
        ok(!memcmp(pj->slices, now.slices, sizeof pj->slices), "(UNDO)");
        u.follows();
        cut(pj->slices[at], 40, kCuts[rng() % 4], 48000u << rng() % 3, rng);
        u.workedOut(pj->slices[at]);
        now.slices[at] = pj->slices[at];
        done();
        ok(u.redos() == 1, "the cut ends no REDO");
        const auto same = [&](const Project& as) {
            ++runs;
            torn += memcmp(pj->slices, as.slices, sizeof as.slices) != 0;
        };
        for (int round = 0; round < 2; ++round) {
            u.ready();
            if (over) u.undo();
            else u.redo();
            same(over ? *a : *b);
            u.ready();
            if (over) u.redo();
            else u.undo();
            same(now);
        }
    }
    // The device cuts before UNDO has found the first byte of what was just done.
    for (int song = 0; song < 2; ++song) {
        std::unique_ptr<Project> pj(new Project), a(new Project);
        std::unique_ptr<Transport> tp(new Transport);
        std::mt19937 rng(7);
        makeDemo(*pj);
        EngineControl engine;
        Undo u(*pj, *tp, engine);
        const auto done = [&] {
            for (uint32_t t = 0; t < 2000; t += 5) u.tick(t);
        };
        u.begin(0);
        ++pj->bpm;
        u.name("BEFORE", true);
        done();
        u.ready();
        u.undo();
        *a = *pj;
        u.begin(10000);
        if (song) u.leaves(0);
        cut(pj->slices[1], 20, 16, 96000, rng);
        ++pj->key;
        u.name("THIS", true, song ? Undo::Kind::Song : Undo::Kind::Edit);
        u.follows();
        cut(pj->slices[0], 30, 8, 48000, rng);
        u.workedOut(pj->slices[0]);
        const std::unique_ptr<Project> b(new Project(*pj));
        done();
        u.ready();
        u.undo();
        ok(!memcmp(pj->slices, a->slices, sizeof a->slices) && pj->key == a->key,
           std::string(song ? "a song" : "an edit") + " cut before it was looked at: UNDO takes the cut back with it");
        u.redo();
        ok(!memcmp(pj->slices, b->slices, sizeof b->slices), "and REDO brings it again");
    }
    // The cut takes another sample's map: what is redone may play that one, so it ends REDO.
    for (int song = 0; song < 2; ++song) {
        std::unique_ptr<Project> pj(new Project);
        std::unique_ptr<Transport> tp(new Transport);
        std::mt19937 rng(9);
        makeDemo(*pj);
        for (int k = 0; k < kSliceMaps; ++k) cut(pj->slices[k], 10 + k, 8, 48000, rng);
        EngineControl engine;
        Undo u(*pj, *tp, engine);
        const auto done = [&] {
            for (uint32_t t = 0; t < 2000; t += 5) u.tick(t);
        };
        const std::unique_ptr<Project> a(new Project(*pj));
        for (int g = 0; g < 2; ++g) {
            u.begin(10000u * (uint32_t)g);
            ++pj->bpm;
            u.name("THIS", true, song ? Undo::Kind::Song : Undo::Kind::Edit);
            done();
        }
        u.ready();
        u.undo();
        u.follows();
        cut(pj->slices[3], 40, 16, 96000, rng);
        u.workedOut(pj->slices[3], true);
        done();
        ok(u.redos() == song, song ? "a song can still come again" : "a cut over another sample's ends REDO");
        u.ready();
        if (song) u.redo();
        else u.undo();
        ok(!memcmp(pj->slices, a->slices, sizeof a->slices), "and the map it took is as it was");
    }
    ok(!torn,
       "a cut made after UNDO leaves the maps on its other side whole: " + std::to_string(torn) + " of " +
           std::to_string(runs) + " came back torn");
}

// `states`: the song after each gesture, as the journal counts them.
void session(uint32_t seed, bool playing) {
    std::mt19937 rng(seed);
    const auto r1 = [&](int n) { return (int)(rng() % (uint32_t)n); };
    Rig r;
    song = seed % 2;
    prepare(r, r1(kLaneKinds), playing);
    song = false;
    std::vector<Snap> states;
    rest(r);
    states.push_back(snap(r));
    const std::string name = "session " + std::to_string(seed) + (playing ? ", playing" : "");
    for (int i = 0; i < 120 && fails < 40; ++i) {
        const int had = r.ui->undoing().undos();
        const uint8_t moved = r.tp.cards.moved;
        const int what = r1(10);
        const bool shift = r1(4) == 0;
        if (what < 5) {
            if (shift) r.ui->keyDown(Key::Shift);
            const int e = r1(8);
            for (int k = r1(6); k >= 0; --k) r.ui->turn(e, r1(7) - 3);
        } else if (what < 7) {
            if (shift) r.ui->keyDown(Key::Shift);
            const int l = r1(kLanes);
            r.ui->layerDown(l);
            r.ui->layerUp(l);
        } else if (what < 8) {
            r.ui->keyDown(Key::Glob);
            const int l = r1(cap::kHandSlots);
            r.ui->layerDown(l);
            r.ui->layerUp(l);
            r.ui->keyUp(Key::Glob);
        } else if (what < 9) {
            r.ui->keyDown(Key::StepK);
            r.ui->turn(r1(8), 3);
            blocks(r, 20);
            r.ui->turn(r1(8), -3);
            r.ui->keyUp(Key::StepK);
        } else {
            static constexpr Key kKeys[] = {Key::Osc1,  Key::Osc2, Key::Sub,   Key::Flt1, Key::Flt2,
                                            Key::Grit,  Key::ModK, Key::Mixer, Key::Info, Key::Lane,
                                            Key::Right, Key::Glob, Key::Add,   Key::Copy, Key::Paste,
                                            Key::Clear, Key::Mute, Key::PartK, Key::Ok};
            if (shift) r.ui->keyDown(Key::Shift);
            r.key(kKeys[r1((int)(sizeof(kKeys) / sizeof(kKeys[0])))]);
        }
        if (r.ui->shift()) r.ui->keyUp(Key::Shift);
        if (r.ui->exporting()) r.key(Key::Stop);   // three bars on EXPORT: the keys wait for it
        if (r.ui->mode() == Mode::Save) r.key(Key::Lane);   // naming a preset: the keys are letters
        if (playing) blocks(r, 800);
        rest(r);
        const int n = r.ui->undoing().undos() - had;
        const Snap now = snap(r);
        // a save gives the song its name, and no UNDO takes that back
        if (n == 0 && states.back() && memcmp(now->pj.name, states.back()->pj.name, sizeof(now->pj.name)))
            for (Snap& was : states)
                if (was) memcpy(was->pj.name, now->pj.name, sizeof(now->pj.name));
        // it goes with the gesture before
        if (n > 0 && r.tp.cards.moved != moved && states.size() > 1) states.back() = nullptr;
        // only the last is known
        if (n > 0)
            for (int k = 0; k < n; ++k) states.push_back(k == n - 1 ? snap(r) : nullptr);
        else states.back() = snap(r);
    }
    if (playing) r.key(Key::Stop);
    rest(r);
    states.back() = snap(r);
    const int n = r.ui->undoing().undos();
    ok(!r.ui->undoing().late(),
       name + ": an edit did not say that it is wide, and the look after it missed some of it");
    ok(n + 1 == (int)states.size(),
       name + ": " + std::to_string(n) + " gestures for " + std::to_string(states.size()) + " states");
    if (n + 1 != (int)states.size()) return;
    for (int i = n - 1; i >= 0; --i) {
        undo(r);
        const Snap s = snap(r);
        if (states[(size_t)i])
            ok(*s == *states[(size_t)i],
               name + ": UNDO to " + std::to_string(i) + " of " + std::to_string(n) + " leaves " +
                   s->differs(*states[(size_t)i]));
    }
    undo(r);
    ok(*snap(r) == *states[0], name + ": nothing before the first");
    for (int i = 1; i <= n; ++i) {
        redo(r);
        const Snap s = snap(r);
        if (states[(size_t)i])
            ok(*s == *states[(size_t)i],
               name + ": REDO to " + std::to_string(i) + " of " + std::to_string(n) + " leaves " +
                   s->differs(*states[(size_t)i]));
    }
}

// A song row's mutes are nobody's gesture.
void songRow() {
    Rig r;
    prepare(r, 0, false);
    Project& pj = *r.pj;
    pj.grounds[0].bars = 1;
    pj.grounds[0].fitted = 0;   // longer lanes: it stays at one bar
    pj.rowLen = pj.nRowEvents = 0;
    rowSlotInsert(pj, 0, 0);
    pj.row[0].times = 2;
    pj.rowLoop = 1;
    const int lane = 3;
    pj.sounds[lane].mute = 0;
    rowEventAdd(pj, 0, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)lane, 0, 0});
    rowEventAdd(pj, 0, 16, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)lane, 0, 1});
    r.ui->undoing().start();
    r.sv.now += 2000;
    rest(r);
    r.play(0);
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;   // as PLAY on the ROW face starts it
    const int master = pj.master;
    int flips = 0;
    bool turned = false;
    for (int k = 0, was = 0; k < 200; ++k) {
        blocks(r, 40);
        const int m = laneMuted(pj, r.tp, lane);
        flips += m != was;
        was = m;
        if (flips == 1 && !turned) {
            r.ui->turn(3, -4);
            turned = true;
        }
    }
    rest(r);
    ok(flips > 3 && turned && pj.master != master,
       "(the row muted and unmuted the lane " + std::to_string(flips) + " times)");
    ok(r.ui->undoing().undos() == 1, "its mutes are no gestures: " + std::to_string(r.ui->undoing().undos()));
    r.key(Key::Stop);
    rest(r);
    const int mute = pj.sounds[lane].mute;
    undo(r);
    ok(pj.master == master && pj.sounds[lane].mute == mute,
       "UNDO brings MAIN back and leaves the lane as the song has it");
}

// UNDO of a knob the card also moved takes both back, so nothing the card added is left in the value.
void songCard() {
    Rig r;
    prepare(r, 0, false);
    Project& pj = *r.pj;
    r.tp.cards = CardTable{};
    pj.grounds[0].bars = 1;
    pj.grounds[0].fitted = 0;   // longer lanes: it stays at one bar
    pj.rowLen = pj.nRowEvents = 0;
    rowSlotInsert(pj, 0, 0);
    pj.row[0].times = 16;
    const uint16_t id = cardId("D07");   // Deep Water
    const CardDef* d = deckCard(id);
    rowEventAdd(pj, 0, 32, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id});
    const std::unique_ptr<Project> home(new Project(pj));
    int lane = -1;
    {
        CardTable t;
        t.land(*home, id, CardCtx{0, 0, nullptr});
        for (int l = 0; l < kSounds && lane < 0; ++l)
            if (home->sounds[l].colour[d->fx(0).index] != pj.sounds[l].colour[d->fx(0).index]) lane = l;
    }
    ok(lane >= 0 && d->fx(0).what == CardDo::Offset,
       "(the card moves a COLOUR knob of lane " + std::to_string(lane + 1) + ")");
    int16_t& value = pj.sounds[lane < 0 ? 0 : lane].colour[d->fx(0).index];
    r.ui->undoing().start();
    r.sv.now += 2000;
    rest(r);
    r.play(0);
    r.tp.startRow = 0;
    r.tp.songPlaying = 1;
    const int was = value;
    blocks(r, 200);
    r.ui->undoing().begin(r.sv.now);
    r.ui->undoing().name("KNOB");
    value = (int16_t)(was - 3);
    rest(r);
    for (int k = 0; k < 300 && !r.tp.cards.any(); ++k) blocks(r, 40);
    rest(r);
    const int both = value;
    ok(r.tp.cards.idAt(d->slot) == id && both != was - 3,
       "(the song has landed its card on the value the hand turned: " + std::to_string(was) + ", " +
           std::to_string(was - 3) + ", " + std::to_string(both) + ")");
    ok(r.ui->undoing().undos() == 1, "a card the song lands is no gesture: " + std::to_string(r.ui->undoing().undos()));
    r.key(Key::Stop);
    rest(r);
    undo(r);
    ok(value == was && !r.tp.cards.any(),
       "UNDO of the turn: the knob at its old value, the card off, nothing of the card's left in it: " +
           std::to_string(value));
    redo(r);
    ok(value == both && r.tp.cards.idAt(d->slot) == id, "REDO: both back: " + std::to_string(value));
}

// At every moment of the panel's look at the song, with engine locks in a Ground that is not playing.
void kitLands() {
    for (int late = 0; late < 40; ++late) {
        Rig r;
        prepare(r, 0, false);
        Project& pj = *r.pj;
        pj.grounds[1] = pj.grounds[0];
        for (int l = 0; l < kLanes && pj.grounds[1].nLocks < 64; ++l)
            for (int s = 0; s < 16; ++s) setLock(pj.grounds[1], stepPos(l, s), 1, 1);
        r.ui->undoing().start();
        r.play(8);
        r.openRow(viewOf(Place::Kits));
        for (int i = 0; i < kFactoryKitCount && r.ui->browse().kitAt(r.ui->browseIdx()) != 2; ++i) r.key(Key::Right);
        const auto run = [&](int n) {   // a look between every third block, so a kit lands inside a look too
            for (int b = 0; b < n; ++b) {
                r.seq->process(32, r.sv.now);
                if (b % 30 == 29) r.sv.now += 22;
                if (b % 3 == 2) r.ui->tick();
            }
        };
        run(1400 + late * 53);
        const Snap was = snap(r);
        r.ui->keyDown(Key::Ok);
        run(40);
        r.ui->keyUp(Key::Ok);
        run(40);
        run(6000);
        const Snap landed = snap(r);
        ok(memcmp(was->pj.sounds, landed->pj.sounds, sizeof(was->pj.sounds)) && landed->pj.grounds[1].nLocks < 64,
           "(a kit landed, and took the locks of the engines that went)");
        undo(r);
        const Snap back = snap(r);
        ok(*back == *was,
           std::string("a kit on the bar, ") + std::to_string(late) + ": one UNDO leaves " + back->differs(*was) +
               " (" + (r.ui->toast() ? r.ui->toast() : "") + ")");
    }
}

// The look finds the mute and the turn at once: one UNDO takes both, and its name says both.
void landsInATurn() {
    int both = 0;
    for (int early = 0; early < 12; ++early) {
        Rig r;
        prepare(r, 0, true);
        r.ui->keyDown(Key::Mute);
        r.ui->layerDown(6);
        r.ui->layerUp(6);
        r.ui->keyUp(Key::Mute);
        blocks(r, early * 16);
        const uint8_t mute = r.pj->sounds[6].mute;
        for (int i = 0; i < 400 && r.pj->sounds[6].mute == mute; ++i) {
            r.ui->turn(7, i & 1 ? 1 : -1);
            blocks(r, 2);
        }
        for (int i = 0; i < 12; ++i) {
            r.ui->turn(7, -1);
            blocks(r, 2);
        }
        rest(r);
        ok(r.pj->sounds[6].mute != mute, "(the mute landed)");
        undo(r);
        const std::string said = r.ui->toast() ? r.ui->toast() : "";
        const bool back = r.pj->sounds[6].mute == mute, named = said.find("LANE 7") != std::string::npos;
        ok(back == named,
           "a mute that lands in a turn: UNDO " + std::string(back ? "took it back" : "left it") + " and said " + said);
        both += back && said.find("LEVEL") != std::string::npos;
    }
    ok(both, "one UNDO took back a knob and a mute together, and named both");
}

}   // namespace

int main() {
    landsInATurn();
    kitLands();
    songRow();
    songCard();
    everyByte();
    cutsWhole();
    everyInput();
    for (uint32_t s = 1; s <= 40; ++s) session(s, s & 1);
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
