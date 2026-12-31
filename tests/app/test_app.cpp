// The panel on the app core: keys, knobs, song, card and UNDO. Screen checks: test_screen.cpp.
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

#include <algorithm>
#include <memory>
#include <set>
#include <string>
#include <map>
#include <vector>

#include "core/capacity/Hand.h"
#include "SaveTo.h"
#include "CardLib.h"
#include "PresetHost.h"
#include "HostServices.h"
#include "ToRow.h"
#include "app/SongNames.h"
#include "app/KnobWords.h"
#include "app/LaneNotes.h"
#include "app/StepNote.h"
#include "app/Starters.h"
#include "app/CostBridge.h"
#include "engines/Points.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "app/MidiMap.h"
#include "app/Mint.h"
#include "app/Model.h"
#include "app/OldAmp.h"
#include "app/Harmony.h"
#include "app/Roles.h"
#include "engines/ColourParams.h"
#include "engines/Bow.h"
#include "engines/Live.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Prism.h"
#include "app/ProjectFile.h"
#include "app/Looper.h"
#include "app/SampleCache.h"
#include "app/SampleLib.h"
#include "app/MidiExport.h"
#include "app/Sequencer.h"
#include "app/Slicer.h"
#include "app/Theory.h"
#include "app/Performers.h"
#include "app/Ui.h"
#include "app/PhraseBank.h"
#include "gfx/Frost.h"
#include "gfx/Canvas.h"
#include "gfx/Screen.h"
#include "gfx/pages/Page.h"
#include "worlds/Registry.h"
#include "LaneEd.h"
#include "app/Toasts.h"
#include "app/Deck.h"
#include "app/FxParams.h"
#include <functional>

using namespace app;
using namespace laneed;

static bool trig(const LaneEd& l, int i, bool fill) { return stepPlays(l.g, l.lane, i, fill); }
static bool baseHit(const LaneEd& l, int i, bool fill) {   // FILL held: hits doubled
    const LaneHead& h = l.h;
    if (heardFrom(h) != SRC_EUCLID || !h.len) return false;
    const int k = fill ? (h.euK * 2 < h.len ? h.euK * 2 : h.len) : h.euK;
    return euclidHit(h.len, k, h.euR, i % h.len);
}
// a card preset's values, its COLOUR thrown away
static bool presetValues(int16_t v[cap::kSoundParams], int id) {
    int16_t colour[cap::kColourParams] = {};
    return applyPresetSound(presetEngine(id), v, colour, id);
}
// An engine's face by its page's name (Views.h), on the place that has it; -1: none
static int enginePage(const char* name, UnitId engine = core::unit::Prism) {
    for (Place p : {Place::Excite, Place::Body, Place::Colour})
        for (int i = 0; i < facesOf(p, engine); ++i)
            if (strcmp(faceOf(p, engine, i).name, name) == 0) return faceOf(p, engine, i).page;
    return -1;
}
static bool isSampler(const Project& pj, int s) { return pj.sounds[s].engine == core::unit::Sampler; }
static bool isIdlePart(const Project& pj, int s) { return (pj.idle >> s) & 1; }
static void refreshIdleParts(Project& pj, uint32_t busy = 0) { refreshIdle(pj, busy); }
static bool laneHasContent(Project& pj, int ground, int lane) {
    const Ground& g = pj.grounds[ground];
    const LaneHead& h = g.lanes[lane];
    if (heardFrom(h) == SRC_EUCLID && h.euK > 0) return true;
    for (int i = 0; i < kMaxSteps; ++i)
        if (stepOn(stepAt(g, lane, i))) return true;
    return isSampler(pj, lane) && laneEd(pj, ground, lane).smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC;
}
static bool laneHasContent(const LaneEd& l) { return laneHasContent(l.pj, (int)(&l.g - l.pj.grounds), l.lane); }
static int usedPatterns(Project& pj) {
    int n = 0;
    for (int g = 0; g < kGrounds; ++g) {
        bool used = false;
        for (int l = 0; l < kLanes; ++l) used = used || laneHasContent(pj, g, l);
        n += used;
    }
    return n;
}

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) {
        ++fails;
        printf("FAIL %s\n", m.c_str());
    }
}
static int cardPresets() {
    int n = 0;
    for (int k = 0; k < presetCount(); ++k) {
        const int id = presetIdAt(k);
        n += presetIdOk(id);
    }
    return n;
}
// an effect knob's run-time lock key (255: none)
static uint8_t fxk(int view, int i) { return (uint8_t)fxLockKey(view, i); }

struct Rec : NoteSink {
    struct On {
        int part, pattern, lane, pitch;
        float vel;
        int nLocks;
        Lock locks[kLocksPerStep];
        uint64_t at;
        int slice = -1, sliceRev = 0;
    };
    struct Off {
        int part, handle, pitch;
        uint64_t at;
    };
    std::vector<On> ons;
    std::vector<Off> offs;
    const Sequencer* seq = nullptr;
    std::vector<int> pitchOf;   // every note gets its own handle
    LockShelf<kLanes * 4> shelf;   // the starts' sound locks, as the instrument keeps them
    uint8_t reserveAhead(int lane, const Lock* locks, int n) override { return shelf.reserve(lane, locks, n); }
    void releaseAhead(uint8_t h) override { shelf.release(h); }
    int32_t noteOn(const NoteStart& n, int offset) override {
        On o{n.part, n.pattern, n.lane, n.pitch, n.vel01, 0, {}, seq->sampleClock() + offset};
        o.nLocks = shelf.take(n.ahead, o.locks);
        o.slice = n.slice;
        o.sliceRev = n.sliceRev;
        ons.push_back(o);
        pitchOf.push_back(n.pitch);
        return (int32_t)pitchOf.size() - 1;
    }
    void noteOff(int part, int32_t handle, int offset) override {
        offs.push_back({part, handle, pitchOf[handle], seq->sampleClock() + offset});
    }
    struct Fx {
        bool set;
        int lane, part, n;
        Lock locks[kLocksPerStep];
        uint32_t token;
        uint64_t at;
    };
    std::vector<Fx> fxs;
    int releaseAll = 0;
    // the token of each lane's set that has not been let go, as the instrument holds it
    uint32_t activeTok[kLanes] = {};
    int active() const {
        int n = 0;
        for (uint32_t k : activeTok) n += k != 0;
        return n;
    }
    void fxSet(int lane, int part, const Lock* l, int n, uint32_t token, int offset) override {
        activeTok[lane] = token;
        Fx f{true, lane, part, n, {}, token, seq->sampleClock() + offset};
        for (int i = 0; i < n; ++i) f.locks[i] = l[i];
        fxs.push_back(f);
    }
    void fxRelease(int lane, uint32_t token, int offset) override {
        if (activeTok[lane] == token) activeTok[lane] = 0;
        fxs.push_back({false, lane, 0, 0, {}, token, seq->sampleClock() + offset});
    }
    void fxReleaseAll() override {
        ++releaseAll;
        for (uint32_t& k : activeTok) k = 0;
    }
};

// Synthesized once for the run, which is slow; every Rig's library points at this read-only audio.
static const SampleLib& factorySamples() {
    static std::vector<int16_t> store(kFactoryFrames);
    static const SampleLib* const made = [] {
        SampleLib* l = new SampleLib;
        buildFactorySamples(*l, store.data(), store.size());
        return l;
    }();
    return *made;
}

struct Rig {
    Project* pj = new Project;
    Project away{};
    Transport tp;
    SampleLib* lib = new SampleLib(factorySamples());
    HostServices sv;
    Ui* ui;
    Rec rec;
    Sequencer* seq;
    Rig() {
        makeDefaultProject(*pj);
        ui = new Ui(*pj, tp, *lib, sv);
        seq = new Sequencer(*pj, tp, rec);
        rec.seq = seq;
    }
    ~Rig() {
        delete seq;
        delete ui;
        delete lib;
        delete pj;
    }
    void key(Key k) {
        ui->keyDown(k);
        ui->keyUp(k);
    }
    // C or P held, and three bars: the thing the page marks
    void marked(Key k) {
        ui->keyDown(k);
        if (k == Key::Add) {
            sv.now += 400;
            ui->tick();
        }
        key(Key::Ok);
        ui->keyUp(k);
        sv.now += 200;
        ui->tick();
    }
    // the small ring asks, and again empties the lane
    void clears() {
        key(Key::Clear);
        sv.now += 200;
        key(Key::Clear);
    }
    void shiftKey(Key k) {
        ui->keyDown(Key::Shift);
        key(k);
        ui->keyUp(Key::Shift);
    }
    void home() { key(Key::Lane); }
    // Bounded: a face that never comes is a failed check, not a hang
    // with the cursor's step picked: the knobs are its own
    void step(int notes = 0) {
        house(notes);
        const_cast<StepMode&>(ui->stepMode()).pick(ui->cursor());
    }
    // NOTES, or STEPS with the lane keys its steps
    void house(int notes) {
        if (notes) {
            if (ui->mode() != Mode::Notes) key(Key::Osc2);
        } else {
            if (ui->mode() != Mode::Step) key(Key::Sub);
            if (ui->keysAre() != KeysAre::Steps) shiftKey(Key::Sub);
        }
    }
    void noteKeys() {
        house(1);
        if (ui->keysAre() != KeysAre::Notes) shiftKey(Key::Osc2);
    }
    void card(int i) {
        ui->keyDown(Key::Glob);
        tap(i);
        ui->keyUp(Key::Glob);
    }
    void chordKeys() {
        if (!ui->onChords()) key(Key::Info);
        if (ui->keysAre() != KeysAre::Chords) shiftKey(Key::Info);
    }
    void page(int pg) {
        const Place p = placeOfSoundPage(pg, ui->project().sounds[ui->sel()].engine);
        if (p == Place::Count) return;
        if (ui->place() != p) key(viewOf(p).key);
        for (int i = 0; i < kFacesPerKey && ui->page() != pg; ++i) key(Key::Right);
    }
    void fx() {
        if (ui->mode() != Mode::Fx) key(Key::ModK);
    }
    void mix() {
        if (ui->mode() != Mode::Mixer) key(Key::Mixer);
    }
    // okLoad, undoes: the press and, where it asks, its second
    void memory(int slot = 0) {
        if (ui->mode() != Mode::ProjectM) key(Key::File);
        toRow(*ui, slot);
    }
    void again(Key k, bool shift) {
        if (!ui->asking()) return;
        sv.now += 420;
        if (shift) shiftKey(k);
        else key(k);
    }
    void okLoad() {
        sv.now += 1000;   // straight after a save three bars does nothing
        const int s = ui->slot();
        memory(s);
        key(Key::Ok);
        again(Key::Ok, false);
        memory(s);
    }
    void undoes() {
        key(Key::SongK);
        again(Key::SongK, false);
    }
    void saves() {
        shiftKey(Key::Ok);
        again(Key::Ok, true);
    }
    // MIDI's CABLES
    void info() {
        if (!ui->onCables()) shiftKey(Key::File);
    }
    void harmony() {
        if (ui->place() != Place::Info) key(Key::Info);
    }
    void file() { key(Key::PartK); }
    // the older tests' keys: STEP's cycled its faces, a sound key opened its page
    // MIX, on one of the pages beside it
    void mixPage(int page) {   // the page's own, nine dots with it for everything's half, then the arrows
        const MixPages::Run run = MixPages::runOf(page);
        if (ui->mode() != Mode::Mixer || ui->mixPages().run().first != run.first) {
            const Key k = viewOf(run.key).key;
            if (page >= MixPages::Filter) shiftKey(k);
            else key(k);
        }
        while (ui->mixPages().page() != page) key(Key::Right);
    }
    // on a synth lane the engine's face of that name (its place's first if it has none)
    void soundKey(Key k) {
        static const struct {
            Key k;
            const char* synth;
            Place at;
            int8_t sampler;
        } kOld[] = {{Key::Osc1, "OSC", Place::Excite, PG_SMP},    {Key::Osc2, "OSC", Place::Excite, PG_SLC},
                    {Key::Sub, "OSC", Place::Excite, PG_LOOP},    {Key::Flt1, "FILTER", Place::Body, PG_SFLT},
                    {Key::Flt2, "FILTER", Place::Body, -1},       {Key::Grit, "COLOUR", Place::Colour, PG_GRIT},
                    {Key::Amp, "ENVELOPE", Place::Body, PG_SAMP}, {Key::ModK, "LFO", Place::Colour, -1}};
        for (const auto& o : kOld) {
            if (o.k != k) continue;
            const UnitId e = ui->project().sounds[ui->sel()].engine;
            const int named = enginePage(o.synth, e);
            const int pg = ui->isSamplerPart(ui->sel()) ? o.sampler : named >= 0 ? named : faceOf(o.at, e, 0).page;
            if (pg < 0) return;
            // the key again: home (back, with a lock open)
            if (ui->mode() == Mode::Sound && ui->page() == pg) key(viewOf(ui->place()).key);
            else page(pg);
        }
    }
    // as a step held past a tap leaves it
    void pickStep(int i) {
        ui->ps.stepPage = i / 8;
        const_cast<StepMode&>(ui->stepMode()).pick(i);
    }
    void tap(int i) {
        ui->layerDown(i);
        ui->layerUp(i);
    }
    // whatever the keys are
    void laneOn(int i) {
        if (ui->mode() == Mode::Notes && ui->keysAre() == KeysAre::Notes) {
            shiftKey(Key::Osc2);
            tap(i);
            shiftKey(Key::Osc2);
            return;
        }
        ui->keyDown(Key::Shift);
        tap(i);
        ui->keyUp(Key::Shift);
    }
    void hold(int i, uint32_t ms) {
        ui->layerDown(i);
        sv.now += ms;
        ui->tick();
        ui->layerUp(i);
    }
    // a step's key held and a page's pressed
    void lockStep(int i, Key page) {
        ui->layerDown(i);
        key(page);
        ui->layerUp(i);
    }
    // PATTERN waits until the hand rests; a test of the wait turns `ui` itself
    void turn(int e, int n) {
        for (int k = 0; k < (n > 0 ? n : -n); ++k) ui->turn(e, n > 0 ? 1 : -1);
        if (ui->mode() == Mode::Step && e == 0) rests();
    }
    void rests() {
        sv.now += 200;
        ui->tick();
    }
    void toPhrase() {
        for (int k = 0; k < 4; ++k) ui->turn(0, -1);
        for (int k = 0; k < 2; ++k) ui->turn(0, 1);
        rests();
    }
    // HAND's LANDS
    void lands(core::LandGrid to) {
        key(Key::Glob);
        for (int i = 0; i < 9 && ui->lands() != to; ++i) {
            sv.now += 300;
            farTurn(7, to < ui->lands() ? -1 : 1);
        }
        key(Key::Glob);
    }
    void farTurn(int e, int n) {
        ui->keyDown(Key::Spare);
        turn(e, n);
        ui->keyUp(Key::Spare);
    }
    LaneEd ln() { return laneEd(*pj, tp.pat, ui->sel()); }
    LaneEd lane(int i) { return laneEd(*pj, tp.pat, i); }
    std::string val(int i) {
        Cell c[8];
        ui->settle();
        ui->cells(c);
        return std::string(c[i].value.c_str()) + (c[i].dest.empty() ? "" : std::string(" ") + c[i].dest.c_str());
    }
    std::string label(int i) {
        Cell c[8];
        ui->settle();
        ui->cells(c);
        return c[i].label.c_str();
    }
    Cell cell(int i) {
        Cell c[8];
        ui->settle();
        ui->cells(c);
        return c[i];
    }
    std::string toast() {
        const char* t = ui->toast();
        return t ? t : "";
    }
    std::string labels(int from) {
        std::string s;
        for (int i = from; i < from + 4; ++i) s += (i > from ? "," : "") + label(i);
        return s;
    }
    void run(int blocks) {
        for (int b = 0; b < blocks; ++b) seq->process(32, sv.now);
    }
};

static bool has(const std::string& s, const char* t) { return s.find(t) != std::string::npos; }
static std::string euStr(int n, int k, int r) {
    std::string s;
    for (int i = 0; i < n; ++i) s += euclidHit(n, k, r, i) ? 'x' : '.';
    return s;
}

// app/EventQueue.h against a plain sorted list
template <int kNear>
static void testEventQueue() {
    struct E {
        uint64_t at;
        uint32_t seq;
        int id;
    };
    using Queue = EventQueue<E, 16, kNear>;
    static Queue q;
    std::vector<E> ref;
    auto place = [&](const E& e) {
        ref.insert(
            std::upper_bound(ref.begin(), ref.end(), e, [](const E& a, const E& b) { return Queue::before(a, b); }), e);
    };
    uint32_t r = 12345, seq = 0;
    int id = 0;
    bool same = true, bounded = true;
    for (int n = 0; n < 20000; ++n) {
        r = r * 1664525u + 1013904223u;
        const int op = (int)(r >> 28);
        if (op < 7 && !q.full()) {   // times collide often, to work the tie order
            E* const e = q.take();
            *e = E{(r >> 8) % 12, 0, id++};
            q.enter(e);
            place(E{e->at, seq++, e->id});
        } else if (op < 11 && q.count() > 0) {
            same = same && q.top().id == ref.front().id;
            E* const e = q.pop();
            same = same && e->id == ref.front().id;
            ref.erase(ref.begin());
            if (op == 10) {   // a start becoming its own end: the same event, entered again as the newest
                e->at += 3;
                q.enter(e);
                place(E{e->at, seq++, e->id});
            } else {
                q.give(e);
            }
        } else if (op < 13 && q.count() > 0) {   // a full queue's drop: any heap position
            const int i = (int)((r >> 4) % (uint32_t)q.count());
            const int gone = q.at(i).id;
            q.removeAt(i);
            ref.erase(std::find_if(ref.begin(), ref.end(), [&](const E& e) { return e.id == gone; }));
        } else if (op == 13) {   // a tempo change: times move in place, seq stays
            for (int i = 0; i < q.count(); ++i) q.at(i).at = (q.at(i).at * 7 + (uint64_t)q.at(i).id) % 12;
            q.reorder();
            std::vector<E> old;
            old.swap(ref);
            for (E e : old) {
                e.at = (e.at * 7 + (uint64_t)e.id) % 12;
                place(e);
            }
        } else if (op == 14) {   // STOP: some kept, renumbered in heap order
            ref.clear();
            q.sift([&](E& e) {
                if (!(e.id & 1)) return false;
                e.at /= 2;
                place(E{e.at, seq++, e.id});
                return true;
            });
        }
        same = same && q.count() == (int)ref.size() && (ref.empty() || q.top().id == ref.front().id);
        bounded = bounded && q.count() <= 16;
    }
    while (q.count() > 0) {
        E* const e = q.pop();
        same = same && e->id == ref.front().id;
        ref.erase(ref.begin());
        q.give(e);
    }
    ok(same && ref.empty(),
       "the event queue gives events back by time, equal times in the order they went in, through pushes, drops, retimes and STOP");
    ok(bounded && id > 16 * 100, "its events are reused: far more events went through than it holds");
    // after a burst that used every event, a few take the near ones again
    std::vector<E*> all;
    for (int i = 0; i < 16; ++i) all.push_back(q.take());
    for (int i = 0; i < 16; ++i) q.give(all[(size_t)(i * 7 % 16)]);
    bool near = true;
    for (int i = 0; i < kNear; ++i) near = near && q.isNear(q.take());
    ok(near, "an event in fast memory is used before one that isn't");
}

// The song row plays (app/Row.h): slot by slot, changes on their steps, to its end or round again.
static void testRowPlays() {
    struct Line {
        int pat, row, left, mute;
    };
    const auto setUp = [](Rig& r) {
        makeNewProject(*r.pj);
        r.pj->grounds[0].bars = 1;
        r.pj->grounds[1].bars = 2;
        r.pj->grounds[2].bars = 1;
        rowSlotInsert(*r.pj, 0, 0);
        rowSlotInsert(*r.pj, 1, 1);
        r.pj->row[0].times = 2;
        rowEventAdd(*r.pj, 0, 16, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 1});
        rowEventAdd(*r.pj, 1, 0, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 3, 0, 0});
    };
    const auto play = [](Rig& r, int startRow = -1) {
        r.tp.pat = 5;   // not the row's first Ground: the row decides
        r.tp.pstep = 0;
        r.tp.gstep = -1;
        r.tp.startRow = (int8_t)startRow;
        r.tp.songPlaying = 1;
        r.tp.playGen = r.tp.playGen + 1;
        r.tp.playing = 1;
    };
    // one line per step played; `at` is called with the step just read. The transport names the next step's Ground and
    // slot once a pass's last step is read, so a line takes them as they stood before it.
    const auto run = [](Rig& r, int steps, const std::function<void(int)>& at = nullptr) {
        std::vector<Line> v;
        int seen = r.tp.gstep;
        const int first = seen;
        Line before{r.tp.pat, r.tp.playRow, r.tp.repLeft, 0};
        for (int b = 0; b < 400000 && (int)v.size() < steps && (r.tp.playing || seen == first); ++b) {
            r.run(1);
            if (r.tp.gstep != seen && r.tp.gstep >= 0) {
                seen = r.tp.gstep;
                // PLAY: the row has just named its first slot
                if (seen == 0) before = Line{r.tp.pat, r.tp.playRow, r.tp.repLeft, 0};
                v.push_back(Line{before.pat, before.row, before.left, (uint8_t)laneMuted(*r.pj, r.tp, 3)});
                before = Line{r.tp.pat, r.tp.playRow, r.tp.repLeft, 0};
                if (at) at(seen);
            }
        }
        return v;
    };
    const auto all = [](const std::vector<Line>& v, int from, int to, Line want) {
        if ((int)v.size() < to) return false;
        for (int i = from; i < to; ++i)
            if (v[i].pat != want.pat || v[i].row != want.row || v[i].left != want.left || v[i].mute != want.mute)
                return false;
        return true;
    };
    {
        Rig r;
        setUp(r);
        play(r);
        const std::vector<Line> v = run(r, 1000);
        ok(v.size() == 64, "a row that stops plays 1 + 1 + 2 bars and ends: " + std::to_string(v.size()) + " steps");
        ok(all(v, 0, 16, Line{0, 0, 2, 0}), "slot 1 is Ground 1, two times to go, whatever Ground was on show");
        ok(all(v, 16, 32, Line{0, 0, 1, 1}),
           "its second time: one to go, and the mute placed there has landed on its first step");
        ok(all(v, 32, 64, Line{1, 1, 1, 0}), "slot 2 is Ground 2, and its unmute landed with its first step");
        ok(!r.tp.playing && !r.tp.songPlaying && r.tp.songEnds == 1, "then the song has ended, and says so");
    }
    {
        Rig r;
        setUp(r);
        r.pj->rowLoop = 1;
        play(r);
        const std::vector<Line> v = run(r, 64 + 32);
        ok(v.size() == 96 && all(v, 64, 80, Line{0, 0, 2, 0}) && all(v, 80, 96, Line{0, 0, 1, 1}) && r.tp.playing &&
               !r.tp.songEnds,
           "a row that loops goes round: slot 1 again, and its changes again");
    }
    {
        Rig r;
        setUp(r);
        play(r, 1);
        const std::vector<Line> v = run(r, 1000);
        ok(v.size() == 32 && all(v, 0, 32, Line{1, 1, 1, 0}),
           "started from slot 2 (the cursor on the ROW face), it plays from there to the end");
    }
    {
        Rig r;
        setUp(r);
        play(r);
        const std::vector<Line> v = run(r, 1000, [&](int g) {
            if (g == 5) r.tp.nextPat = 2;
        });
        ok(v.size() == 80 && all(v, 16, 32, Line{2, 0, 2, 0}),
           "a Ground queued by hand plays once at the wrap, and none of the row's changes land in it");
        ok(all(v, 32, 48, Line{0, 0, 1, 1}) && all(v, 48, 80, Line{1, 1, 1, 0}),
           "then the row goes on from where it was: slot 1's second time, then slot 2");
    }
    {
        Rig r;
        setUp(r);
        play(r);
        const std::vector<Line> v = run(r, 1000, [&](int g) {
            if (g == 3) r.tp.jumpTo = 1;
        });
        ok(v.size() == 48 && all(v, 0, 16, Line{0, 0, 2, 0}) && all(v, 16, 48, Line{1, 1, 1, 0}) && r.tp.jumpTo == -1,
           "a slot picked while it plays comes at the wrap");
    }
    {
        Rig r;
        makeNewProject(*r.pj);
        play(r);
        const std::vector<Line> v = run(r, 40);
        ok(v.size() == 40 && !r.tp.songPlaying && all(v, 0, 40, Line{5, 0, 0, 0}),
           "no row: PLAY loops the Ground on show and the panel is told there is no song");
    }
    {   // through a hand's door (Sequencer::landOne)
        Rig r;
        setUp(r);
        r.pj->sounds[0].engine = core::unit::Drum;
        laneEd(*r.pj, 0, 0).st[0].ov = 1;
        rowEventAdd(*r.pj, 0, 8, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, cardId("D07")});
        play(r);
        run(r, 8);
        ok(!r.tp.cards.any(), "a card placed on step 9 of the slot is not down before it");
        run(r, 1);
        ok(r.tp.cards.idAt(CardSlot::What) == cardId("D07"), "and lands on its step, as a hand's would");
    }
}

static std::vector<uint16_t> frameOf(Rig& r);
// PLAY here plays the song from the slot under the cursor; anywhere else it loops the Ground on show.
static void testRowFace() {
    Rig r;
    makeNewProject(*r.pj);
    r.shiftKey(Key::Lane);
    ok(r.ui->mode() == Mode::Song && r.label(0) == "GROUND" && r.label(1) == "TIMES" && r.label(2) == "LOOP" &&
           r.cell(0).dis,
       "nine dots and L open SONG; an empty song greys the slot's knobs: " + r.labels(0));
    r.turn(0, 1);
    ok(has(r.toast(), "ADD A SLOT FIRST") && !r.pj->rowLen, "and turning one says why: " + r.toast());
    r.tp.pat = 3;
    r.key(Key::Ok);
    ok(r.pj->rowLen == 1 && r.pj->row[0].ground == 3 && r.pj->row[0].times == 1 && r.ui->rowCursor() == 0,
       "OK starts the song with the Ground on show: " + r.toast());
    r.turn(1, 2);
    r.turn(0, -2);
    ok(r.pj->row[0].times == 3 && r.pj->row[0].ground == 1 && r.val(0) == "G2" && r.val(1) == "x3",
       "GROUND and TIMES turn the picked slot: " + r.val(0) + " " + r.val(1));
    r.key(Key::Ok);
    ok(r.pj->rowLen == 2 && r.ui->rowCursor() == 1 && r.pj->row[1].ground == 1 && r.pj->row[1].times == 3,
       "OK puts a copy of the slot in after it, and the cursor goes to it");
    r.turn(0, 4);
    r.turn(1, -9);
    ok(r.pj->row[1].ground == 5 && r.pj->row[1].times == 1 && r.pj->row[0].ground == 1,
       "the knobs are the new slot's, clamped");
    r.turn(2, 1);
    ok(r.pj->rowLoop == 1 && r.val(2) == "ON", "LOOP is the row's");
    r.turn(2, -1);
    r.key(Key::Left);
    ok(r.ui->rowCursor() == 0, "the left arrow picks the slot before");
    r.key(Key::Left);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.ui->rowCursor() == 1, "the arrows stop at the ends");
    r.ui->keyDown(Key::Lane);
    r.tap(8);
    r.tap(9);
    r.ui->keyUp(Key::Lane);
    ok(r.ui->mode() == Mode::Song && r.pj->rowLen == 3 && r.pj->row[1].ground == 8 && r.pj->row[2].ground == 9 &&
           r.pj->row[2].times == 1,
       "the ring held, lane keys 9 and 10 type Grounds 9 and 10: over the slot picked, then a new one after the end; letting go leaves the page open");
    r.key(Key::Left);
    r.key(Key::Left);
    r.key(Key::Left);
    r.marked(Key::Clear);
    ok(r.pj->rowLen == 2 && r.pj->row[0].ground == 8 && r.ui->rowCursor() == 0 && has(r.toast(), "SLOT 1 REMOVED"),
       "the small ring removes the slot picked: " + r.toast());
    r.key(Key::SongK);
    ok(r.pj->rowLen == 3 && r.pj->row[0].ground == 1 && has(r.toast(), "UNDONE: SLOT 1 REMOVED"),
       "UNDO brings the removed slot back: " + r.toast());
    r.marked(Key::Clear);
    ok(r.pj->rowLen == 2 && r.pj->row[0].ground == 8, "and it can go again");
    {   // OK deals a Starter onto the picked slot's Ground only
        ok(r.label(3) == "NEXT PART" && r.val(3) == kNextPartNames[0],
           "the fourth knob rests on NEXT PART, CHORUS: " + r.val(3));
        for (int i = 0; i < kNextParts; ++i) {
            r.sv.now += 200;
            r.turn(3, 1);
        }
        ok(r.label(3) == "STARTER" && r.val(3) == kStarters[0].name, "past the parts it is STARTER: " + r.val(3));
        r.turn(3, 2);
        r.turn(3, -1);
        ok(r.val(3) == kStarters[1].name, "it scrolls the Starters by name: " + r.val(3));
        const int g = r.pj->row[r.ui->rowCursor()].ground;
        const std::unique_ptr<Project> was(new Project(*r.pj));
        r.key(Key::Ok);
        Str<32> want;
        want.add("GROUND ").num(g + 1).add(" IS ").add(kStarters[1].name);
        ok(r.pj->rowLen == was->rowLen && has(r.toast(), want.c_str()),
           "three bars deal it and add no slot: " + r.toast());
        ok(r.pj->grounds[g].bpm == kStarters[1].bpm && r.pj->grounds[g].bars == kStarters[1].bars &&
               memcmp(&r.pj->grounds[g], &was->grounds[g], sizeof(Ground)) != 0,
           "that Ground is the Starter's");
        bool others = true;
        for (int i = 0; i < kGrounds; ++i)
            others = others && (i == g || !memcmp(&r.pj->grounds[i], &was->grounds[i], sizeof(Ground)));
        ok(others && !memcmp(r.pj->sounds, was->sounds, sizeof was->sounds) &&
               !memcmp(r.pj->hand, was->hand, sizeof was->hand) && r.pj->key == was->key && r.pj->scale == was->scale &&
               r.pj->kit == was->kit,
           "no other Ground, and not the sounds, the hand, the key, the scale or the kit");
        r.key(Key::SongK);
        ok(!memcmp(&r.pj->grounds[g], &was->grounds[g], sizeof(Ground)) && has(r.toast(), "UNDONE"),
           "UNDO brings the Ground back: " + r.toast());
    }
    {   // OK deals a Round: the song alone, the same for the same number
        const std::unique_ptr<Project> was(new Project(*r.pj)), first(new Project);
        for (int l = 0; l < 4; ++l) {
            r.pj->sounds[l].engine = core::unit::Drum;
            laneEd(*r.pj, 0, l).st[l * 2].ov = 1;
        }
        *was = *r.pj;
        r.ui->undoing().start();
        const auto song = [](const Project& a, const Project& b) {
            return a.rowLen == b.rowLen && a.nRowEvents == b.nRowEvents && !memcmp(a.row, b.row, sizeof a.row) &&
                !memcmp(a.rowEvents, b.rowEvents, sizeof a.rowEvents);
        };
        ok(r.label(7) == "ROUND" && r.val(7) == "1", "the last knob is ROUND: " + r.val(7));
        r.turn(7, 6);
        ok(r.val(7) == "7" && song(*r.pj, *was) && !r.ui->rowRound(), "turning it only picks: " + r.val(7));
        r.key(Key::Ok);
        ok(r.pj->rowLen >= 7 && r.pj->nRowEvents && has(r.toast(), "ROUND 7 DEALT") && r.ui->rowRound() == 7 &&
               r.ui->rowCursor() == 0,
           "three bars deal it: " + r.toast());
        *first = *r.pj;
        rowCopy(*first, *was);
        ok(!memcmp((const void*)first.get(), (const void*)was.get(), sizeof(Project)), "only the song has changed");
        *first = *r.pj;
        r.turn(0, r.pj->row[0].ground ? -1 : 1);
        ok(!r.ui->rowRound(), "edited, it is the player's song and no Round any more");
        r.key(Key::SongK);
        ok(r.ui->rowRound() == 7, "and the edit undone, it is Round 7 again");
        r.key(Key::SongK);
        ok(song(*r.pj, *was) && has(r.toast(), "UNDONE: ROUND 7"), "UNDO brings the old song back: " + r.toast());
        r.turn(7, 1);
        r.turn(7, -1);
        r.key(Key::Ok);
        ok(song(*r.pj, *first), "the same number deals the same song");
        r.key(Key::SongK);
        r.tp.playing = 1;
        r.turn(7, 1);
        r.turn(7, -1);
        r.key(Key::Ok);
        ok(song(*r.pj, *first) && r.ui->waiting().round == 7,
           "while a Ground plays it is dealt for the bar line (test_round_live.cpp): " + r.toast());
        r.key(Key::SongK);
        ok(song(*r.pj, *was), "and UNDO before the line");
        r.tp.playing = 0;
    }
    // something to play
    for (int g = 0; g < kGrounds; ++g) {
        r.pj->sounds[0].engine = core::unit::Drum;
        laneEd(*r.pj, g, 0).st[0].ov = 1;
    }
    r.key(Key::Right);
    r.key(Key::Play);
    ok(r.tp.playing && r.tp.songPlaying && r.tp.startRow == 1 && has(r.toast(), "SONG FROM SLOT 2"),
       "PLAY on ROW plays the song from the slot picked: " + r.toast());
    r.run(4);
    ok(r.tp.pat == 9 && r.tp.playRow == 1, "and the sequencer is on that slot's Ground");
    r.key(Key::Lane);
    {   // the pill: HOME's frame differs from the same frame with the song off
        r.sv.now += 2000;
        r.ui->tick();   // (once the message has gone, which stands there first)
        const std::vector<uint16_t> song = frameOf(r);
        r.tp.songPlaying = 0;
        r.ui->tick();
        const std::vector<uint16_t> loop = frameOf(r);
        r.tp.songPlaying = 1;
        r.ui->tick();
        int rows = 0;
        for (int y = 0; y < gfx::kHeight; ++y)
            rows += memcmp(&song[(size_t)y * gfx::kWidth], &loop[(size_t)y * gfx::kWidth],
                           sizeof(uint16_t) * gfx::kWidth) != 0;
        ok(rows > 4 && rows < 40,
           "HOME's pill says SONG 2 while the song plays: " + std::to_string(rows) + " rows differ");
    }
    r.shiftKey(Key::Lane);
    {
        LaneHead& h = r.pj->grounds[9].lanes[2];
        const LaneHead was = h;
        h.over = 1;
        h.world = 0;
        r.pj->grounds[9].worlds[0].type = core::unit::Fireflies;
        HitRing ring;
        r.sv.ring = &ring;
        ring.restart();
        ring.mark(8, 8);
        r.ui->tick();
        const std::vector<uint16_t> thread = frameOf(r);
        ring.keep(2, 4 * cap::kTicksPerStep, 9, 0, 100, 16, kNoStep);
        r.ui->tick();
        const std::vector<uint16_t> hole = frameOf(r);
        int px = 0;
        for (size_t i = 0; i < hole.size(); ++i) px += hole[i] != thread[i];
        ok(px > 60 && px < 200,
           "a world's hit punches one hole in the sheet being played: " + std::to_string(px) + " pixels");
        h = was;
        r.pj->grounds[9].worlds[0].type = core::kNoUnit;
        r.sv.ring = nullptr;
    }
    r.ui->keyDown(Key::Lane);
    r.tap(2);
    r.ui->keyUp(Key::Lane);
    ok(r.pj->row[1].ground == 9 && has(r.toast(), "STOP FIRST"),
       "playing, the ring and a lane key rewrite nothing: " + r.toast());
    {
        const std::unique_ptr<Project> was(new Project(*r.pj));
        r.turn(3, 1);
        r.key(Key::Ok);   // (the cursor is on slot 2, which is playing)
        ok(!memcmp(&r.pj->grounds[9], &was->grounds[9], sizeof(Ground)) && has(r.toast(), "STOP FIRST"),
           "a Starter is not dealt onto the Ground that is playing: " + r.toast());
        r.key(Key::Left);
        r.turn(3, -1);
        const int g = r.pj->row[0].ground;
        r.key(Key::Ok);
        ok(g != r.tp.pat && memcmp(&r.pj->grounds[g], &was->grounds[g], sizeof(Ground)) != 0 && r.tp.playing,
           "but onto another slot's Ground it is, and the song plays on: " + r.toast());
        r.key(Key::Right);
    }
    r.key(Key::Play);
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "the ring goes home");
    r.key(Key::Play);
    ok(r.tp.playing && !r.tp.songPlaying && r.tp.startRow == -1, "PLAY anywhere else loops the Ground on show");
    r.key(Key::Play);
    ok(r.ui->exportSongIndex() == kRowSong, "with a song, EXPORT makes the song");
    r.ui->debugFirstPages();
    r.shiftKey(Key::Lane);
    r.marked(Key::Clear);
    r.marked(Key::Clear);
    ok(!r.pj->rowLen && r.ui->exportSongIndex() == 0, "the last slot removed: EXPORT is Ground 1 again");
    for (int i = 0; i < cap::kRowSlots + 2; ++i) r.key(Key::Ok);
    ok(r.pj->rowLen == cap::kRowSlots && has(r.toast(), "SONG IS FULL"),
       "the song fills and then says so: " + r.toast());
}

// BARS turned after a take: a change keeps its place in time; one past the new end goes and is counted.
static void testBarsMoveChanges() {
    Rig r;
    makeNewProject(*r.pj);
    Project& pj = *r.pj;
    pj.grounds[0].bars = 2;
    pj.grounds[1].bars = 2;
    rowSlotInsert(pj, 0, 0);
    pj.row[0].times = 4;
    rowSlotInsert(pj, 1, 1);
    pj.row[1].times = 2;
    const auto mute = [](int lane, int v) {
        return core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, (uint8_t)lane, 0, (uint16_t)v};
    };
    rowEventAdd(pj, 0, 3, mute(1, 1));   // time 1, bar 1
    rowEventAdd(pj, 0, 99, mute(2, 1));   // time 4, step 3
    rowEventAdd(pj, 0, 117, mute(3, 1));   // time 4, bar 2, step 5
    rowEventAdd(pj, 1, 40, mute(4, 1));   // the other Ground's
    const SongKnob k{core::kNoUnit, MoveKind::Energy, 0, 0};
    moveSet(pj.moves, moveOf(0, 70, k, 2));   // time 3, step 6
    moveSet(pj.moves, moveOf(0, 90, k, 1));   // time 3, bar 2
    const auto steps = [&] {
        std::string v;
        for (int i = 0; i < pj.nRowEvents; ++i)
            v += std::to_string(pj.rowEvents[i].slot) + ":" + std::to_string(pj.rowEvents[i].step) + " ";
        for (int i = 0; i < pj.moves.n; ++i) v += "m" + std::to_string(pj.moves.v[i].step) + " ";
        return v;
    };
    r.shiftKey(Key::Lane);
    ok(r.label(5) == "BARS G1", "(the song face, slot 1's Ground)");
    r.turn(5, 1);
    ok(steps() == "0:3 0:147 0:165 1:40 m102 m122 ",
       "three bars: each change is in the same time round, at the same place: " + steps());
    r.turn(5, -2);
    ok(steps() == "0:3 0:51 1:40 m38 " && has(r.toast(), "2 CHANGES CUT OFF"),
       "one bar: the two in bar 2 are gone and the panel counts them: " + steps() + r.toast());
    Project* was = new Project(pj);
    sanitize(pj, nullptr);
    ok(!memcmp((void*)&pj, (void*)was, sizeof(Project)), "and both lists are still valid ones");
    delete was;
    r.key(Key::SongK);
    ok(steps() == "0:3 0:99 0:117 1:40 m70 m90 " && pj.grounds[0].bars == 2,
       "UNDO takes the turn back, changes and knob moves with the bars: " + steps());
}

static void testThinOnHome() {
    Rig r;
    HitRing ring;   // what PRINT prints
    r.seq->setHitRing(&ring);
    r.sv.seq = r.seq;
    r.sv.ring = &ring;
    makeNewProject(*r.pj);
    r.home();
    Ground& g = r.pj->grounds[0];
    LaneHead& h = g.lanes[0];
    r.turn(6, 1);
    ok(!h.rests && has(r.toast(), "NOTHING TO THIN HERE"), "an empty lane says why nothing turns: " + r.toast());
    for (int i = 0; i < 16; i += 2) setStepOn(stepAt(g, 0, i), true);
    r.turn(6, 3);
    ok(r.val(6) == "5 OF 8", "a click, a hit: " + r.val(6));
    r.key(Key::SongK);
    ok(!h.rests && has(r.toast(), "UNDONE: LANE 1 THIN") && !has(r.toast(), "THIN 1"),
       "UNDO names the lane once: " + r.toast());
    r.turn(6, 40);
    ok(r.val(6) == "1 OF 8", "the strongest plays: " + r.val(6));
    r.house(0);
    r.tap(1);
    ok(has(r.toast(), "HOME'S THIN RESTS IT"), "a step written where THIN rests it says so: " + r.toast());
    r.home();
    r.clears();
    ok(!h.rests, "an emptied lane has no THIN");
    h.under = SRC_FOLLOW;
    h.follow = 3;
    r.home();
    r.turn(6, 1);
    ok(!h.rests && has(r.toast(), "IT FOLLOWS LANE 4"), "a lane that follows names the one to thin: " + r.toast());
    // a controller learns it by its lane; no mover reaches it
    h.under = SRC_STEPS;
    for (int i = 0; i < 16; i += 2) setStepOn(stepAt(g, 0, i), true);
    r.home();
    r.ui->settle();
    r.ui->keyDown(Key::Info);
    r.turn(6, 1);
    r.ui->keyUp(Key::Info);
    const auto cc = [&](int v) {
        r.ui->midiIn({midi::Type::ControlChange, 0, 30, (uint8_t)v});
        r.ui->midiKnobs();
    };
    ok(has(r.toast(), "NOW MOVE") && !h.rests, "THIN waits for its controller, and stays where it was: " + r.toast());
    cc(1);
    cc(127);
    ok(h.rests == kThinAll && has(r.toast(), "THIN 1"),
       "a controller has all of it: " + std::to_string(h.rests) + " " + r.toast());
    cc(0);
    ok(!h.rests, "from OFF");
    cc(127);
    {
        char text[LearnedList::kTextMax];
        LearnedList again;
        r.ui->controllers().print(text, sizeof text);
        again.parse(text);
        ok(again.count() == 1 && again.at(0).knob == KnobRef{KnobRef::Thin, 0, 0, 0},
           std::string("the card's file keeps it: ") + text);
    }
    r.ui->keyDown(Key::Clear);
    r.turn(6, 1);
    r.ui->keyUp(Key::Clear);
    ok(!h.rests && !has(r.toast(), "NO START"), "the small ring held and a turn: OFF " + r.toast());
    r.ui->keyDown(Key::Amp);
    r.turn(6, 3);
    r.ui->keyUp(Key::Amp);
    ok(!h.rests && has(r.toast(), "NO MOD ON THIN"), "a mover does not reach it: " + r.toast());
    r.ui->settle();
    setSource(h, SRC_EUCLID);
    h.euK = 8;
    h.len = 16;
    r.home();
    r.run(40);
    r.ui->keyDown(Key::StepK);
    r.turn(6, 4);
    ok(h.rests && r.val(6) == "4 OF 8", "TEMP held, THIN turns: " + r.val(6));
    r.ui->keyUp(Key::StepK);
    r.run(6000);
    r.ui->tick();
    ok(!h.rests, "and it comes home when TEMP is let go");
    r.turn(6, 4);
    r.key(Key::Sub);
    r.key(Key::Play);
    r.run(9000);
    r.key(Key::Add);
    int on = 0;
    for (int i = 0; i < h.len; ++i) on += stepOn(stepAt(g, 0, i));
    ok(heardFrom(h) == SRC_STEPS && on == 4 && !h.rests,
       "PRINT writes the " + std::to_string(on) + " hits that were heard and sets THIN off: " + r.toast());
}

static void testWaitingStepsKeepAGround() {
    Rig r;
    makeNewProject(*r.pj);
    Ground& g = r.pj->grounds[1];
    ok(groundEmpty(*r.pj, g), "(an empty Ground)");
    g.lanes[0].under = SRC_EUCLID;
    g.lanes[0].euK = 0;
    setStepOn(stepAt(g, 0, 3), true);
    setStepOn(stepAt(r.pj->grounds[0], 0, 0), true);
    ok(!groundEmpty(*r.pj, g), "waiting steps keep a Ground");
    r.home();
    r.shiftKey(Key::Copy);
    r.shiftKey(Key::Paste);
    ok(r.tp.pat == 2 && stepOn(stepAt(g, 0, 3)), "a copy of this Ground goes into the one after it");
}

// And a lane emptied under a THIN can be turned back to OFF
static void testThinPhrasePrint() {
    Rig r;
    makeNewProject(*r.pj);
    Ground& g = r.pj->grounds[0];
    LaneHead& h = g.lanes[0];
    Phrase& p = r.pj->phrases[0];
    p = Phrase();
    p.id = 7;
    p.len = 16;
    for (int i = 0; i < 16; ++i) {
        freshStep(p.steps[i], 64);
        setStepOn(p.steps[i], i % 2 == 0);
        p.steps[i].vel = (uint8_t)(60 + 4 * i);
    }
    h.phrase = p.id;
    lanePlays(h, SRC_PHRASE);
    h.len = 16;
    r.home();
    r.turn(6, 5);
    ok(r.val(6) == "3 OF 8", "a phrase counts: " + r.val(6));
    uint64_t want = 0, got = 0;
    const ThinCut cut = thinCut(g, 0, &p);
    for (int i = 0; i < 16; ++i)
        if (stepOn(p.steps[i]) && !cut.rests(phraseScore(p.steps[i], i, 0))) want |= 1ull << i;
    r.key(Key::Sub);
    r.key(Key::Add);
    for (int i = 0; i < 16; ++i)
        if (stepOn(stepAt(g, 0, i))) got |= 1ull << i;
    ok(heardFrom(h) == SRC_STEPS && !h.rests && got == want && __builtin_popcountll(got) == 3,
       "PRINT writes the three that were heard: " + r.toast());
    r.home();
    r.turn(6, 1);
    ok(r.val(6) == "2 OF 3", "(thinned again) " + r.val(6));
    for (int i = 0; i < 16; ++i) setStepOn(stepAt(g, 0, i), false);
    r.ui->tick();
    ok(!r.cell(6).dis && has(r.val(6), "%"), "emptied step by step, its THIN still shows: " + r.val(6));
    r.turn(6, -1);
    ok(!h.rests && r.cell(6).dis, "and a turn left sets it off");
}

static void testThinPastAHundred() {
    Rig r;
    makeNewProject(*r.pj);
    Ground& g = r.pj->grounds[0];
    LaneHead& h = g.lanes[0];
    Phrase& p = r.pj->phrases[0];
    p = Phrase();
    p.id = 7;
    p.len = cap::kPhraseSteps;
    for (StepCore& s : p.steps) {
        freshStep(s, 64);
        setStepOn(s, true);
    }
    h.phrase = p.id;
    lanePlays(h, SRC_PHRASE);
    h.rates = PR_DOUBLE;
    h.len = kMaxSteps;
    g.bars = kMaxSteps / 16;
    r.home();
    r.turn(6, 200);
    ok(r.val(6) == "1 OF 128", "a phrase of 128 hits: " + r.val(6));
    for (int i = 0; i < 128; ++i) r.turn(6, -1);
    ok(!h.rests, "back to OFF: " + r.val(6));
}

// A Ground is as long as what is in it until BARS says otherwise.
static void testGroundFits() {
    Rig r;
    makeNewProject(*r.pj);
    r.house(0);
    Ground& g = r.pj->grounds[r.tp.pat];
    const auto tick = [&] {
        for (int i = 0; i < 40; ++i) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto len = [&](int d) {
        for (int k = 0; k < 8; ++k)
            if (r.label(k) == "LENGTH") r.turn(k, d);
        tick();
    };
    tick();
    ok(g.bars == 1, "an empty Ground is a bar");
    len(48);
    ok(g.lanes[0].len == 64 && g.bars == 1, "a long lane with nothing on it changes nothing");
    setStepOn(stepAt(g, 0, 2), true);
    setStepOn(stepAt(g, 0, 50), true);
    tick();
    ok(g.bars == 4, "a hit in its fourth bar: four bars, " + std::to_string(g.bars));
    r.key(Key::Play);
    for (int i = 0; i < 40000 && r.tp.pstep < 56; ++i) r.run(1);
    ok(r.tp.pstep >= 56, "and the Ground plays all four: step " + std::to_string(r.tp.pstep));
    r.key(Key::Stop);
    const int undos = r.ui->undoing().undos();
    len(-32);
    ok(g.bars == 2 && r.ui->undoing().undos() == undos + 1,
       "shorter again with its lane, in the same gesture: " + std::to_string(g.bars));
    r.undoes();
    tick();
    ok(g.bars == 4 && g.lanes[0].len == 64, "UNDO brings both back");
    g.prog.length = 6;
    tick();
    ok(g.bars == 4 && r.ui->undoing().redos() == 1, "and what can be redone is not ended by it");
    len(-1);
    len(1);
    g.prog.length = 3;
    g.prog.rate = 2;
    tick();
    ok(g.bars == 6, "three chords of two bars: six");
    // in the song it grows and never shrinks by itself
    r.shiftKey(Key::Lane);
    r.key(Key::Ok);
    ok(r.pj->rowLen == 1, "(a slot)");
    g.prog.length = 1;
    tick();
    ok(g.bars == 6, "in the song it does not get shorter by itself");
    g.prog.length = 4;
    tick();
    ok(g.bars == 8, "but longer");
    r.turn(5, -6);
    tick();
    ok(g.bars == 2 && r.val(5) == "2", "BARS turned: it stays there");
    g.prog.length = 5;
    tick();
    ok(g.bars == 2, "whatever is in it");
    r.turn(5, 8);
    g.prog.length = 6;
    tick();
    ok(g.bars == 12, "and turned to what it needs, it follows again: " + std::to_string(g.bars));
    r.tp.temp.held = 1;
    g.prog.length = 7;
    tick();
    ok(g.bars == 12, "TEMP held: the lengths stay");
    {
        std::unique_ptr<Project> saved(new Project);
        copyClean(*r.pj, r.tp, r.sv, *saved);
        ok(saved->grounds[r.tp.pat].bars == 14,
           "but a save has the length it gets: " + std::to_string(saved->grounds[r.tp.pat].bars));
    }
    r.tp.temp.held = 0;
    tick();
    ok(g.bars == 14, "once TEMP is up");
    r.turn(5, -10);
    tick();
    ok(g.fitted == 0, "(its own again)");
}

static void testGroundPace() {
    Rig r;
    makeNewProject(*r.pj);
    r.pj->bpm = 120;
    r.pj->swing = 55;
    r.tp.pat = 2;
    r.shiftKey(Key::Lane);
    ok(r.label(5) == "BARS G3" && r.label(6) == "TEMPO G3" && r.val(6) == "SONG",
       "an empty song: the bottom row is the Ground on show's: " + r.labels(4) + " " + r.val(6));
    const int bars = r.pj->grounds[2].bars;
    r.turn(5, 3);
    ok(r.pj->grounds[2].bars == bars + 3 && r.val(5) == std::to_string(bars + 3),
       "BARS sets how long the Ground is: " + r.val(5));
    r.turn(5, -40);
    ok(r.pj->grounds[2].bars == 1, "down to one bar");
    r.turn(5, 40);
    ok(r.pj->grounds[2].bars == cap::kGroundBars, "up to the longest");
    r.turn(6, 1);
    ok(r.pj->grounds[2].bpm == 120 && r.pj->grounds[2].swing == 55 && r.val(6) == "OWN",
       "TEMPO OWN: the Ground keeps what is heard now, so nothing jumps");
    r.key(Key::Ok);
    r.tp.pat = 0;
    ok(r.label(6) == "TEMPO G3", "with a slot picked, the row is that slot's Ground's");
    r.pj->grounds[2].bpm = 90;
    r.turn(6, 1);
    ok(r.pj->grounds[2].bpm == 90 && r.pj->grounds[2].rampBars == 1 && r.val(6) == "OVER 1 BAR",
       "on: its own, reached over a bar: " + r.val(6));
    r.turn(6, 1);
    r.turn(6, 1);
    ok(r.pj->grounds[2].rampBars == 3 && r.val(6) == "OVER 3 BARS", "three: " + r.val(6));
    for (int i = 0; i < 3; ++i) r.turn(6, -1);
    ok(r.pj->grounds[2].bpm == 90 && !r.pj->grounds[2].rampBars && r.val(6) == "OWN", "back to a jump");
    r.turn(6, -1);
    ok(r.pj->grounds[2].bpm == kFollowBpm && r.pj->grounds[2].swing == kFollowSwing && r.val(6) == "SONG" &&
           r.pj->bpm == 120,
       "SONG: it follows the project again");
    // OWN while a card holds the project's swing for this Ground
    r.pj->swing = 4;
    const uint16_t none[cap::kLanes] = {};
    const CardCtx c{2, 0, none};
    ok(r.tp.cards.land(*r.pj, cardId("M06"), c) && r.pj->swing == 22,
       "(Loosen Up is down on Ground 3: the project's swing is the card's)");
    r.turn(6, 1);
    ok(r.pj->grounds[2].swing == 22 && r.pj->swing == 4,
       "TEMPO OWN under a card: what is heard stays, and the project's swing is its own again");
    r.tp.cards.lift(*r.pj, CardSlot::When, c);
    ok(r.pj->grounds[2].swing == 4 && r.pj->swing == 4,
       "the card lifts: the Ground's own swing is the value under it, not the card's");
}

static void testTableFace() {
    Rig r;
    const uint16_t d01 = cardId("D01"), m13 = cardId("M13");
    for (int i = 0; i < cap::kHandSlots; ++i) r.pj->hand[i] = 0;
    r.key(Key::Glob);
    ok(r.ui->place() == Place::Deck && r.ui->onTable() && r.ui->faces() == 1 && r.ui->face() == 0 &&
           r.label(4) == "CARD 1" && r.val(4) == "-",
       "top M opens HAND, a page of its own: " + r.labels(0));
    r.turn(4, 1);
    const uint16_t first = r.pj->hand[0];
    const CardDef* fd = deckCard(first);
    ok(fd && fd->slot != CardSlot::None && r.val(4) == fd->name,
       "CARD turns the first table card of the deck into slot 1: " + r.val(4));
    r.key(Key::Right);
    ok(r.ui->handCursor() == 1 && r.label(4) == "CARD 2", "the right arrow picks the next hand slot");
    r.turn(4, 1);
    ok(r.pj->hand[1] && r.pj->hand[1] != first, "a card sits in a hand once: slot 2's first card is not slot 1's");
    bool once = true, starters = false;
    for (int k = 0; k < kDeckCards + 4; ++k) {
        r.turn(4, 1);
        const CardDef* d = deckCard(r.pj->hand[1]);
        once = once && r.pj->hand[1] != first;
        starters = starters || (d && d->slot == CardSlot::None);
    }
    ok(once && !starters, "all the way round the deck: never slot 1's card, never a Starter");
    r.turn(4, -1);
    r.turn(4, 1);
    r.key(Key::SongK);
    ok(has(r.toast(), "UNDONE"), "a hand edit is a project edit: UNDO takes it back (" + r.toast() + ")");
    r.pj->hand[0] = d01;
    r.pj->hand[1] = m13;
    r.card(0);
    ok(r.tp.cards.idAt(CardSlot::When) == d01 && has(r.toast(), "DOWN") && r.ui->sel() != 0 + 100,
       "on TABLE its key held + lane key 1 plays hand card 1: " + r.toast());
    r.key(Key::Left);
    r.turn(4, 1);
    ok(r.pj->hand[0] == d01 && has(r.toast(), "LIFT Nothing on the One FIRST"),
       "a card that is down is not swapped out by the knob: " + r.toast());
    r.key(Key::Ok);
    ok(!r.tp.cards.idAt(CardSlot::When),
       "the three bars plays the picked slot's card: down, it lifts (" + r.toast() + ")");
    r.key(Key::Ok);
    ok(r.tp.cards.idAt(CardSlot::When) == d01, "and lands again");
    r.marked(Key::Clear);
    ok(!r.pj->hand[0] && !r.tp.cards.any() && has(r.toast(), "LEFT THE HAND"),
       "the small ring takes the card out of the hand, lifting it first: " + r.toast());
    r.marked(Key::Clear);
    ok(!r.pj->hand[0] && r.pj->hand[1] == m13, "on an empty slot it does nothing");
    r.shiftKey(Key::Lane);
    ok(r.ui->place() == Place::Song && r.ui->onSong() && r.label(0) == "GROUND",
       "nine dots and L show the song: " + r.labels(0));
    r.tap(1);
    ok(!r.tp.cards.any(), "there, lane keys are not cards");
    r.key(Key::Glob);
    ok(r.ui->onTable(), "and top M shows the hand again");
    r.key(Key::Lane);
    r.tap(1);
    ok(!r.tp.cards.any() && r.ui->sel() == 1, "on HOME a lane key is a lane");
}

// UNDO takes back the newest change still waiting first, a queued Ground too; the playing song isn't swapped without a
// second press.
static void testUndoWaits() {
    Rig r;
    const auto waitsCard = [](const Rig& r) {
        static UiFrameState f;
        f = UiFrameState();
        r.ui->frame(f);
        return f.wait.card[0];
    };
    const uint16_t d01 = cardId("D01");
    r.pj->hand[0] = d01;
    r.pj->bpm = 99;
    r.sv.saveSlot(4, *r.pj);
    r.pj->bpm = 77;
    r.ui->startedOn({(int16_t)kNoSlot, false});
    r.tp.wires.set(Wire::SongChange, 1);
    midi::Control load;
    load.what = midi::Ctl::LoadSlot;
    load.index = 4;
    r.ui->midiControl(load);
    r.key(Key::Play);
    const auto mute = [&](int l) {
        r.ui->keyDown(Key::Mute);
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        r.ui->keyUp(Key::Mute);
    };
    const auto undone = [&](const char* what) {
        r.key(Key::SongK);
        return has(r.toast(), what);
    };
    mute(0);
    r.key(Key::Right);
    mute(1);
    r.ui->keyDown(Key::Glob);
    r.tap(0);
    r.ui->keyUp(Key::Glob);
    ok(r.tp.nextPat == 1 && mutePending(r.tp, 0) && mutePending(r.tp, 1) && waitsCard(r) == d01,
       "two mutes, a Ground and a card wait");
    ok(undone("CALLED OFF: Nothing on the One") && !waitsCard(r), "UNDO calls the newest off, the card: " + r.toast());
    ok(undone("CALLED OFF: MUTE OF LANE 2") && !mutePending(r.tp, 1), "then the mute: " + r.toast());
    ok(undone("STAYING ON GROUND 1") && r.tp.nextPat < 0 && mutePending(r.tp, 0),
       "then the Ground, queued before it: " + r.toast());
    ok(undone("CALLED OFF: MUTE OF LANE 1") && !mutePending(r.tp, 0), "then the first mute: " + r.toast());
    ok(undone("RIGHT S AGAIN STOPS AND UNDOES") && r.tp.playing && r.pj->bpm == 99,
       "nothing waits and the load is next: it asks, and the song plays on: " + r.toast());
    r.turn(4, 1);
    r.key(Key::SongK);
    r.sv.now += 1000;
    ok(undone("AGAIN STOPS") && r.tp.playing, "a knob let the question go: it asks again: " + r.toast());
    r.sv.now += 500;
    ok(undone("UNDONE: LOAD") && !r.tp.playing && r.pj->bpm == 77, "the second press stops and undoes: " + r.toast());
    r.shiftKey(Key::SongK);
    ok(has(r.toast(), "REDONE: LOAD") && r.pj->bpm == 99, "stopped, REDO doesn't ask: " + r.toast());
}

// A held key wins over the page on HAND, and throws end with the run and with the song.
static void testThrowsEnd() {
    Rig r;
    r.pj->hand[0] = cardId("D01");
    r.sv.saveSlot(4, *r.pj);
    const auto latch = [&](int l) {
        r.ui->keyDown(Key::ModK);
        r.tap(l);
        r.tap(l);
        r.ui->keyUp(Key::ModK);
    };
    r.key(Key::Glob);
    r.ui->keyDown(Key::ModK);
    r.ui->layerDown(0);
    ok(r.ui->onTable() && r.sv.thrown[0] == 1u && !r.tp.cards.any() && has(r.toast(), "LANE 1 INTO DELAY"),
       "on TABLE, FX held + lane key 1 throws: " + r.toast());
    r.ui->layerUp(0);
    r.ui->keyUp(Key::ModK);
    ok(r.ui->onTable() && !r.sv.thrown[0], "let go: no throw, still on TABLE");
    r.ui->keyDown(Key::Info);
    r.tap(1);
    r.ui->keyUp(Key::Info);
    ok(r.ui->onTable() && !r.tp.cards.any() && has(r.toast(), "II"), "I held + lane key 2 is a chord: " + r.toast());
    r.tap(0);
    ok(!r.tp.cards.any() && r.ui->sel() == 0, "nothing held: the lane");
    r.card(0);
    ok(r.tp.cards.any(), "its own key held: the hand's card");
    r.key(Key::Play);
    latch(2);
    ok(r.sv.thrown[0] == 4u, "a latched throw");
    r.key(Key::Stop);
    ok(!r.sv.thrown[0] && !r.ui->thrown(0), "STOP lets it go");
    latch(2);
    r.tp.wires.set(Wire::SongChange, 1);
    midi::Control load;
    load.what = midi::Ctl::LoadSlot;
    load.index = 4;
    r.ui->midiControl(load);
    ok(!r.sv.thrown[0] && !r.ui->thrown(0), "so does another song");
}

// A key tapped to see what it does, and the ways on from what stops a player
static void testFirstTenMinutes() {
    {
        Rig r;
        const auto mapUp = [&] {
            UiFrameState f;
            for (int i = 0; i < 8; ++i) {
                r.sv.now += 60;
                r.ui->tick();
            }
            r.ui->frame(f);
            return f.shiftMap != 0;
        };
        r.key(Key::Shift);
        ok(mapUp(), "SHIFT tapped alone: the key map stays up");
        r.sv.now += 3000;
        ok(!mapUp(), "and goes by itself");
        r.key(Key::Shift);
        r.key(Key::Shift);
        ok(!mapUp(), "SHIFT again: it goes at once");
        r.key(Key::Shift);
        r.tap(3);
        ok(!mapUp() && r.ui->sel() == 3, "a lane key closes it and does what it always does");
        r.ui->keyDown(Key::Shift);
        r.ui->turn(1, 1);
        r.ui->keyUp(Key::Shift);
        ok(!mapUp(), "SHIFT with a knob was no question");
        r.pj->hand[0] = cardId("D01");
        r.key(Key::Glob);
        ok(r.ui->onTable(), "DECK tapped: its cards stay up");
        r.card(0);
        ok(r.tp.cards.idAt(CardSlot::When) == cardId("D01"), "and its key held, a lane key plays the card it shows");
        r.key(Key::Lane);
        r.tap(1);
        ok(r.ui->sel() == 1, "HOME closes them: a lane key is a lane again");
    }
    {
        Rig r;
        r.key(Key::Rec);
        ok(r.ui->recWaits(), "REC, stopped, waits for PLAY");
        r.key(Key::Stop);
        ok(!r.ui->recWaits() && has(r.toast(), "REC OFF"), "STOP calls it off: " + r.toast());
        r.key(Key::Play);
        ok(!r.ui->stepRecording(), "so the next PLAY records nothing");
    }
    {   // OK is about the card whose key was pressed last
        Rig r;
        r.pj->hand[0] = cardId("D01");
        r.pj->hand[1] = cardId("M13");
        r.key(Key::Glob);
        ok(r.ui->onTable(), "DECK opens on its table");
        r.card(1);
        r.key(Key::Ok);
        ok(!r.tp.cards.any(), "a card's key, then OK: that card lifts, and no other lands");
    }
}

static void testHand() {
    Rig r;
    const uint16_t d01 = cardId("D01"), m13 = cardId("M13");
    r.pj->hand[0] = d01;
    r.pj->hand[1] = m13;
    r.pj->hand[2] = cardId("S04");
    r.ui->keyDown(Key::Glob);
    ok(r.ui->handHeld(), "HAND held");
    r.tap(0);
    ok(r.tp.cards.idAt(CardSlot::When) == d01,
       "stopped, HAND + key 1 puts Nothing on the One down at once (" + r.toast() + ")");
    ok(has(r.toast(), "DOWN"), "and says so: " + r.toast());
    ok(r.tp.cards.mask[0] & 1u, "it masks beat one");
    r.tap(0);
    ok(!r.tp.cards.idAt(CardSlot::When) && !r.tp.cards.mask[0], "the key again lifts it (" + r.toast() + ")");
    r.tap(2);
    ok(has(r.toast(), "STARTERS BEGIN A SONG"), "a Starter is not a table card: " + r.toast());
    r.tap(5);
    ok(has(r.toast(), "KEY 6 IS EMPTY"), "an empty slot says so: " + r.toast());
    const uint16_t m05 = cardId("M05");
    r.pj->hand[3] = m05;
    r.tap(3);
    ok(has(r.toast(), "Lock It In DOES NOTHING HERE") && !r.tp.cards.any() && r.pj->hand[3] == m05,
       "stopped, a card with nothing to change says so and stays in the hand: " + r.toast());
    r.ui->keyUp(Key::Glob);
    ok(!r.ui->handHeld(), "HAND let go");
    r.tap(1);
    ok(r.ui->sel() == 1 && !r.tp.cards.idAt(CardSlot::What), "let go, a lane key is a lane again");
    r.key(Key::Play);
    r.run(4);
    r.lands(core::LandGrid::Step);
    r.ui->keyDown(Key::Glob);
    r.tap(1);
    ok(has(r.toast(), "NOW") && !r.tp.cards.idAt(CardSlot::What),
       "playing, LANDS on 16TH: it waits for the next step (" + r.toast() + ")");
    r.run(400);
    ok(r.tp.cards.idAt(CardSlot::What) == m13, "and lands on it");
    r.ui->keyUp(Key::Glob);
    r.lands(core::LandGrid::Bar);
    r.ui->keyDown(Key::Glob);
    r.tap(1);
    ok(r.ui->waiting().lifts && r.tp.cards.idAt(CardSlot::What) == m13,
       "the key again lifts it at the bar: " + r.toast());
    r.run(6000);
    ok(!r.tp.cards.idAt(CardSlot::What), "and it is lifted by the bar line");
    {   // a lift names its card: another put down before the same bar stays
        const uint16_t was = r.pj->hand[4], m24 = cardId("M24");
        r.pj->hand[4] = m24;
        r.tap(1);
        r.run(6000);
        ok(r.tp.cards.idAt(CardSlot::What) == m13, "the first card is down again");
        r.tap(4);
        r.tap(1);
        ok(r.ui->waiting().lifts, "the first card's key promises its lift: " + r.toast());
        r.run(6000);
        r.ui->tick();
        ok(r.tp.cards.idAt(CardSlot::What) == m24 && !r.tp.cards.coveredAt(CardSlot::What),
           "at the bar the card that was named is gone, and the one just put down stays");
        r.tap(4);
        r.run(6000);
        ok(!r.tp.cards.any(), "and its own key lifts it: the table is empty");
        r.pj->hand[4] = was;
    }
    r.tap(3);
    ok(has(r.toast(), "AT THE BAR"),
       "playing, the card with nothing to change waits for its bar like any other: " + r.toast());
    r.run(6000);
    r.ui->tick();
    ok(has(r.toast(), "Lock It In DOES NOTHING HERE") && !r.tp.cards.any() && r.pj->hand[3] == m05 &&
           r.tp.cardRefusals == 1,
       "at the bar it is refused: the panel says so, the table is empty and it is still in the hand: " + r.toast());
    r.ui->keyUp(Key::Glob);
}

static void testTheory() {
    ok(euStr(8, 3, 0) == "x..x..x.", "E(3,8) = " + euStr(8, 3, 0));
    ok(euStr(16, 4, 0) == "x...x...x...x...", "E(4,16)");
    ok(euStr(8, 3, 1) == ".x..x..x", "rotation by 1: " + euStr(8, 3, 1));
    bool exact = true;
    for (int n = 1; n <= 32; ++n)
        for (int k = 0; k <= n; ++k)
            for (int r : {0, 1, n - 1}) {
                int h = 0;
                for (int i = 0; i < n; ++i) h += euclidHit(n, k, r, i);
                if (h != k) exact = false;
            }
    ok(exact, "Euclid hit counts exact for all n<=32, k<=n");
    auto cn = [](int root, int c, int inv, int sp) {
        int o[5];
        int n = chordNotes(root, c, inv, sp, o);
        std::string s;
        for (int i = 0; i < n; ++i) s += (i ? "," : "") + std::to_string(o[i]);
        return s;
    };
    ok(cn(60, 1, 0, 0) == "60,64,67", "C major");
    ok(cn(60, 1, 1, 0) == "64,67,72", "first inversion");
    ok(cn(60, 1, 2, 0) == "67,72,76", "second inversion");
    ok(cn(60, 1, 0, 1) == "60,67,76", "open voicing: " + cn(60, 1, 0, 1));
    ok(cn(60, 8, 0, 0) == "60,63,67,70", "minor seventh");
    ok(cn(60, 0, 3, 1) == "60", "chord OFF stays a single note");
    auto run = [](int m, int o, int c) {
        int nt[3] = {60, 64, 67}, out[8];
        arpSeq(nt, 3, m, o, c, [] { return 0.5; }, out);
        std::string s;
        for (int i = 0; i < c; ++i) s += (i ? "," : "") + std::to_string(out[i]);
        return s;
    };
    ok(run(1, 1, 6) == "60,64,67,60,64,67", "arp up: " + run(1, 1, 6));
    ok(run(2, 1, 4) == "67,64,60,67", "arp down: " + run(2, 1, 4));
    ok(run(3, 1, 6) == "60,64,67,64,60,64", "arp up/down bounces: " + run(3, 1, 6));
    ok(run(1, 2, 6) == "60,64,67,72,76,79", "two octaves: " + run(1, 2, 6));
    {
        int nt[1] = {60}, out[4];
        arpSeq(nt, 1, 1, 1, 4, [] { return 0.3; }, out);
        ok(out[0] == 60 && out[3] == 60, "arp of a single note repeats it");
    }
    ok(scaleNote(60, 0, 1) == 60 && scaleNote(61, 0, 1) == 60 && scaleNote(63, 0, 1) == 62 &&
           scaleNote(66, 0, 1) == 65 && scaleNote(70, 0, 1) == 69,
       "C major snapping (ties go down)");
    ok(scaleNote(61, 9, 2) == 60 && scaleNote(68, 9, 2) == 67 && scaleNote(66, 9, 2) == 65, "A minor snapping");
    ok(scaleNote(61, 0, 0) == 61, "scale OFF leaves notes alone");
    bool allIn = true;
    for (int k = 0; k < 12; ++k)
        for (int sc = 1; sc < kScaleCount; ++sc)
            for (int m = 24; m < 96; ++m) {
                const int q = scaleNote(m, k, sc);
                if (!scaleHas(sc, mod(q - k, 12)) || (q - m > 2 || m - q > 2)) allIn = false;
            }
    ok(allIn, "every key x scale: in the scale and at most 2 semitones away");
    Text t;
    fmtHz(t, cutHz(100));
    ok(t == "4.2k Hz", "cutoff 100 = " + std::string(t.c_str()));
    // The tables (tools/gen_param_curves.py) hold unfused doubles; a build with FMA (this one, -mfma) differs by an ulp
    // at most, as does semitones(). volatile: libm's pow at run time, not the compiler's folding
    bool curves = true;
    auto near = [](double a, double b) { return fabs(a - b) <= 1e-15 * fabs(b); };
    for (volatile int v = 0; v < 128; ++v)
        curves = curves && cutHz(v) == (float)(30.0 * pow(16000.0 / 30.0, v / 127.0)) &&
            near(envMs(v), 2.0 + pow(v / 127.0, 2.2) * 2500.0);
    for (volatile int k = -72; k <= 72; ++k) curves = curves && near(semitones(k), pow(2.0, k / 12.0));
    ok(curves, "cutHz, envMs and semitones tables hold their formulas' values");
    Text p1, p2, p3;
    formatParam(p1, PG_AMP, 6, 64, nullptr);
    formatParam(p2, PG_AMP, 6, 0, nullptr);
    formatParam(p3, PG_AMP, 6, 127, nullptr);
    ok(p1 == "C" && p2 == "L100" && p3 == "R100", "pan L/C/R");
}

// 1 / 1.05 of full scale: the written peak's level (SampleLib.cpp)
static void testFactoryLevels() {
    const SampleLib& lib = factorySamples();
    for (int i = 0; i < lib.count; ++i) {
        int most = 0;
        for (uint32_t k = 0; k < lib.items[i].length; ++k) most = std::max(most, std::abs((int)lib.items[i].data[k]));
        ok(most >= 31206 && most <= 31208,
           std::string(lib.items[i].name) + ": its written peak times " + std::to_string(most / 31207.0) +
               " is the right one");
    }
}

static void testBasics() {
    Rig r;
    ok(partEd(*r.pj, 7).type == PT_SAMPLER && partEd(*r.pj, 0).type == PT_CATHODE,
       "lane 8 plays a sample by default, lane 1 a synth");
    ok(std::string(r.lib->items[r.lane(7).sample()].name) + "|" + r.lib->items[r.lane(8).sample()].name + "|" +
               r.lib->items[r.lane(9).sample()].name ==
           "Kick 808|Snare Crack|Hat Closed",
       "lanes 8-10 play Kick, Snare, Hat");
    ok(r.lib->count == 12, "12 factory samples");
    const int k0 = r.ln().k, n0 = r.ln().n;
    r.key(Key::Sub);
    r.turn(1, 2);
    ok(r.ln().k == k0 + 2, "STEPS' HITS raises k");
    r.home();
    {
        const int f0 = r.pj->sounds[0].colour[engines::colour::FILTER];
        r.turn(5, -2);
        ok(r.pj->sounds[0].colour[engines::colour::FILTER] == f0 - 40 && r.label(5) == "FILTER 1",
           "HOME's FILTER is COLOUR's: " + r.val(7));
        r.turn(7, 2);
    }
    {
        LaneHead& l = r.pj->grounds[r.tp.pat].lanes[0];
        l.under = SRC_STEPS;
        l.over = 1;
        l.combine = COMB_WORLD;
    }
    setStepOn(stepAt(r.pj->grounds[r.tp.pat], 0, 0), true);
    r.step();
    const uint8_t gate0 = r.lane(0).st[0].gate;
    r.turn(6, 4);
    ok(r.lane(0).st[0].gate != gate0 && r.pj->grounds[r.tp.pat].lanes[0].over,
       "STEP on a lane its World plays alone turns the steps underneath");
    setSource(r.pj->grounds[r.tp.pat].lanes[0], SRC_EUCLID);
    r.home();
    r.house(0);
    r.turn(5, -3);
    ok(r.ln().n == n0 - 3 && r.ln().k <= r.ln().n, "STEPS' LENGTH lowers n, k stays <= n");
    ok(r.val(5) == std::to_string(r.ln().n), "screen shows n");
    r.turn(5, 3);
    r.home();
    const int bpm0 = r.pj->bpm;
    r.turn(0, 5);
    ok(r.pj->bpm == bpm0 + 5, "T1 tempo");
    r.tap(4);
    ok(r.ui->sel() == 4 && r.ui->part() == 4, "layer key 5 selects lane 5 and its sound");
    r.key(Key::Mute);
    ok(r.ln().mute, "mute");
    r.key(Key::Mute);
    r.shiftKey(Key::Lane);
    ok(r.ui->part() == 4 && r.ui->sel() == 4 && r.ui->onSong() && r.ui->place() == Place::Song,
       "nine dots and L open the song: the selected lane stays");
    r.shiftKey(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "the same again goes home");
    r.key(Key::Right);
    r.key(Key::Right);
    r.key(Key::Left);
    ok(r.tp.pat == 1 && r.ui->sel() == 4, "HOME: the arrows change the Ground, the lane stays");
    r.key(Key::Left);
    r.key(Key::Left);
    ok(r.tp.pat == 0, "and stop at the first");
    r.tap(0);
    r.step();
    ok(r.ui->mode() == Mode::Step, "STEP mode");
    auto L = r.ln();
    const uint8_t before = L.st[2].ov;
    r.tap(2);
    ok(L.st[2].ov != before && r.ui->cursor() == 2, "tap toggles step 3 and moves the cursor");
    r.tap(2);
    ok(L.st[2].ov == before, "second tap restores it");
    r.key(Key::Right);
    ok(r.ui->stepPage() == 1, "the right arrow goes eight steps on");
    r.key(Key::Left);
    ok(r.ui->stepPage() == 0, "the left arrow back");
    r.tap(1);
    r.step();
    r.turn(5, 4);
    ok(L.st[1].vel == 104, "B2 velocity on the cursor step");
    r.turn(4, 3);
    ok(L.st[1].note == 3, "B1 note offset");
    r.lockStep(3, viewOf(Place::Body).key);
    ok(r.ui->lockOpen() && r.ui->lockIdx() == 3 && r.ui->lockLane() == r.ui->sel(), "step 4 held and BODY: its lock");
    namespace pr = engines::prism;
    const int16_t* own = r.pj->sounds[r.ui->part()].params;
    const int base0 = own[pr::CUTOFF];
    r.page(enginePage("FILTER"));
    ok(r.ui->mode() == Mode::Sound && r.ui->lockOpen(), "a sound page keeps the lock");
    r.turn(0, 6);
    ok(L.st[3].lockValue(pr::CUTOFF, -1) > base0,
       "cutoff lock stored on the step: " + std::to_string(L.st[3].lockValue(pr::CUTOFF, -1)));
    ok(own[pr::CUTOFF] == base0, "the sound's own cutoff untouched");
    ok(r.cell(0).lock && std::string(r.cell(0).tag.c_str()) == "LOCK", "the locked cell is marked");
    r.tap(4);
    ok(r.ui->lockOpen() && r.ui->lockIdx() == 4, "a tap moves the lock to step 5");
    r.turn(1, -4);
    ok(L.st[4].hasLock(pr::RESO), "reso lock on step 5");
    r.key(Key::Right);
    ok(r.ui->page() == enginePage("ENVELOPE") && r.ui->lockOpen(), "the arrows move BODY's faces and keep the lock");
    r.turn(7, 1);
    ok(L.st[4].hasLock(pr::RELEASE), "AMP's RELEASE is lockable");
    r.key(Key::Left);
    r.marked(Key::Clear);
    ok(L.st[4].nLocks == 0, "CLEAR removes the step's locks");
    r.tap(4);
    ok(!r.ui->lockOpen(), "tapping the locked step leaves lock mode");
    ok(r.ui->mode() == Mode::Sound, "still on the sound page");
    r.home();
    ok(r.ui->mode() == Mode::Play && !r.ui->lockOpen(), "going to PLAY clears a lock");
    ok(L.st[3].lockValue(pr::CUTOFF, -1) > base0, "the lock on step 4 survived");
}

static void testSampler() {
    Rig r;
    r.tap(7);
    ok(r.ui->sel() == 7 && r.ui->part() == 7, "layer key 8 selects the sampler lane");
    r.house(1);
    ok(r.val(1) == "Kick 808" && r.label(1) == "KICK" && r.cell(1).tag == "1/2",
       "NOTES' second knob is the sample on a sampler lane, with its folder and its place in it");
    r.turn(1, 1);
    ok(std::string(r.lib->items[r.lane(7).sample()].name) == "Kick Punch" && r.sv.auditions.size() == 1,
       "it changes (and auditions) the lane's sample");
    r.turn(1, -1);
    r.home();
    r.key(Key::Flt1);
    ok(r.ui->mode() == Mode::Sound && r.ui->page() == PG_SMP, "EXCITE opens the SAMPLE face on a sampler lane");
    const int st0 = r.lane(7).smpParam(PG_SMP, 1);
    const Sound other = r.pj->sounds[2];
    r.turn(1, 10);
    ok(r.lane(7).smpParam(PG_SMP, 1) == st0 + 10, "START moves the lane's own start point");
    ok(memcmp(&other, &r.pj->sounds[2], sizeof other) == 0, "another lane's sound is not touched");
    r.key(Key::Flt1);
    ok(r.ui->mode() == Mode::Play, "pressing the key again goes home");
    r.key(Key::Flt1);
    r.key(Key::Flt2);
    ok(r.ui->page() == PG_SFLT, "moving between sound places");
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "L from a sound page");
    r.key(Key::Osc1);
    ok(r.ui->mode() == Mode::World && r.ui->place() == Place::World, "WORLD opens its page (U04)");
    r.key(Key::Osc1);
    ok(r.ui->mode() == Mode::Play, "and its key again goes home");
    r.page(PG_SAMP);
    r.turn(1, 1);
    ok(r.lane(7).smpParam(PG_SAMP, 7) == 1, "AMP page works for a sampler lane (choke group)");
    r.home();
    r.step();
    r.lockStep(2, Key::Flt1);
    ok(r.ui->lockOpen() && r.ui->page() == PG_SMP, "a step held and EXCITE on the sampler lane: its lock");
    r.turn(1, 5);
    ok(r.lane(7).st[2].hasLock(lockKey(PG_SMP, 1)), "sample START can be p-locked");
    r.key(Key::Flt1);
    r.ui->tick();
    ok(r.ui->mode() == Mode::Step && !r.ui->lockOpen(),
       "the key again with a lock open goes back to STEP, the lock closed");
    r.home();
    r.tap(7);
    r.step();
    r.key(Key::PartK);
    ok(r.ui->mode() == Mode::Browse && r.ui->browseCount() == 2 && r.ui->browseItem(r.ui->browseIdx()) == 0,
       "the browser lists samples for a sampler part, in the folder of the lane's sample");
    r.turn(1, -1);
    ok(r.ui->browseCat() == 0 && r.ui->browseCount() == r.lib->count, "CATEGORY still has ALL");
    r.turn(4, 2);
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Browse && r.lane(7).sample() == 2,
       "three bars assigns the sample, and the shelf stays for the next one");
    r.key(Key::PartK);
    ok(r.ui->mode() == Mode::Step, "its key goes back to where you were");
    r.key(Key::PartK);
    r.turn(1, 1);
    ok(r.ui->browseCat() == r.lib->items[2].cat + 1, "category filter");
    r.key(Key::PartK);
    ok(r.ui->mode() == Mode::Step, "the browser key again goes back");
    r.home();
    r.tap(7);
    r.key(Key::PartK);
    r.turn(3, -1);
    ok(partEd(*r.pj, 7).type == PT_SAMPLER && has(r.toast(), GLYPH_KNOB " + TURN CHANGES TYPE"),
       "INSTRUMENT needs the knob key");
    r.farTurn(3, 1);
    ok(r.pj->sounds[7].engine == core::unit::Prism && r.val(0) == "ALL" && r.ui->browseCount() > 0 &&
           r.val(3) == "PRISM",
       "TYPE turns the lane's sound into a PRISM");
    r.key(Key::Flt1);
    ok(r.ui->page() == enginePage("OSC"), "and EXCITE now opens the oscillator face");
    r.home();
    r.key(Key::PartK);
    r.farTurn(3, -1);
    ok(partEd(*r.pj, 7).type == PT_SAMPLER, "and back");
    r.home();
    r.tap(7);
    const int st8 = r.lane(8).smpParam(PG_SMP, 1);
    r.lane(7).smpParam(PG_SMP, 1) = 33;
    r.lane(7).st[5].ov = 1;
    r.key(Key::Copy);
    r.tap(8);
    r.key(Key::Paste);
    ok(r.lane(8).smpParam(PG_SMP, 1) == st8 && r.lane(8).st[5].ov && isSampler(*r.pj, 8),
       "paste copies the steps and keeps the lane's own sound");
    {
        LaneHead *heads = r.pj->grounds[r.tp.pat].lanes, was = heads[7], was8 = heads[8];
        setSource(heads[7], SRC_FOLLOW);
        heads[7].follow = 8;
        r.tap(7);
        r.key(Key::Copy);
        r.tap(8);
        r.key(Key::Paste);
        ok(heardFrom(heads[8]) == SRC_FOLLOW && heads[8].follow != 8,
           "a lane pasted onto the one it follows does not follow itself");
        heads[7] = was;
        heads[8] = was8;
    }
    {   // 32 with 20 hits, a phrase of 16 taken and left
        LaneHead &h = r.pj->grounds[r.tp.pat].lanes[7], was = h;
        setSource(h, SRC_PHRASE);
        h.len = 16;
        h.euK = 20;
        h.euR = 19;
        fitHits(h);
        ok(h.euK == 20 && h.euR == 19, "a lane on a phrase keeps the HITS and ROTATE it had");
        setSource(h, SRC_EUCLID);
        fitHits(h);
        ok(h.euK == 16 && h.euR == 3, "... and back on EUCLID they fit its length");
        h = was;
    }
    // drum lane: sample per step
    r.home();
    r.tap(7);
    r.step();
    r.pickStep(2);
    r.step(1);
    ok(r.ui->mode() == Mode::Notes && !has(r.toast(), "NOTES"),
       "the fork with a step picked: NOTES, with the sample per step on a drum lane; the footer names it, no message does");
    ok(r.label(0) == "STEP SAMPLE" && r.val(0) == "LANE", "the knob STEP SAMPLE, the step plays the lane's sample");
    const int s0 = r.lane(7).sample();   // (the engine swap put the lane back on its default sample)
    r.turn(0, 1);
    ok(r.lane(7).st[2].lockValue(lockKey(PG_SMP, 0), -1) == s0 + 1 && r.lane(7).sample() == s0,
       "turning the knob gives step 3 its own sample: the one after the lane's, in its folder");
    ok(r.val(0) == r.lib->items[s0 + 1].name, "the knob shows it");
    r.turn(0, -5);
    ok(!r.lane(7).st[2].hasLock(lockKey(PG_SMP, 0)) && r.val(0) == "LANE",
       "all the way down: back to the lane's sample");
}

// The dice are counted, not streamed; the queue is in musical time.
struct ProbeLog {
    std::vector<core::ProbeEvent> ev;
    static void sink(void* ctx, const core::ProbeEvent& e) { static_cast<ProbeLog*>(ctx)->ev.push_back(e); }
    int count(core::ProbeKind k, int lane, int why = -1) const {
        int n = 0;
        for (const auto& e : ev) n += e.kind == k && e.a == lane && (why < 0 || e.c == why);
        return n;
    }
};

static void testCounterDiceAndTicks() {
    auto run = [](bool muteLane3, ProbeLog* log, std::vector<uint64_t>& lane4) {
        Rig r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true)
                for (auto s : l.st) s.prob = 50;
        r.lane(2).mute = muteLane3 ? 1 : 0;
        if (log) r.seq->setProbe(&ProbeLog::sink, log);
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run(4000);
        for (auto& o : r.rec.ons)
            if (o.lane == 3) lane4.push_back(o.at);
        return r.rec.ons.size();
    };
    std::vector<uint64_t> open, muted;
    ProbeLog log;
    const size_t all = run(false, nullptr, open), fewer = run(true, &log, muted);
    ok(!open.empty() && fewer < all, "lane 3 muted plays fewer notes");
    ok(open == muted,
       "muting lane 3 leaves lane 4's probability hits unchanged (" + std::to_string(open.size()) + " hits)");
    const int hits = log.count(core::ProbeKind::Hit, 3),
              dropped = log.count(core::ProbeKind::Silenced, 3, (int)core::Why::Probability);
    ok(hits > 0 && dropped > 0 && hits == (int)muted.size(),
       "the probe trace: lane 4's hits and its PROB drops, one record each");
    ok(log.count(core::ProbeKind::Silenced, 2, (int)core::Why::Muted) > 0 && log.count(core::ProbeKind::Hit, 2) == 0,
       "a muted lane's hits are Silenced: Muted");

    {
        Rig r;
        ProbeLog full;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) {
                l.mute = 0;
                l.eu = 0;
                l.n = 16;
                l.arp.mode = 0;
                for (int i = 0; i < 16; ++i) {   // 16 a lane: a Ground's lock pool holds 512
                    auto s = l.st[i];
                    s.ov = baseHit(l, i, false) ? 0 : 1;
                    s.prob = 100;
                    s.chord = kChordCount - 1;
                    s.gate = 127;
                    s.strum = 120;
                }
            }
        r.pj->bpm = 240;   // a wide strum: starts pile up behind the long gates' ends
        int big = 0, notes = 0;
        for (int c = 0; c < kChordCount; ++c) {
            int v[kMaxChordNotes];
            const int n = chordNotes(48, c, 0, 0, v);
            if (n > notes) {
                notes = n;
                big = c;
            }
        }
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true)
                for (int i = 0; i < 16; ++i) l.st[i].chord = (uint8_t)big;
        r.seq->setProbe(&ProbeLog::sink, &full);
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        int most = 0;
        for (int b = 0; b < 3000; ++b) {
            r.run(1);
            most = std::max(most, r.seq->pending());
        }
        int dropped = 0;
        for (const auto& e : full.ev)
            dropped += e.kind == core::ProbeKind::Silenced && e.c == (int)core::Why::QueueFull;
        ok(dropped > 0,
           "a start the full queue cannot take is reported Silenced: QueueFull (" + std::to_string(dropped) +
               " dropped, " + std::to_string(most) + " queued at most)");
    }

    {
        Rig r;
        for (auto s : r.lane(0).st) s.prob = 50;
        auto play = [&]() {
            r.rec.ons.clear();
            r.tp.playing = 1;
            r.tp.playGen = r.tp.playGen + 1;
            r.tp.gstep = -1;
            r.tp.pstep = 0;
            r.run(3000);
            std::vector<uint64_t> t;
            for (auto& o : r.rec.ons)
                if (o.lane == 0) t.push_back(o.at - r.rec.ons[0].at);
            r.tp.playing = 0;
            r.run(2000);
            return t;
        };
        const auto a = play();
        const auto b = play();
        r.seq->reseed(12345);
        const auto c = play();
        r.seq->reseed();
        const auto d = play();
        ok(!a.empty() && a == b, "two PLAYs of a PROB pattern give the same hits (" + std::to_string(a.size()) + ")");
        ok(c != a && d == a, "a deliberate reseed draws other dice; back to the default seed, the take comes back");
    }

    // what is queued is re-timed from the next step on
    {
        Rig r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto a = r.lane(0);
        a.mute = 0;
        a.eu = 0;
        a.n = 16;
        a.arp.mode = 0;
        for (auto s : a.st) s.ov = 0;
        // three steps long
        a.st[0].ov = 1;
        a.st[0].gate = 96;
        a.st[0].chord = 0;
        a.st[0].strum = 0;
        a.st[0].prob = 100;
        r.pj->swing = 0;
        r.pj->bpm = 120;
        const double L = 44100.0 * 60 / 120 / 4;
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run(10);
        r.pj->bpm = 60;   // twice as long from step 1
        r.run(2000);
        uint64_t on = 0, off = 0;
        for (auto& o : r.rec.ons)
            if (o.lane == 0) {
                on = o.at;
                break;
            }
        for (auto& f : r.rec.offs)
            if (f.part == a.part) {
                off = f.at;
                break;
            }
        const double want = L + 2 * (2 * L);
        ok(on == 0 && fabs((double)(off - on) - want) <= 1.0,
           "the gate follows the tempo from the step after the change: " + std::to_string(off - on) + " of " +
               std::to_string(want));
    }
}

static void testChordsArpSequencer() {
    Rig r;
    for (int l_i = 0; l_i < kLanes; ++l_i)
        if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
    auto a = r.lane(0);
    auto d = r.lane(7);
    for (LaneEd* l : {&a, &d}) {
        l->mute = 0;
        l->eu = 0;
        l->n = 8;
        for (auto s : l->st) s.ov = 0;
        l->st[0].ov = 1;
    }
    a.st[0].chord = 2;
    d.st[0].chord = 1;
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(4);
    int synth = 0, smp = 0;
    for (auto& o : r.rec.ons) {
        synth += o.part == 0;
        smp += o.part == 7;
    }
    ok(synth == 3, "a minor chord on a CATHODE lane plays 3 notes: " + std::to_string(synth));
    ok(smp == 3, "a major chord on a sampler lane plays 3 pitched hits: " + std::to_string(smp));
    bool rel = true;
    for (auto& o : r.rec.ons)
        if (o.part == 7 && !(o.pitch == 0 || o.pitch == 4 || o.pitch == 7)) rel = false;
    ok(rel, "on a sampler lane the notes are pitch offsets in semitones");
    r.rec.ons.clear();
    r.tp.playing = 0;
    r.run(1);
    r.rec.ons.clear();
    r.rec.offs.clear();
    a.st[0].chord = 1;
    a.st[0].strum = 40;
    d.mute = 1;
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(200);
    std::vector<uint64_t> at;
    for (auto& o : r.rec.ons)
        if (o.lane == 0 && at.size() < 3) at.push_back(o.at);
    ok(at.size() == 3 && at[1] - at[0] == 1764 && at[2] - at[1] == 1764,
       "strum 40 ms spreads the chord: " + (at.size() == 3 ? std::to_string(at[1] - at[0]) : std::string("?")));
    r.tp.playing = 0;
    r.run(1);
    r.rec.ons.clear();
    r.rec.offs.clear();
    a.st[0].strum = 0;
    a.arp = {1, 3, 1, 50};
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(150);
    std::vector<Rec::On> ar;
    for (auto& o : r.rec.ons)
        if (o.lane == 0 && ar.size() < 4) ar.push_back(o);
    // step 1 is even, so swing stretches it and the arp with it
    const double sub = 44100.0 * 60 / r.pj->bpm / 4 / 4 * (1.0 + r.pj->swing / 100.0);
    ok(ar.size() == 4 && ar[1].at - ar[0].at == (uint64_t)(sub + 0.5) && ar[0].pitch == a.root &&
           ar[1].pitch == a.root + 4 && ar[2].pitch == a.root + 7 && ar[3].pitch == a.root,
       "arp x4: four notes across the swung step, up through the chord");
    r.run(2000);
    ok(r.rec.offs.size() >= 4, "notes are released");
    bool gateOk = false;
    for (auto& f : r.rec.offs)
        if (f.part == 0 && f.pitch == a.root) {
            gateOk = f.at - ar[0].at == (uint64_t)(sub * 0.5);
            break;
        }
    ok(gateOk, "the arp gate is a percentage of the sub-step");
    r.tp.playing = 0;
    r.run(1);
    r.rec.ons.clear();
    a.arp.mode = 0;
    a.st[0].chord = 0;
    a.st[0].setLock(lockKey(PG_FLT1, 1), 99);
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(3);
    ok(!r.rec.ons.empty() && r.rec.ons[0].nLocks == 1 && r.rec.ons[0].locks[0].value == 99,
       "a locked step passes its locks to the note");
    r.tp.playing = 0;
    r.run(1);
    r.rec.ons.clear();
    a.root = 48;
    a.st[0].note = 1;
    r.pj->key = 0;
    r.pj->scale = 1;
    d.mute = 0;
    d.st[0].note = 1;
    d.st[0].chord = 0;
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(3);
    int sp = -99, dp = -99;
    for (auto& o : r.rec.ons) {
        if (o.lane == 0) sp = o.pitch;
        if (o.lane == 7) dp = o.pitch;
    }
    ok(sp == 48 && dp == 1, "C major: C#3 on a synth plays C3; the drum lane keeps +1");
    r.pj->scale = 0;
    r.tp.playing = 0;
    r.run(2000);
    r.rec.ons.clear();
    r.rec.offs.clear();
    a.st[0].note = 0;
    a.st[0].gate = 127;
    d.mute = 1;
    r.tp.playing = 1;
    r.tp.gstep = -1;
    r.tp.pstep = 0;
    r.run(2);
    r.tp.playing = 0;
    r.run(800);   // a gate of 127/32 steps is ~22k frames at 118 BPM
    ok(r.rec.ons.size() == 1 && r.rec.offs.size() == 1, "STOP: the sounding note still gets its release");
    ok(r.seq->pending() == 0, "nothing left in the queue");
}

static void testLaneTrack() {   // HOME's track of a lane a world plays: the last pass of the hit ring
    constexpr uint32_t kStep = cap::kTicksPerStep;
    auto own = std::make_unique<Project>();
    makeDefaultProject(*own);
    LaneHead& h = own->grounds[1].lanes[2];
    h.over = 1;
    h.len = 16;
    auto track = [&](const HitRing& r) {
        LaneTrack t;
        trackOf(r, *own, own->grounds[1], 2, false, t);
        return t;
    };
    auto places = [](const LaneTrack& t) {
        int n = 0;
        for (uint8_t v : t.at) n += v != 0;
        return n;
    };
    HitRing ring;
    ring.restart();
    ok(places(track(ring)) == 0, "nothing played: an empty track");
    // the pass before: overwritten when the head passed it
    ring.keep(2, 3 * kStep, 1, 0, 100, 16, kNoStep);
    ring.keep(2, 9 * kStep, 1, 0, 90, 16, kNoStep);
    ring.keep(2, 18 * kStep + kStep / 2, 1, 0, 80, 16, kNoStep);
    ring.keep(2, 19 * kStep, 0, 0, 70, 16, kNoStep);
    ring.keep(2, 20 * kStep, 1, 0, 60, 16, 4);
    ring.keep(2, 23 * kStep, 1, 0, 50, 16, kNoStep);   // decided ahead of the playhead
    ring.mark(21, 21);
    LaneTrack t = track(ring);
    ok(places(t) == 2 && t.at[2 * 4 + 2] == 80 && t.at[9 * 4] == (90 | LaneTrack::kBefore),
       "this pass bright where it fell, the one before dim ahead of the head, nothing else");
    ring.mark(21, 5);
    t = track(ring);
    ok(t.at[2 * 4 + 2] == 80 && places(t) == 2, "the place is the Ground's, not the run's");
    setSource(h, SRC_PHRASE);
    ok(places(track(ring)) == 3, "a phrase's hits are its steps: they show");

    auto pj = std::make_unique<Project>();
    makeDefaultProject(*pj);
    LaneHead& l = pj->grounds[0].lanes[7];
    for (Ground& g : pj->grounds) setSource(g.lanes[7], SRC_STEPS);
    for (Ground& g : pj->grounds)
        for (int i = 0; i < g.lanes[7].len; ++i) setStepOn(stepAt(g, 7, i), false);
    l.over = 1;
    l.world = 0;
    pj->grounds[0].worlds[0].type = core::kNoUnit;
    ok(!lanePlays(*pj, 7), "an empty world slot plays nothing");
    pj->grounds[0].worlds[0].type = core::unit::Fireflies;
    ok(lanePlays(*pj, 7), "a world's lane plays, so MIX never calls it silent");
}

static void testLaneKeysPlay() {
    Rig r;
    r.run(1);
    const uint64_t t0 = r.seq->sampleClock();
    const size_t n0 = r.rec.ons.size();
    for (int i = 0; i < kLanes; ++i) {
        r.ui->layerDown(i, 7, (uint16_t)(3 * i));
        r.ui->layerUp(i);
    }
    r.run(1);
    ok(r.rec.ons.size() == n0 + kLanes,
       "ten lane keys, ten notes: none dropped (" + std::to_string(r.rec.ons.size() - n0) + ")");
    bool where = true, who = true, vel = true;
    for (int i = 0; i < kLanes && n0 + i < r.rec.ons.size(); ++i) {
        const Rec::On& o = r.rec.ons[n0 + i];
        where = where && o.at == t0 + (uint64_t)(3 * i);
        who = who && o.lane == i;
        vel = vel && std::fabs(o.vel - 100 / 127.0f) < 1e-4f;
    }
    ok(where, "each plays on the sample it was pressed on, keeping the taps' spacing");
    ok(who && vel, "each plays its own lane, at the one fixed velocity");
    ok(r.ui->sel() == kLanes - 1, "and selects its lane");
    r.tp.fill = 1;
    r.tap(2);
    r.run(1);
    ok(r.rec.ons.back().lane == 2 && r.rec.ons.back().vel > 0.999f, "FILL held: the accent");
    r.tp.fill = 0;
    const size_t n1 = r.rec.ons.size();
    r.ui->keyDown(Key::Shift);
    r.tap(5);
    r.ui->keyUp(Key::Shift);
    r.run(1);
    ok(r.rec.ons.size() == n1 && r.ui->sel() == 5, "SHIFT + lane key selects silently");
    r.run(2000);
    ok(r.seq->pending() == 0 && r.rec.offs.size() >= r.rec.ons.size() - n0 - 0,
       "every played note is let go (one step long, stopped or not)");
    r.house(0);   // the lane keys edit steps there, they never play
    const size_t n2 = r.rec.ons.size();
    r.tap(0);
    r.run(1);
    ok(r.rec.ons.size() == n2, "on STEP a lane key toggles a step and plays nothing");
}

static void testStepRecord() {
    Rig r;
    r.pj->swing = 0;
    Ground& g = r.pj->grounds[0];
    LaneHead& ln = g.lanes[9];
    setSource(ln, SRC_STEPS);
    for (int i = 0; i < ln.len; ++i) setStepOn(stepAt(g, 9, i), false);
    const double stepS = 44100.0 * 60 / r.pj->bpm / 4;
    r.key(Key::Play);
    const uint64_t s0 = r.seq->sampleClock();   // step 0 falls on the start of the next block
    auto tapAt = [&](double steps) {   // a lane-10 tap; its block is the one before it plays
        const uint64_t target = s0 + (uint64_t)(steps * stepS + 0.5);
        while (r.seq->sampleClock() + 32 <= target) {
            r.ui->tick();
            r.run(1);
        }
        r.ui->layerDown(9, 0, (uint16_t)(target - r.seq->sampleClock()));
        r.ui->layerUp(9);
        r.run(1);
    };
    r.ui->keyDown(Key::Rec);
    ok(r.ui->stepRecording(), "REC held while playing: the lane keys write");
    tapAt(5.25);
    tapAt(6.9);
    r.ui->keyUp(Key::Rec);
    ok(r.ui->mode() == Mode::Play, "REC let go after playing: the recorder stays shut");
    r.ui->tick();
    ok(stepOn(stepAt(g, 9, 5)) && stepAt(g, 9, 5).micro == 6,
       "the late tap is step 6, 6 ticks late: " + std::to_string(stepAt(g, 9, 5).micro));
    ok(stepOn(stepAt(g, 9, 7)) && stepAt(g, 9, 7).micro == -2,
       "the early tap is step 8, 2 ticks early: " + std::to_string(stepAt(g, 9, 7).micro));
    int on = 0;
    for (int i = 0; i < ln.len; ++i) on += stepOn(stepAt(g, 9, i));
    ok(on == 2, "two taps, two steps: " + std::to_string(on));
    tapAt(9.0);
    r.ui->tick();
    ok(!stepOn(stepAt(g, 9, 9)), "without REC a tap only plays");
    r.ui->keyDown(Key::Rec);
    r.key(Key::Play);
    r.ui->keyUp(Key::Rec);
    ok(r.tp.playing && r.ui->stepRecording(),
       "REC + PLAY: recording stays on with both hands free (and it does not stop the run)");
    r.key(Key::Rec);
    ok(!r.ui->stepRecording() && has(r.ui->toast() ? r.ui->toast() : "", "REC OFF"), "REC again: off");
    r.key(Key::Rec);
    ok(r.ui->stepRecording() && r.ui->mode() == Mode::Play && has(r.toast(), "REC ON"),
       "REC tapped while playing records the beat");
    tapAt(16 * 4 + 11.0);
    r.ui->tick();
    ok(stepOn(stepAt(g, 9, 11)), "what the lane key plays is written");
    r.key(Key::Stop);
    ok(!r.ui->stepRecording() && !r.ui->recWaits(), "STOP ends the take");
    r.key(Key::Rec);
    ok(r.ui->recWaits() && has(r.toast(), "WAITS FOR PLAY"), "REC tapped while stopped waits");
    r.key(Key::Play);
    ok(r.ui->stepRecording(), "and records from PLAY on");
    r.key(Key::Rec);
    ok(!r.ui->stepRecording() && r.tp.playing, "tapped again: off, and the song plays on");
    r.shiftKey(Key::Rec);
    ok(r.ui->mode() == Mode::Record || has(r.ui->toast() ? r.ui->toast() : "", "DEVICE ONLY"),
       "SHIFT + REC opens the audio recorder");
}

// behind the lane's eight knobs, nine dots held shows everything's
static void testTheatrePump() {   // PUMP says why when nothing would be heard of it
    Rig r;
    r.home();
    r.key(Key::Mixer);
    r.ui->turn(5, 1);
    ok(has(r.toast(), "LANE 1 PUMPS OTHERS"), "the lane the others follow: " + r.toast());
    {   // dim on that lane, it says the same
        Rig h;
        h.home();
        h.ui->keyDown(Key::Spare);
        ok(has(h.label(6), "PUMP 1") && h.cell(6).idle,
           "HOME, the knob key held: PUMP 1 is dim on the lane that pumps: " + h.label(6));
        h.ui->turn(6, 1);
        ok(has(h.toast(), "LANE 1 PUMPS OTHERS"), "and its turn says why: " + h.toast());
        h.ui->keyUp(Key::Spare);
    }
    r.sv.now += 5000;
    r.key(Key::Down);
    r.ui->turn(5, 1);
    ok(!has(r.toast(), "PUMP"), "a lane that pumps says nothing: " + r.toast());
    r.pj->fx.comp[kFxDuckDepth] = 0;
    r.ui->turn(5, 1);
    ok(has(r.toast(), "PUMP'S PAGE: DEPTH 0"), "nor does it pump with no DEPTH: " + r.toast());
    const auto length = [&] {
        r.sv.now += 5000;
        r.ui->tick();
        r.shiftKey(Key::Mixer);
        ok(r.label(5) == "PUMP LENGTH", "the gold one: " + r.label(5));
        r.ui->turn(5, r.pj->fx.comp[kFxDuckRelease] > 60 ? -2 : 2);
        const std::string t = r.toast();
        r.key(Key::Mixer);
        return t;
    };
    std::string said = length();
    ok(has(said, "PUMP'S PAGE: DEPTH 0"), "LENGTH with no DEPTH: " + said);
    r.pj->fx.comp[kFxDuckDepth] = 80;
    said = length();
    ok(!has(said, "PUMP"), "LENGTH that is heard says nothing: " + said);
    for (Sound& s : r.pj->sounds) s.colour[engines::colour::DUCK] = 0;
    said = length();
    ok(has(said, "NO LANE HAS PUMP"), "LENGTH with no lane to hold down: " + said);
}

static void testTheatreReach() {   // how few gestures each knob takes
    Rig r;
    r.home();
    r.key(Key::Mixer);
    r.ui->layerDown(4);
    r.ui->layerUp(4);
    r.ui->turn(5, 60);
    ok(r.pj->sounds[4].colour[engines::colour::DUCK] == 600, "the bass pumps, from HOME in two presses and one turn");
    for (int page = 0; page < MixPages::PAGES; ++page) {
        Rig s;
        s.home();
        const MixPages::Run run = MixPages::runOf(page);
        if (page >= MixPages::Filter) s.shiftKey(viewOf(run.key).key);
        else s.key(viewOf(run.key).key);
        const int at = page - run.first, back = run.n - at;
        for (int k = 0; k < std::min(at, back); ++k) s.key(at <= back ? Key::Right : Key::Left);
        ok(s.ui->mixPages().page() == page && std::min(at, back) <= 2,
           "its key and two arrows at most: page " + std::to_string(page));
    }
}

static void testTheatreLayers() {
    Rig r;
    r.home();
    r.key(Key::Mixer);
    const auto rests = [&] {
        r.sv.now += 301;
        r.ui->tick();
    };
    ok(r.label(0) == "REVERB 1" && r.label(1) == "PAN 1" && r.label(5) == "PUMP 1" && r.label(7) == "LEVEL 1",
       "the lane's: " + r.labels(0) + "," + r.labels(4));
    const uint32_t lane = r.cell(0).col;
    r.shiftKey(Key::Mixer);
    ok(r.label(0) == "ALL FILTER" && r.label(1) == "WIDTH" && r.label(2) == "LOW" && r.label(3) == "HIGH" &&
           r.label(4) == "COMP" && r.label(5) == "PUMP LENGTH" && r.label(7) == "MAIN",
       "everything's: " + r.labels(0) + "," + r.labels(4));
    ok(r.cell(0).col != lane, "in gold");
    const int main = r.pj->master;
    r.ui->turn(7, -1);
    ok(r.pj->master == main - 1, "a click there is one value");
    rests();
    const int16_t filter = r.pj->fx.punch[kPunchAmount];
    r.key(Key::Mixer);
    r.ui->turn(0, 4);   // REVERB, then FILTER with the same knob: two gestures
    rests();
    const int16_t send = r.pj->sounds[0].colour[engines::colour::REVERB];
    r.shiftKey(Key::Mixer);
    r.turn(0, -6);
    ok(r.pj->fx.punch[kPunchAmount] != filter, "FILTER turns");
    r.key(Key::SongK);
    ok(send && r.pj->fx.punch[kPunchAmount] == filter && r.pj->sounds[0].colour[engines::colour::REVERB] == send,
       "UNDO takes the gold turn alone");
    rests();
    r.turn(4, 2);   // COMP
    rests();
    r.key(Key::Mixer);
    r.ui->keyDown(Key::Spare);
    r.sv.now += 2000;
    r.ui->tick();
    UiFrameState held;
    r.ui->frame(held);
    ok(!held.shiftMap, "the knob key held never draws the key map");
    r.ui->keyUp(Key::Spare);
    rests();
    r.shiftKey(Key::Ok);
    ok(r.ui->mode() == Mode::Mixer && r.ui->face() == 0 && has(r.toast(), "SAVED: "),
       "nine dots + three bars saves the song and goes nowhere: " + r.toast());
    r.key(Key::Mixer);
    r.key(Key::Mixer);
    if (r.ui->mode() != Mode::Mixer) r.key(Key::Mixer);
    ok(r.ui->face() == 0, "MIX opens on the theatre");
    const Ground before = r.pj->grounds[0];
    r.key(Key::Clear);
    ok(!memcmp(&before, &r.pj->grounds[0], sizeof before) && has(r.toast(), "AGAIN EMPTIES 1 "),
       "the small ring is the lane's here too, and asks: " + r.toast());
    r.marked(Key::Clear);
    ok(!memcmp(&before, &r.pj->grounds[0], sizeof before) && has(r.toast(), "NOTHING MARKED"),
       "with three bars it says that nothing is marked: " + r.toast());
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Mixer && has(r.toast(), "NOTHING TO PICK"),
       "three bars has nothing to pick here, says so, and stays: " + r.toast());
}

static void testTheatreLock() {
    Rig r;
    r.home();
    setSource(r.pj->grounds[0].lanes[2], SRC_STEPS);
    r.tap(2);
    r.house(0);
    r.lockStep(3, Key::Mixer);
    ok(r.ui->ps.lockOn && r.ui->mode() == Mode::Mixer, "a step held and MIX: its lock");
    const int16_t level = r.pj->sounds[2].colour[engines::colour::LEVEL];
    r.turn(0, -8);
    ok(r.pj->sounds[2].colour[engines::colour::LEVEL] == level && r.cell(0).lock, "LEVEL is the step's own");
    r.sv.now += 400;
    r.ui->tick();
    const int16_t corner = r.pj->sounds[2].colour[engines::colour::LOW_FREQ];
    r.farTurn(2, 5);
    ok(r.pj->sounds[2].colour[engines::colour::LOW_FREQ] == corner && r.pj->grounds[0].nLocks > 1,
       "LOW FREQ, behind LOW, is the step's own too");
}

static void testLaneKeyHands() {
    Rig r;
    auto plays = [&](int lane) {
        LiveHit h;
        while (r.tp.live.pop(h)) {}
        r.tap(lane);
        bool any = false;
        while (r.tp.live.pop(h)) any = any || h.lane == lane;
        return any;
    };
    for (Key k : {Key::Flt1, Key::Flt2, Key::Grit, Key::Amp, Key::ModK, Key::PartK}) {
        r.home();
        r.key(k);
        ok(r.ui->mode() != Mode::Play && plays(3) && r.ui->ps.sel == 3,
           "a sound page: the lane key plays and selects (key " + std::to_string((int)k) + ", mode " +
               std::to_string((int)r.ui->mode()) + ")");
        r.ui->keyDown(Key::Shift);
        ok(!plays(4) && r.ui->ps.sel == 4, "with nine dots held it selects in silence");
        r.ui->keyUp(Key::Shift);
    }
    r.home();
    r.key(Key::Mixer);
    ok(!plays(5) && r.ui->ps.sel == 5 && r.ui->mode() == Mode::Mixer,
       "MIX: the lane key selects in silence and stays on the page");
    r.ui->keyDown(Key::Shift);
    ok(!plays(4) && r.ui->ps.sel == 4, "with nine dots held it selects in silence there too");
    r.ui->keyUp(Key::Shift);
    {   // the song plays: lanes held to balance them are not struck
        for (int l = 1; l < 4; ++l) {
            setSource(r.pj->grounds[0].lanes[l], SRC_STEPS);
            for (int i = 0; i < r.pj->grounds[0].lanes[l].len; ++i) setStepOn(stepAt(r.pj->grounds[0], l, i), false);
        }
        r.key(Key::Play);
        r.key(Key::Rec);
        ok(r.tp.playing && r.ui->stepRecording(), "MIX: it plays and REC is on");
        LiveHit h;
        while (r.tp.live.pop(h)) {}
        for (int i = 0; i < 300; ++i) {
            r.run(8);
            r.ui->tick();
        }
        const Ground before = r.pj->grounds[r.tp.pat];
        const auto level = [&](int l) { return r.pj->sounds[l].colour[engines::colour::LEVEL]; };
        const int16_t was[] = {level(1), level(2), level(3)};
        for (int i = 1; i < 4; ++i) {
            r.ui->layerDown(i, 0, 0);
            r.run(1);
        }
        r.ui->turn(7, -10);
        ok(level(1) < was[0] && level(2) < was[1] && level(3) < was[2], "and the lanes held still turn together");
        for (int i = 1; i < 4; ++i) r.ui->layerUp(i);
        for (int i = 0; i < 64; ++i) {
            r.run(8);
            r.ui->tick();
        }
        ok(r.ui->ps.sel == 3 && !memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof before),
           "MIX: while the song plays a lane key picks in silence, and REC writes nothing");
        r.key(Key::Rec);
        r.key(Key::Stop);
    }
    r.home();
    r.tap(1);
    r.ui->keyDown(Key::Mute);
    ok(!r.lane(1).mute && r.ui->muteHeld(), "M down: nothing yet");
    ok(!plays(4) && !plays(6), "M held: the lane keys make no sound");
    r.ui->keyUp(Key::Mute);
    ok(r.lane(4).mute && r.lane(6).mute && !r.lane(1).mute && r.ui->ps.sel == 1,
       "lanes 5 and 7 are muted; the selected lane is neither muted nor changed");
    r.ui->keyDown(Key::Mute);
    r.tap(4);
    r.tap(6);
    r.ui->keyUp(Key::Mute);
    ok(!r.lane(4).mute && !r.lane(6).mute, "again: they are back");
    r.key(Key::Mute);
    ok(r.lane(1).mute, "a tap of M: the selected lane");
    r.key(Key::Mute);
    r.key(Key::Play);
    r.run(200);
    r.ui->keyDown(Key::Mute);
    r.tap(4);
    r.tap(6);
    r.ui->keyUp(Key::Mute);
    ok(!r.lane(4).mute && mutePending(r.tp, 4) && mutePending(r.tp, 6) && !mutePending(r.tp, 1),
       "playing: both wait for the bar line");
    while (r.tp.gstep % cap::kStepsPerBar != cap::kStepsPerBar - 1) r.run(1);
    r.ui->keyDown(Key::Mute);
    while (r.tp.gstep % cap::kStepsPerBar != 0) r.run(1);
    ok(r.lane(4).mute && r.lane(6).mute, "the bar line: both muted");
    r.ui->keyUp(Key::Mute);
    ok(!r.lane(1).mute, "M let go just past the bar line");
    const int at = r.tp.gstep;
    while (r.tp.gstep < at + 2) r.run(1);
    ok(r.lane(1).mute, "the mute lands on the next step");
}

// The next part from this one, a tape that plays, a first note on another's lane
static void testShortWays() {
    {
        Rig r;
        makeDemo(*r.pj);
        const int empty = 1 +
            (int)(std::find_if(r.pj->grounds + 1, r.pj->grounds + kGrounds,
                               [&](const Ground& g) { return groundEmpty(*r.pj, g); }) -
                  (r.pj->grounds + 1));
        const Ground was = r.pj->grounds[empty], one = r.pj->grounds[0];
        const std::vector<Ground> all(r.pj->grounds, r.pj->grounds + kGrounds);
        r.shiftKey(Key::Copy);
        r.shiftKey(Key::Paste);
        ok(r.tp.pat == empty && !memcmp(&r.pj->grounds[empty], &one, sizeof one),
           "nine dots with C, then with P: this Ground in the next empty one, and there");
        for (int g = 0; g < kGrounds; ++g)
            ok(g == empty || !memcmp(&all[g], &r.pj->grounds[g], sizeof one),
               "no Ground with something in it is touched");
        r.key(Key::SongK);
        ok(!memcmp(&r.pj->grounds[empty], &was, sizeof was), "one UNDO takes the copy out");
        for (int i = 0; i < kGrounds; ++i) r.pj->grounds[i] = one;
        r.tp.pat = 0;
        r.sv.now += 1000;
        r.shiftKey(Key::Copy);
        r.shiftKey(Key::Paste);
        ok(r.tp.pat == 0 && r.toast() == "NO GROUND IS EMPTY", "with every Ground in use it says so and stays");
    }
    {
        Rig r;
        makeDemo(*r.pj);
        for (int i = 1; i < kGrounds; ++i) makeGround(r.pj->grounds[i]);
        const Ground one = r.pj->grounds[0], fresh = r.pj->grounds[1];
        r.pj->rowLen = 0;
        rowSlotInsert(*r.pj, 0, 0);
        rowSlotInsert(*r.pj, 1, 1);   // a rest: Ground 2, empty
        rowSlotInsert(*r.pj, 2, 0);
        RowMode m(*r.ui);
        r.key(Key::Lane);   // the panel has seen this project: UNDO starts from it
        ok(m.roomForPart() == 2, "not the empty Ground the song rests on");
        r.tp.playing = true;
        r.tp.nextPat = 2;
        ok(m.roomForPart() == 3, "nor the one about to play");
        r.tp.playing = false;
        r.tp.nextPat = -1;
        // as a key's gesture
        const auto add = [&](int g) {
            r.ui->undoing().start();
            r.ui->undoing().begin(r.sv.now);
            m.addPart(g, one, "PART");
            r.ui->undoing().finish();
        };
        add(2);
        ok(!memcmp(&r.pj->grounds[2], &one, sizeof one) && r.pj->rowLen == 4 && r.pj->row[1].ground == 2 &&
               r.pj->row[2].ground == 1 && m.cursor() == 1,
           "the part is there, its slot after the picked one, and picked");
        r.key(Key::SongK);
        ok(!memcmp(&r.pj->grounds[2], &fresh, sizeof one) && r.pj->rowLen == 3 && r.pj->row[1].ground == 1 &&
               r.pj->row[2].ground == 0,
           "one UNDO takes back both");
        r.pj->rowLen = 0;
        add(m.roomForPart());
        ok(r.pj->rowLen == 2 && r.pj->row[0].ground == 0 && r.pj->row[1].ground == 1 && m.cursor() == 1,
           "an empty song begins with the Ground on show");
        r.key(Key::SongK);
        ok(r.pj->rowLen == 0, "and one UNDO empties it again");
        while (rowSlotInsert(*r.pj, 0, 0)) {}
        const auto same = [&] {
            const std::vector<uint8_t> was((const uint8_t*)r.pj, (const uint8_t*)(r.pj + 1));
            return m.roomForPart() < 0 && !memcmp(was.data(), (const void*)r.pj, was.size());
        };
        ok(same() && r.toast() == "SONG IS FULL", "a full song says so");
        r.pj->rowLen = 1;
        for (int i = 0; i < kGrounds; ++i) r.pj->grounds[i] = one;
        ok(same() && r.toast() == "NO GROUND IS EMPTY", "with no Ground left it says so, and nothing changes");
    }
    {
        for (bool whole : {false, true}) {
            Rig r;
            makeDemo(*r.pj);
            r.key(Key::Play);
            r.run(40);
            const Ground one = r.pj->grounds[r.tp.pat];
            r.key(viewOf(Place::World).key);
            r.ui->keyDown(Key::StepK);
            r.turn(5, r.pj->grounds[r.tp.pat].worlds[0].knobs[cap::kWorldKnobs] > 50 ? -9 : 9);   // MISCHIEF
            ok(memcmp(&one, &r.pj->grounds[r.tp.pat], sizeof one) != 0, "TEMP turns a world");
            r.key(Key::Lane);
            int to = r.tp.pat;
            if (whole) {
                r.shiftKey(Key::Copy);
                ok(!memcmp(&r.ui->clipboard().pattern(), &one, sizeof one),
                   "SHIFT + C copies the Ground without what TEMP holds");
            } else {
                r.shiftKey(Key::Copy);
                r.shiftKey(Key::Paste);
                to = r.tp.nextPat;
                ok(to > 0 && !memcmp(&r.pj->grounds[to], &one, sizeof one), "the next part has not what TEMP holds");
            }
            r.ui->keyUp(Key::StepK);
        }
    }
    {
        Rig r;
        r.sv.saveSlot(0, *r.pj);
        r.run(10);
        makeDemo(*r.pj);
        r.key(Key::File);
        for (int i = 0; i < 40 && r.ui->slot() != 0; ++i) r.ui->turn(4, r.ui->slot() < 0 ? 1 : -1);
        r.pj->bpm = 77;
        r.key(Key::Play);
        ok(r.tp.playing && r.ui->loadedSlot() != 0 && r.pj->bpm == 77,
           "PLAY on a tape that is not in plays what is, as on every page: three bars loads");
        r.ui->turn(4, 1);
        r.key(Key::Play);
        ok(!r.tp.playing && r.pj->bpm == 77, "on the row of an empty slot, while it plays, PLAY stops");
        r.key(Key::Play);
        ok(r.tp.playing && r.pj->bpm == 77, "an empty slot holds nothing to load");
    }
    for (uint8_t source : {SRC_PHRASE, SRC_FOLLOW, SRC_EUCLID}) {
        Rig r;
        r.tap(7);
        LaneHead& h = r.pj->grounds[0].lanes[r.ui->sel()];
        h.pitch = (uint8_t)Follow::Key;
        setSource(h, source);
        h.combine = COMB_WORLD;
        h.len = 16;
        h.euK = 4;
        h.euR = 0;
        for (int i = 0; i < 16; ++i) setStepOn(stepAt(r.pj->grounds[0], r.ui->sel(), i), false);
        const Ground was = r.pj->grounds[0];
        int hits = 0;
        for (int i = 0; i < 16; ++i) hits += source == SRC_EUCLID && stepPlays(was, r.ui->sel(), i, false);
        r.noteKeys();
        r.ui->ps.cursor = 1;
        r.key(Key::Rec);
        r.tap(2);
        const Ground& g = r.pj->grounds[0];
        if (source != SRC_EUCLID) {
            ok(!memcmp(&was, &g, sizeof was) && has(r.toast(), "PLAYS THIS LANE"),
               "a note key on a lane that something else plays writes nothing, and says who does: " + r.toast());
            continue;
        }
        ok(heardFrom(h) == SRC_STEPS && stepOn(stepAt(g, r.ui->sel(), 1)) &&
               stepNotch(*r.pj, g, r.ui->sel(), stepAt(g, r.ui->sel(), 1)) == PlayKeys::step(r.pj->scale, 2),
           "a note written takes the lane onto its steps");
        ok(laneHits(g, r.ui->sel()) == hits + 1, "a rhythm's own hits stay, as steps");
        r.key(Key::SongK);
        ok(!memcmp(&was, &g, sizeof was), "and one UNDO gives it back");
    }
}

static void testPatterns() {
    Rig r;
    ok(usedPatterns(*r.pj) == 4, "P1-P4 have content, P5-P16 start empty");
    for (int i = 0; i < 20; ++i) r.key(Key::Right);
    ok(r.tp.pat == 15, "the right arrow reaches P16 (stopped: at once)");
    for (int i = 0; i < 20; ++i) r.key(Key::Left);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.tp.pat == 2, "the right arrow twice picks P3");
    r.ui->keyDown(Key::Shift);
    r.tap(2);
    r.ui->keyUp(Key::Shift);
    ok(r.ui->sel() == 2 && r.tp.pat == 2, "SHIFT + key 3 picks lane 3, not a pattern");
    r.tap(4);
    ok(r.ui->sel() == 4 && r.tp.pat == 2, "key 5 alone picks lane 5");
    r.tp.pat = 0;
    r.key(Key::Play);
    r.run(3 * 4);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.tp.pat == 0 && r.tp.nextPat == 2, "playing: P3 is queued");
    const double stepS = 44100.0 * 60 / r.pj->bpm / 4;
    r.run((int)(stepS * 17 / 32) + 2);
    ok(r.tp.pat == 2 && r.tp.nextPat == -1, "at the end of the pattern P3 takes over");
    r.ui->tick();
    ok(r.tp.patChanges == 1, "the switch is counted");
    r.key(Key::Stop);
    r.run(2);
    r.tp.pat = 0;
    r.shiftKey(Key::Copy);
    r.tp.pat = 9;
    bool empty = true;
    for (int l_i = 0; l_i < kLanes; ++l_i)
        if (auto l = laneEd(*r.pj, 9, l_i); true) empty = empty && !l.eu;
    ok(empty, "P10 is empty");
    r.shiftKey(Key::Paste);
    ok(memcmp(&r.pj->grounds[9], &r.pj->grounds[0], sizeof(Ground)) == 0, "SHIFT + C / SHIFT + P copy P1 onto P10");
    r.tp.pat = 0;
}

static void testEmptyPattern() {
    auto empties = [](Rig& r) {
        r.shiftKey(Key::Clear);
        r.sv.now += 200;
        r.shiftKey(Key::Clear);
    };
    auto same = [](Rig& r, const Ground& p) { return memcmp(&r.pj->grounds[r.tp.pat], &p, sizeof(Ground)) == 0; };
    Rig r;
    auto L0 = r.lane(0);
    L0.st[1].ov = 1;
    L0.st[2].setLock(1, 5);
    L0.st[3].note = 7;
    L0.mute = 1;
    r.lane(9).level = 33;
    auto before = std::make_unique<Ground>(r.pj->grounds[r.tp.pat]);
    const Ground other = r.pj->grounds[1];

    r.ui->keyDown(Key::Clear);
    r.sv.now += 2000;
    r.ui->tick();
    r.ui->keyUp(Key::Clear);
    ok(same(r, *before), "CLEAR held and nothing used with it does nothing");

    empties(r);
    bool empty = true;
    for (int i = 0; i < kLanes; ++i) {
        auto l = r.lane(i);
        empty = empty && !laneHasContent(l) && !l.k;
        for (auto s : l.st)
            empty = empty && !s.ov && !s.nLocks && !s.note && s.vel == 100 && s.prob == 100 && s.gate == l.gate;
    }
    ok(empty, "SHIFT + CLEAR twice empties every lane: no rhythm, no tapped steps, no locks, fresh steps");
    ok(has(r.toast(), "GROUND 1 EMPTIED"), "and says so, and how to undo: " + r.toast());
    ok(L0.root == before->lanes[0].root && L0.mute == 1 && L0.n == before->lanes[0].len,
       "the lanes keep their sound, level, mute and length");
    ok(memcmp(&r.pj->grounds[1], &other, sizeof(Ground)) == 0, "the other patterns stay as they were");
    r.key(Key::SongK);
    ok(same(r, *before), "one undo brings the whole pattern back");
    r.key(Key::SongK);
    ok(has(r.toast(), "NOTHING TO UNDO"), "and that was one undo");

    empties(r);
    r.sv.now += 1000;
    r.key(Key::Clear);
    ok(has(r.toast(), "IS EMPTY"), "CLEAR on a lane with nothing on it says so: " + r.toast());
    r.key(Key::SongK);
    ok(same(r, *before), "and leaves the undo of the whole pattern alone");

    empties(r);
    r.sv.now += 1000;
    empties(r);
    ok(has(r.toast(), "GROUND 1 IS EMPTY"), "a second time finds nothing to do: " + r.toast());
    r.key(Key::SongK);
    ok(same(r, *before), "and the first one's undo still brings the pattern back");

    r.sv.now += 9000;
    r.shiftKey(Key::Clear);
    ok(same(r, *before) && has(r.toast(), "AGAIN EMPTIES GROUND 1"), "once, it asks: " + r.toast());
    r.sv.now += 9000;
    r.shiftKey(Key::Clear);
    ok(same(r, *before), "long after, it asks again");
    r.tp.pat = 1;
    r.shiftKey(Key::Clear);
    ok(laneEd(*r.pj, 1, 0).eu, "and on another Ground, too");

    {
        const auto asks = [](const char* after, auto&& other) {
            Rig q;
            q.shiftKey(Key::Clear);
            ok(has(q.toast(), "AGAIN EMPTIES GROUND 1"), std::string("asked before ") + after + ": " + q.toast());
            q.sv.now += 1000;
            other(q);
            const std::unique_ptr<Project> now(new Project(*q.pj));
            q.sv.now += 200;
            q.shiftKey(Key::Clear);
            ok(!memcmp(&now->grounds[0], &q.pj->grounds[0], sizeof(Ground)) && has(q.toast(), "AGAIN EMPTIES GROUND 1"),
               std::string("after ") + after + " it asks afresh: " + q.toast());
        };
        asks("a page key", [](Rig& q) { q.key(Key::Osc1); });
        asks("a lane key", [](Rig& q) {
            q.ui->layerDown(2);
            q.ui->layerUp(2);
        });
        asks("a knob", [](Rig& q) { q.ui->turn(0, 1); });
        asks("the small ring alone", [](Rig& q) { q.key(Key::Clear); });
        asks("its words are gone", [](Rig& q) {
            q.sv.now += 6000;
            q.ui->tick();
            ok(!has(q.toast(), "AGAIN"), "the words go: " + q.toast());
        });
        Rig b;
        const std::unique_ptr<Project> was(new Project(*b.pj));
        b.shiftKey(Key::Clear);
        b.sv.now += 60;
        b.shiftKey(Key::Clear);
        ok(same(b, was->grounds[0]), "a bounce of the press that asked is no answer");
        b.sv.now += 1000;
        b.shiftKey(Key::Clear);
        ok(has(b.toast(), "GROUND 1 EMPTIED"), "and the next press is: " + b.toast());
    }

    for (Key k : {Key::File, Key::PartK}) {
        Rig s;
        s.key(k);
        empties(s);
        ok(!s.lane(5).eu && has(s.toast(), "GROUND 1 EMPTIED"), "and from a list, the same as anywhere: " + s.toast());
    }
    Rig st;
    st.step();
    empties(st);
    ok(!st.lane(5).eu, "it works from STEP");

    Rig sy;
    sy.lane(7).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
    ok(laneHasContent(sy.lane(7)), "a lane in SYNC plays by itself");
    empties(sy);
    ok(sy.lane(7).smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC,
       "emptying a pattern leaves SYNC: it is the lane's sound's, on every pattern");

    Rig h;
    empties(h);
    h.home();
    auto e = h.lane(0);
    ok(!e.eu && !e.k, "an emptied lane");
    h.key(Key::Sub);
    for (int i = 0; i < 4; ++i) h.turn(1, 1);
    ok(e.eu && e.k == 4, "HITS brings the rhythm back: " + std::to_string(e.k));
    bool hit = false;
    for (int i = 0; i < e.n; ++i) hit = hit || trig(e, i, false);
    ok(hit, "and the lane plays");
    h.turn(1, -4);
    ok(e.k == 0 && !laneHasContent(e), "HITS at 0 is empty again");
}

static void testClearDrivenLane() {
    for (const uint8_t source : {(uint8_t)SRC_WORLD, (uint8_t)SRC_FOLLOW}) {
        Rig r;
        Ground& g = r.pj->grounds[0];
        for (int s = 0; s < cap::kMaxSteps; ++s) setStepOn(stepAt(g, 0, s), false);
        g.worlds[0].type = core::unit::Fireflies;
        setSource(g.lanes[0], source);
        g.lanes[0].world = 0;
        g.lanes[0].follow = 1;
        r.key(Key::Clear);
        r.sv.now += 200;
        ok(has(r.toast(), "AGAIN EMPTIES 1 ") && heardFrom(g.lanes[0]) == source,
           "CLEAR once on a driven lane asks: " + r.toast());
        r.key(Key::Clear);
        ok(!lanePlaysOn(*r.pj, g, 0) && heardFrom(g.lanes[0]) == SRC_STEPS && has(r.toast(), "LANE 1 EMPTIED"),
           "CLEAR twice silences it: " + r.toast());
        r.key(Key::SongK);
        ok(heardFrom(g.lanes[0]) == source && lanePlaysOn(*r.pj, g, 0), "one UNDO gives it back");
        r.clears();
        r.sv.now += 1000;
        for (LaneHead& h : g.lanes) h.euK = 0, setSource(h, SRC_STEPS);
        for (int l = 0; l < kLanes; ++l)
            for (int s = 0; s < cap::kMaxSteps; ++s) setStepOn(stepAt(g, l, s), false);
        setSource(g.lanes[0], source);
        r.shiftKey(Key::Clear);
        r.sv.now += 200;
        r.shiftKey(Key::Clear);
        ok(!lanePlaysOn(*r.pj, g, 0) && has(r.toast(), "GROUND 1 EMPTIED"),
           "SHIFT + CLEAR empties a Ground only a world or a leader plays: " + r.toast());
    }
}

static void testUndoFillNav() {
    Rig r;
    auto L0 = r.lane(0);
    L0.st[1].ov = 1;
    const uint8_t eu0 = L0.eu;
    r.clears();
    ok(!L0.eu && !L0.st[1].ov && has(r.toast(), "LANE 1 EMPTIED"), "CLEAR empties the lane and says how to undo");
    r.key(Key::SongK);
    ok(L0.eu == eu0 && L0.st[1].ov && has(r.toast(), "UNDONE"), "UNDO restores the emptied lane");
    r.key(Key::SongK);
    ok(has(r.toast(), "NOTHING TO UNDO"), "one level only");
    L0.st[1].ov = 0;
    r.sv.now += 1000;
    r.tap(1);
    r.key(Key::Copy);
    r.tap(0);
    const int pn0 = L0.n, pk0 = L0.k;
    r.lane(1).n = 12;
    r.tap(1);
    r.key(Key::Copy);
    r.tap(0);
    r.key(Key::Paste);
    ok(L0.n == 12, "paste overwrote lane 1");
    r.key(Key::SongK);
    ok(L0.n == pn0 && L0.k == pk0, "UNDO undoes the paste");
    r.key(Key::PartK);
    const int pre = partEd(*r.pj, 0).preset, cut0 = partEd(*r.pj, 0).pages[PG_FLT1][1];
    r.key(Key::Right);
    r.key(Key::Right);
    r.key(Key::Ok);
    ok(partEd(*r.pj, 0).preset != pre && r.ui->mode() == Mode::Browse,
       "three bars loaded another preset, and the shelf stays");
    r.home();
    r.key(Key::SongK);
    ok(partEd(*r.pj, 0).preset == pre && partEd(*r.pj, 0).pages[PG_FLT1][1] == cut0, "UNDO puts the old preset back");
    L0.eu = 1;
    L0.n = 16;
    L0.k = 4;
    auto hits = [&](bool f) {
        int h = 0;
        for (int i = 0; i < L0.n; ++i) h += baseHit(L0, i, f);
        return h;
    };
    r.ui->keyDown(Key::Fill);
    ok(r.tp.fill && hits(r.tp.fill) == 8, "FILL held: twice the hits");
    r.ui->keyUp(Key::Fill);
    ok(!r.tp.fill && hits(r.tp.fill) == 4, "FILL released: back to the pattern");
    r.step();
    r.key(Key::Flt1);
    ok(r.ui->mode() == Mode::Sound, "STEP then EXCITE");
    r.key(Key::Flt1);
    ok(r.ui->mode() == Mode::Step, "EXCITE again goes back to the page before it");
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "and HOME home");
    r.step();
    r.key(Key::Flt1);
    r.home();
    ok(r.ui->mode() == Mode::Play, "HOME goes straight home");
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Play, "HOME on HOME stays home");
    r.key(Key::PartK);
    int16_t before[cap::kSoundParams];
    memcpy(before, r.pj->sounds[0].params, sizeof(before));
    r.key(Key::Right);
    r.sv.now += 50;
    r.ui->tick();
    ok(r.sv.previews.empty(), "no preview while scrolling fast");
    r.sv.now += 200;
    r.ui->tick();
    ok(r.sv.previews.size() == 1 && r.sv.previews[0].preset == r.ui->browseItem(1),
       "the preset plays after the knob settles");
    ok(!r.sv.previewsOver, "the lane keeps playing it while the shelf is open");
    r.key(Key::Right);
    r.sv.now += 50;
    r.key(viewOf(Place::File).key);
    r.ui->tick();
    r.sv.now += 500;
    r.ui->tick();
    ok(has(r.toast(), "NOT KEPT"), "a tried sound left behind says so: " + r.toast());
    ok(r.sv.previewsOver == 1 && r.sv.previews.size() == 1,
       "left: the lane has its own sound back, and the row under the last turn is not heard on the next page");
    r.key(viewOf(Place::File).key);
    r.key(Key::Right);
    r.sv.now += 200;
    r.ui->tick();
    r.ui->turn(2, 1);
    r.ui->tick();
    ok(r.sv.previewsOver == 2, "another lane on the shelf: the first has its own sound back");
    r.ui->turn(2, -1);
    r.ui->tick();
    ok(memcmp(before, r.pj->sounds[0].params, sizeof(before)) == 0, "the sound is not changed by a preview");
    for (int k = 0, n = r.ui->browseCount() + 5; k < n; ++k) r.key(Key::Right);
    ok(r.ui->browseIdx() == r.ui->browseCount() - 1, "down stops at the end of the list");
    r.turn(1, 1);
    ok(r.ui->browseCat() == 1 && r.ui->browseIdx() == 0, "ROLE: the next role, list at its top");
    r.turn(1, -1);
    ok(r.ui->browseCat() == 0, "and the one before");
    r.home();
    r.step();
    L0.root = 48;
    L0.st[0].note = 0;
    r.tap(0);
    r.tap(0);
    r.step();
    r.turn(4, 7);
    ok(L0.st[0].note == 7 && r.val(4) == "+7 G3", "NOTE +7 on C3 shows +7 G3: " + r.val(4));
    r.pj->scale = 1;
    L0.st[0].note = 6;
    ok(r.val(4) == "+6 F3", "with C major, +6 plays F3: " + r.val(4));
    r.turn(4, -1);
    ok(r.val(4) == "+4 E3", "a click down is the next note of the key you hear: " + r.val(4));
    r.turn(4, 2);
    ok(r.val(4) == "+7 G3", "... two up, G3: " + r.val(4));
    r.turn(4, 60);
    ok(r.val(4) == "+24 C5", "... and it stops at the top of its range: " + r.val(4));
    r.pj->scale = 0;
    L0.st[2].vel = 100;
    if (!trig(L0, 2, false)) r.tap(2);
    const uint8_t ov0 = L0.st[2].ov;
    r.ui->layerDown(2);
    ok(r.ui->cursor() == 2, "pressing a step key selects it at once");
    r.turn(5, -10);
    r.ui->layerUp(2);
    ok(L0.st[2].vel == 90 && L0.st[2].ov == ov0 && !r.ui->lockOpen(), "hold + turn edits the step, no toggle, no lock");
    r.tap(2);
    ok(L0.st[2].ov != ov0, "a tap still toggles");
    r.home();
    ok(r.labels(0) == "TEMPO,ALL FILTER,ENERGY,MAIN", "PLAY top row: " + r.labels(0));
    const int rest0 = r.pj->grounds[r.tp.pat].rest, main0 = r.pj->master;
    r.turn(2, 3);
    ok(r.pj->grounds[r.tp.pat].rest != rest0, "T3 turns the Ground's ENERGY");
    r.turn(3, -3);
    ok(r.pj->master != main0, "T4 turns MAIN");
    r.home();
    ok(r.labels(4) == "DELAY 1,FILTER 1,THIN 1,LEVEL 1", "PLAY bottom row: " + r.labels(4));
    r.house(0);
    {   // LENGTH on a lane at its longest: a step down and back up loses nothing
        LaneHead& h = r.pj->grounds[r.tp.pat].lanes[0];
        const uint8_t was = h.len;
        h.len = cap::kMaxSteps;
        r.turn(5, 1);
        ok(h.len == cap::kMaxSteps, "LENGTH up on a full lane leaves it full");
        r.turn(5, -1);
        ok(h.len == cap::kMaxSteps - 1, "LENGTH down one step takes one step");
        r.turn(5, 1);
        ok(h.len == cap::kMaxSteps, "and up again gives it back");
        h.len = was;
    }
    r.home();
    r.step();
    ok(r.labels(0) == "NUDGE,RATCHET,ENERGY,PLAYS" && r.labels(4) == "NOTE,VELOCITY,GATE,PROB",
       "STEP: eight knobs, all the picked step's");
    r.tap(0);
    r.tap(0);
    r.step(1);
    ok(r.labels(0) == "CHORD,VOICING,SPREAD,SLIDE" && r.labels(4) == "NOTE,VELOCITY,GATE,PROB",
       "NOTES with a step picked: its chord over its note: " + r.labels(0));
    r.turn(0, 3);
    ok(L0.st[r.ui->cursor()].chord == 3, "the first sets the chord");
    r.turn(1, 1);
    ok(L0.st[r.ui->cursor()].inv == 1, "the second the inversion");
    ok(r.label(3) == "STRUM", "a chord strums where a note slides");
    r.key(Key::Osc2);
    ok(r.label(4) == "ARP", "the page's key: the lane's own knobs, its arpeggio among them");
    r.turn(4, 2);
    ok(L0.arp.mode == 2, "the arp mode");
    r.turn(5, 1);
    ok(L0.arp.rate == 2, "the arp rate");
    r.step(1);
    ok(r.label(3) == "SLIDE", "no strum while an arp is on");
    L0.arp.mode = 0;
    r.turn(3, 3);
    ok(L0.st[r.ui->cursor()].strum == 12, "strum works with the arp off");
    r.home();
}

// No turn of the filters ends on an empty page.
static void testSoundsList() {
    auto engines = [](Rig& r) {
        std::set<int> e;
        for (int i = 0; i < r.ui->browseCount(); ++i) e.insert((int)presetEngine(r.ui->browseItem(i)));
        return e;
    };
    {
        Rig r;
        r.pj->sounds[0].role = (uint8_t)Role::Bass;
        r.key(Key::PartK);
        ok(r.val(0) == "ALL" && r.val(1) == roleDesc((uint8_t)Role::Bass).name,
           "a bass lane opens on every engine's basses: " + r.val(0) + ", " + r.val(1));
        bool all = r.ui->browseCount() > 0;
        for (int i = 0; i < r.ui->browseCount(); ++i) all = all && presetRole(r.ui->browseItem(i)) == (int)Role::Bass;
        ok(all && engines(r).size() > 1,
           "and lists nothing else, from " + std::to_string(engines(r).size()) + " engines");
        const UnitId own = r.pj->sounds[0].engine;
        int row = -1;
        for (int i = 0; i < r.ui->browseCount(); ++i)
            if (presetEngine(r.ui->browseItem(i)) != own) row = i;
        ok(row > 0, "(one of them is another engine's)");
        while (r.ui->browseIdx() < row) r.key(Key::Right);
        r.sv.previews.clear();
        r.sv.now += 1000;
        r.ui->tick();
        ok(r.sv.previews.size() == 1 && r.sv.previews[0].preset == r.ui->browseItem(row) &&
               r.pj->sounds[0].engine == own,
           "scrolling plays another engine's sound, the lane keeps its own");
        const int id = r.ui->browseItem(row);
        r.key(Key::Ok);
        r.key(Key::PartK);
        ok(r.ui->browseItem(r.ui->browseIdx()) == id, "and SOUNDS opens on the sound the lane has");
    }
    {
        Rig r;
        r.key(Key::PartK);
        int stops = 0;
        for (bool more = true; more;) {
            for (int was = r.ui->browseCat();; was = r.ui->browseCat()) {
                r.turn(1, -1);
                if (r.ui->browseCat() == was) break;
            }
            for (;;) {
                ok(r.ui->browseCount() > 0, "ENGINE " + r.val(0) + ", ROLE " + r.val(1) + " lists sounds");
                ++stops;
                const int was = r.ui->browseCat();
                r.turn(1, 1);
                if (r.ui->browseCat() == was) break;
            }
            const std::string at = r.val(0);
            r.turn(0, 1);
            ok(r.ui->browseCount() > 0, "ENGINE to " + r.val(0) + " never lands on nothing");
            more = r.val(0) != at;
        }
        ok(stops > presetEngineCount(), "(" + std::to_string(stops) + " stops)");
    }
    {
        Rig r;
        r.pj->sounds[0].role = (uint8_t)Role::Bass;
        r.key(Key::PartK);
        bool fell = false;
        for (int k = 0; k < presetEngineCount(); ++k) {
            r.turn(0, 1);
            fell = fell || r.ui->browseCat() == 0;
        }
        while (r.val(0) != "ALL") r.turn(0, -1);
        ok(fell && r.val(1) == roleDesc((uint8_t)Role::Bass).name,
           "ROLE stands at ALL on an engine without it, and is itself again after");
    }
}

static void testCost() {
    Rig r;
    const float t0 = voiceTotal(*r.pj);
    ok(t0 <= kVoiceBudget && t0 > 3, "default total fits the budget: " + std::to_string(t0));
    partEd(*r.pj, 7).voices = 8;
    ok(voiceTotal(*r.pj) > t0 + 1.0f, "8 voices on a sampler lane cost more");
    partEd(*r.pj, 7).voices = 2;
    {
        Rig o;
        for (int i = 0; i < kSounds; ++i) {
            partEd(*o.pj, i).voices = 5;
            o.pj->fx.amp[i][0] = 3;
        }
        setSend(*o.pj, 0, 1, 80);
        ok(voiceTotal(*o.pj) > kVoiceBudget,
           "a project that asks too much goes over: " + std::to_string(voiceTotal(*o.pj)));
    }
    r.key(Key::Mixer);
    ok(r.ui->mode() == Mode::Mixer && r.label(0) == "REVERB 1" && r.label(1) == "PAN 1" && r.label(5) == "PUMP 1" &&
           r.label(6) == "DELAY 1" && r.label(7) == "LEVEL 1",
       "MIX: REVERB PAN LOW HIGH / COMP PUMP DELAY LEVEL, all the lane's: " + r.labels(0) + "," + r.labels(4));
    r.turn(1, 3);
    r.key(Key::SongK);
    ok(has(r.toast(), "UNDONE: LANE 1 PAN") && !has(r.toast(), "PAN 1"), "and UNDO names the lane once: " + r.toast());
    r.sv.now += 1000;
    r.ui->tick();
    r.farTurn(3, -3);
    r.key(Key::SongK);
    ok(has(r.toast(), "UNDONE: LANE 1 HIGH FREQ"), "a knob behind is named by what it is: " + r.toast());
    r.shiftKey(Key::Mixer);
    r.turn(1, -3);
    r.key(Key::SongK);
    ok(has(r.toast(), "UNDONE: ALL WIDTH"), "a knob of everything's is named so: " + r.toast());
    r.key(Key::Mixer);
    r.key(Key::Mixer);
    ok(r.ui->mode() == Mode::Play, "MIX again goes home");
    {
        Rig o;
        const auto undone = [&]() {
            o.sv.now += 1000;
            o.ui->tick();
            o.key(Key::SongK);
            const std::string t = o.toast();
            o.sv.now += 3000;
            o.ui->tick();
            return t;
        };
        o.key(Key::Amp);
        ok(o.ui->mode() == Mode::Movers && !o.ui->wholeMix() && o.label(0) == "TO FILTER",
           "MOD, the lane's: " + o.labels(0));
        o.turn(0, 3);
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: LANE 1 TO FILTER") && !has(t, "ALL"), "a lane's mover is not ALL: " + t);
        }
        o.turn(4, 1);
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: LANE 1 RATE") && !has(t, "ALL"), "nor its RATE: " + t);
        }
        o.key(Key::Lane);
        o.ui->keyDown(Key::Amp);
        o.turn(5, 3);
        o.ui->keyUp(Key::Amp);
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: LANE 1 TO FILTER") && !has(t, "ALL"),
               "a mover made by the hold is named as its knob on MOVERS: " + t);
        }
        o.ui->keyDown(Key::Amp);
        o.turn(1, 3);
        o.ui->keyUp(Key::Amp);
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: ALL TO FILTER"), "and the mix's says ALL: " + t);
        }
        o.key(Key::Info);
        o.turn(0, 1);
        {
            const std::string t = undone();
            ok(has(t, "UNDONE:") && !has(t, "ALL"), "a chord is not ALL: " + t);
        }
    }
    {
        Rig o;
        const auto undone = [&]() {
            o.sv.now += 1000;
            o.ui->tick();
            o.key(Key::SongK);
            const std::string t = o.toast();
            o.sv.now += 3000;
            o.ui->tick();
            return t;
        };
        const auto home = [&]() {
            o.ui->keyUp(Key::StepK);
            o.run(6000);
            o.ui->tick();
        };
        o.key(Key::Lane);
        ok(o.label(0) == "TEMPO" && o.label(1) == "ALL FILTER", "HOME: " + o.labels(0));
        const float bpm = o.pj->bpm;
        const std::string filter = o.val(1);
        o.ui->keyDown(Key::StepK);
        o.turn(0, 10);
        o.turn(1, 6);
        home();
        ok(o.pj->bpm != bpm && o.val(1) == filter,
           "TEMP let go: the TEMPO stays, the filter is home: " + o.val(0) + ", " + o.val(1));
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: TEMPO") && o.pj->bpm == bpm, "UNDO says the TEMPO, which is what it takes back: " + t);
        }
        o.ui->keyDown(Key::StepK);
        o.turn(1, 6);
        o.turn(0, 10);
        home();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: TEMPO") && o.pj->bpm == bpm, "in the other order too: " + t);
        }
        o.ui->keyDown(Key::StepK);
        o.turn(1, 6);
        o.key(Key::Add);
        home();
        ok(o.val(1) != filter, "a tweak kept with the dot stays: " + o.val(1));
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: ALL FILTER") && o.val(1) == filter,
               "and UNDO names it, the next hold being a fresh one: " + t);
        }
        o.ui->keyDown(Key::StepK);
        o.turn(0, 10);
        o.turn(1, 6);
        o.key(Key::Add);
        home();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: TEMP") && !has(t, "TEMPO") && o.pj->bpm == bpm && o.val(1) == filter,
               "a knob that stayed and a tweak kept: UNDO takes both and names the hold: " + t);
        }
    }
    {   // called that only when alone on the line
        Rig o;
        const auto mute = [&](int l) {
            o.ui->keyDown(Key::Mute);
            o.ui->layerDown(l);
            o.ui->layerUp(l);
            o.ui->keyUp(Key::Mute);
        };
        const auto line = [&]() {
            for (int i = 0; i < 40 && (mutePending(o.tp, 0) || mutePending(o.tp, 1) || mutePending(o.tp, 2)); ++i) {
                o.run(6000);
                o.ui->tick();
            }
            o.sv.now += 3000;
            o.ui->tick();
        };
        const auto undone = [&]() {
            o.key(Key::SongK);
            const std::string t = o.toast();
            o.sv.now += 3000;
            o.ui->tick();
            return t;
        };
        o.pj->hand[0] = cardId("D01");
        o.key(Key::Play);
        o.run(6000);
        o.ui->tick();
        mute(0);
        mute(1);
        mute(2);
        ok(mutePending(o.tp, 0) && mutePending(o.tp, 1) && mutePending(o.tp, 2), "three mutes wait for the line");
        line();
        ok(laneMuted(*o.pj, o.tp, 0) && laneMuted(*o.pj, o.tp, 2), "three mutes landed");
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: 3 MUTES") && !laneMuted(*o.pj, o.tp, 0) && !laneMuted(*o.pj, o.tp, 2),
               "UNDO calls them mutes: " + t);
        }
        mute(0);
        mute(1);
        mute(2);
        // (UNDO has looked at the presses before the line comes)
        for (int i = 0; i < 200; ++i) {
            o.sv.now += 10;
            o.ui->tick();
        }
        line();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: 3 MUTES") && !laneMuted(*o.pj, o.tp, 1), "pressed early or as the line comes: " + t);
        }
        mute(1);
        line();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: MUTE OF LANE 2"), "one is named with its lane, as before: " + t);
        }
        mute(0);
        mute(1);
        mute(2);
        o.key(Key::SongK);
        ok(has(o.toast(), "CALLED OFF: MUTE OF LANE 3"), "UNDO calls the newest off: " + o.toast());
        line();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE: 2 CHANGES ON THE LINE"),
               "after a call-off the count is no longer sure: the plain words: " + t);
        }
        const auto waitsCard = [&]() {
            static UiFrameState f;
            f = UiFrameState();
            o.ui->frame(f);
            return f.wait.card[0];
        };
        mute(0);
        o.ui->keyDown(Key::Glob);
        o.tap(0);
        o.ui->keyUp(Key::Glob);
        mute(1);
        ok(waitsCard() && mutePending(o.tp, 0) && mutePending(o.tp, 1), "two mutes and a card wait");
        for (int i = 0; i < 40 && waitsCard(); ++i) {
            o.run(6000);
            o.ui->tick();
        }
        line();
        {
            const std::string t = undone();
            ok(has(t, "UNDONE:") && !has(t, "MUTES"), "a card among them: not MUTES: " + t);
        }
    }
    {
        Rig o;
        Ladder fresh;
        const int before = o.ui->ladder().count;
        memset(o.pj->sounds[0].params, 0, sizeof o.pj->sounds[0].params);
        buildLadder(*o.pj, fresh);
        const Ladder& l = o.ui->ladder();
        bool same = l.count == fresh.count;
        for (int i = 0; same && i < l.count; ++i) same = !memcmp(&l.steps[i], &fresh.steps[i], sizeof l.steps[i]);
        ok(same && before > 0, "the panel's ladder is the one its project gives, after a sound's own knobs moved");
    }
    const Ladder& lad = r.ui->ladder();
    ok(lad.count > 0, "the ladder is built: " + std::to_string(lad.count));
    int lowest = 0;
    for (int i = 1; i < kSounds; ++i)
        if (!isIdlePart(*r.pj, i) && partEd(*r.pj, i).priority < partEd(*r.pj, lowest).priority) lowest = i;
    (void)lowest;
    {   // rungs go in shed order, then by priority, lowest first
        bool first = lad.steps[0].part < kSounds;
        for (int i = 1; i < lad.count && first; ++i)
            if (lad.steps[i].action == lad.steps[0].action && lad.steps[i].part < kSounds)
                first = partEd(*r.pj, lad.steps[i].part).priority >= partEd(*r.pj, lad.steps[0].part).priority;
        ok(first,
           "the first victim is the lowest-priority sound its action applies to: sound " +
               std::to_string(lad.steps[0].part));
    }
    ok(effTotal(*r.pj, lad, lad.count) < voiceTotal(*r.pj), "fully degraded costs less");
    ok(partEd(*r.pj, 7).priority > partEd(*r.pj, 0).priority && partEd(*r.pj, 7).priority > partEd(*r.pj, 1).priority,
       "the sampler lanes are kept longest");
}

// Nine dots and MOD: four movers of the song's own, on the mix
static void testMixMovers() {
    Rig r;
    Sound& s = r.pj->sounds[r.ui->sel()];
    for (Mover& m : s.movers) m = Mover{};
    Mover* const mix = r.pj->mixMovers;
    for (const int k : {kPunchLow, kPunchMid, kPunchHigh})
        ok(fxDef(FX_PUNCH, k).a == -kToneDb && fxDef(FX_PUNCH, k).b == kToneDb,
           "a mover on the EQ reaches as far as the knob");
    r.shiftKey(Key::Amp);
    ok(r.ui->mode() == Mode::Movers && r.ui->wholeMix() && r.label(0) == "TO FILTER",
       "nine dots and MOD: the mix's: " + r.label(0));
    r.ui->turn(0, 20);
    ok(mix[0].target == MIX_FILTER && mix[0].depth == 200 && s.movers[0].source == MSRC_OFF,
       "a turn moves the mix, and no lane");
    r.undoes();
    ok(!mix[0].depth, "UNDO takes it back");
    r.ui->keyDown(Key::Spare);
    const std::string behind = r.label(1);
    r.ui->turn(1, 1);
    r.ui->keyUp(Key::Spare);
    ok(behind == "TO" && isMixTarget(mix[1].target) && mix[1].target != MIX_FILTER && s.movers[1].source == MSRC_OFF,
       "KNOBS held: TO, of the mix's: " + behind);
    mix[1] = Mover{};
    r.ui->turn(0, 1);
    r.undoes();
    r.key(Key::Right);
    ok(r.ui->wholeMix() && r.label(0) == "TO" && r.val(0) == "FILTER", "the arrows open the one turned last");
    std::string to, from;
    for (int i = 0; i < 12; ++i) {
        r.ui->turn(0, 1);
        if (to.find(r.val(0) + ",") == std::string::npos) to += r.val(0) + ",";
    }
    ok(to == "RESO,LOW,MID,HIGH,WIDTH,REVERB,PUMP,", "TO is what the mix has: " + to);
    for (int i = 0; i < 50; ++i) {
        r.ui->turn(3, 1);
        from += r.val(3) + ",";
    }
    ok(!has(from, "VEL") && !has(from, "WHEEL") && has(from, "ENERGY,LANE 1,") && has(from, "LANE 10,LOUD 1,") &&
           mix[0].source == MSRC_LOUD + cap::kLanes - 1,
       "SOURCE leaves out what only a hit or a keyboard has: " + from);
    for (int i = 0; i < 50; ++i) r.ui->turn(3, -1);
    const uint8_t start = mix[0].start;
    r.ui->turn(7, 1);
    ok(mix[0].start == start && has(r.toast(), "MIX HAS NO HITS"), "START says why it does nothing: " + r.toast());
    r.key(Key::Amp);
    ok(r.ui->mode() == Mode::Movers && !r.ui->wholeMix(), "MOD alone: the lane's");
    r.shiftKey(Key::Grit);
    const auto aim = [&](int enc, int d) {
        r.ui->keyDown(Key::Amp);
        r.ui->turn(enc, d);
        r.ui->keyUp(Key::Amp);
    };
    for (int i = 0; i < cap::kMovers; ++i) mix[i] = Mover{};
    aim(0, 12);
    ok(mix[0].target == MIX_FILTER && mix[0].depth == 120 && has(r.toast(), "SINE TO FILTER +12%"),
       "MOD held and a gold knob: " + r.toast());
    r.page(kFaceColour);
    for (Mover& m : r.pj->sounds[r.ui->sel()].movers) m = Mover{};
    aim(0, 5);
    ok(r.pj->sounds[r.ui->sel()].movers[0].depth == 50 && mix[0].depth == 120, "and then a lane's knob: " + r.toast());
    r.shiftKey(Key::Grit);
    r.pj->fx.punch[kPunchModel] = 1;
    aim(0, 5);
    ok(mix[0].depth == 120 && has(r.toast(), "NO MOD ON"), "a REPEAT is not swept: " + r.toast());
    r.ui->debugFirstPages();
    r.shiftKey(Key::Amp);
    r.ui->turn(0, 5);
    ok(has(r.toast(), "MODEL MUST BE FILTER") && mix[0].depth == 120, "and its page says why: " + r.toast());
    SongKnob k;
    ok(knobAt(*r.pj, 0, (size_t)((uint8_t*)&mix[1].depth - (uint8_t*)r.pj), k) && k.at == kMixLane && k.index == 1 &&
           knobSpot(*r.pj, k, 0).at == &mix[1].depth,
       "the song and a controller know its DEPTH by name");
    r.shiftKey(Key::Amp);
    ok(r.ui->keyPlace() == Place::Colour && r.ui->wholeMix(), "the same twice goes back");
}

static void testWaits() {
    struct Wait {
        core::UnitId engine;
        Key page;
        int knob, with;
    };
    for (const Wait& w : {Wait{core::unit::Modal, Key::Flt1, 3, 1},
                          {core::unit::Modal, Key::Flt2, 7, 6},
                          {core::unit::String, Key::Flt1, 2, 1},
                          {core::unit::Fm, Key::Flt1, 7, 2},
                          {core::unit::Fm, Key::Flt2, 3, 2}}) {
        Rig r;
        makeSound(r.pj->sounds[r.ui->sel()], w.engine, engines::paramsOf);
        r.key(w.page);
        const std::string name = r.label(w.knob);
        for (int i = 0; i < 200 && !r.cell(w.knob).idle; ++i) r.ui->turn(w.with, -1);   // BEND rests at 0: dim already
        ok(r.cell(w.knob).idle, name + " is dim while " + r.label(w.with) + " is " + r.val(w.with));
        r.turn(w.with, 5);
        ok(!r.cell(w.knob).idle, "and lit at " + r.val(w.with));
    }
    namespace dr = engines::drum;
    Rig r;
    Sound& s = r.pj->sounds[r.ui->sel()];
    makeSound(s, core::unit::Drum, engines::paramsOf);
    r.key(Key::Flt1);
    r.key(Key::Right);
    const auto dim = [&](int knob) {
        r.ui->settle();
        return r.cell(knob).idle;
    };
    for (const bool b : {false, true}) {
        const int res = b ? 5 : 1, space = b ? 7 : 3;
        int16_t &src = s.params[b ? dr::B_SRC : dr::A_SRC], &shape = s.params[b ? dr::B_SHAPE : dr::A_SHAPE];
        src = 0;
        shape = 0;
        ok(dim(res) && dim(space), r.label(res) + " waits for noise, " + r.label(space) + " for a clap");
        src = 2;
        shape = 2;
        ok(!dim(res) && !dim(space), "... which they have");
    }
}

static void testAim() {
    Rig r;
    const int lane = r.ui->sel();
    Sound& s = r.pj->sounds[lane];
    for (Mover& m : s.movers) m = Mover{};
    r.page(kFaceColour);
    const auto knob = [&](const char* name) {
        for (int i = 0; i < 8; ++i)
            if (r.label(i).rfind(name, 0) == 0) return i;
        ok(false, std::string("a knob for ") + name);
        return 0;
    };
    const int filter = knob("FILTER"), other = knob("DRIVE");
    const int16_t was = s.colour[engines::colour::FILTER];
    const auto aim = [&](int enc, int d) {
        r.ui->keyDown(Key::Amp);
        r.ui->turn(enc, d);
        r.ui->keyUp(Key::Amp);
    };
    aim(filter, 12);
    ok(s.movers[0].source == moverWave(audio::Wave::Sine) && s.movers[0].target == MTGT_FILTER &&
           s.movers[0].depth == 120,
       "a SINE takes FILTER, 12%");
    ok(s.colour[engines::colour::FILTER] == was, "FILTER itself stays");
    ok(has(r.toast(), "SINE TO FILTER +12%"), "and it says so: " + r.toast());
    ok(r.ui->mode() == Mode::Sound, "letting go opens nothing");
    aim(filter, -2);
    ok(s.movers[0].depth == 100 && !s.movers[1].depth, "again: the same mover");
    r.key(Key::Mixer);
    aim(knob("PAN"), 5);
    r.page(kFaceColour);
    ok(s.movers[2].target == MTGT_PAN && s.movers[2].depth == 50, "PAN goes to the mover that stands ready for it");
    aim(other, 3);
    ok(has(r.toast(), "NO MOD ON DRIVE") && !s.movers[1].depth && !s.movers[3].depth,
       "a knob no mover reaches says so: " + r.toast());
    r.undoes();
    ok(!s.movers[2].depth, "UNDO takes the last one back");
    fx::lane::Record phaser;
    phaser.effect = core::unit::LanePhaser;
    fx::lane::defaults(*fx::lane::find(phaser.effect), phaser.v);
    putLaneEffect(*r.pj, lane, 0, phaser);
    r.key(Key::ModK);
    aim(knob("CENTRE"), 30);
    ok(has(r.toast(), "PHASER CENTRE +30%"), "a long name leaves out what moves it, never how far: " + r.toast());
    for (Mover& m : s.movers) { m = moverOn(moverWave(audio::Wave::Sine), MTGT_LEVEL, 100); }
    aim(filter, 3);
    ok(has(r.toast(), "ALL FOUR ARE BUSY"), "four at work: " + r.toast());
    ok(s.movers[0].target == MTGT_LEVEL && s.movers[3].target == MTGT_LEVEL, "and nothing changes");
    r.key(Key::Amp);
    ok(r.ui->mode() == Mode::Movers, "tapped, the key opens MOD");

    makeSound(r.pj->sounds[0], core::unit::Prism, engines::paramsOf);
    makeSound(r.pj->sounds[1], core::unit::Drum, engines::paramsOf);
    const auto rest = [&] {
        for (int l = 0; l < 2; ++l)
            for (Mover& m : r.pj->sounds[l].movers) m = Mover{};
    };
    const auto go = [&](int l, int face) {
        r.ui->layerDown(l);
        r.ui->layerUp(l);
        for (int i = 0; i < 2; ++i) r.page(face);
    };
    const auto after = [&](int l) {
        std::string o = r.toast();
        for (const Mover& m : r.pj->sounds[l].movers)
            o += " " + std::to_string(m.target) + ":" + std::to_string(m.depth);
        return o;
    };
    int told = 0;
    r.ui->layerDown(0);
    r.ui->layerUp(0);
    r.key(Key::Flt1);
    ok(r.ui->place() == Place::Excite, "PRISM's first page, whose knobs movers reach");
    const int first = r.ui->page();
    for (int e = 0; e < 8; ++e)
        for (const bool arrow : {false, true}) {
            const int l = arrow ? 0 : 1;
            rest();
            go(0, first);
            r.ui->keyDown(Key::Amp);
            r.ui->turn(e, 5);
            if (arrow) r.key(Key::Right);
            else {
                r.ui->layerDown(1);
                r.ui->layerUp(1);
            }
            const int face = r.ui->page();
            ok(r.ui->mode() == Mode::Sound, "on a sound's page");
            rest();
            r.ui->turn(e, 5);
            const std::string held = after(l);
            r.ui->keyUp(Key::Amp);
            rest();
            go(l, face);
            aim(e, 5);
            ok(held == after(l),
               "knob " + std::to_string(e) + (arrow ? " after an arrow: " : " on the next lane: ") + held +
                   ", asked for afresh " + after(l));
            told += has(held, " TO ");
        }
    ok(told >= 4, "and some of them reach something: " + std::to_string(told));
}

// At a chord the arrows walk, + and - tie up and untie, the knobs are the chord's; the knob key's level is the whole
// Ground's.
static void testHarmony() {
    Rig r;
    r.key(Key::Info);
    ok(r.ui->mode() == Mode::Info && r.ui->face() == 0, "INFO opens on HARMONY");
    static const char* const kLabels[] = {"CHORD", "STACK", "BARS", "PUSH", "BASS", "VOICING", "SPREAD", "OCTAVE"};
    static const char* const kUpper[] = {"KEY", "STACK", "RATE", "ADVANCE", "SCALE", "WANDER", "SPREAD", "TURNAROUND"};
    bool labels = true;
    for (int i = 0; i < 8; ++i) labels = labels && r.label(i) == kLabels[i];
    ok(labels, "HARMONY's knobs are the chord you stand at: CHORD STACK BARS PUSH / BASS VOICING SPREAD OCTAVE");
    r.pj->key = 9;
    r.pj->scale = 2;   // A minor
    Progression& pg = r.pj->grounds[r.tp.pat].prog;
    pg.length = 3;
    pg.stack = 0;
    pg.rate = 1;
    for (int i = 0; i < 3; ++i) {
        pg.slots[i].degree = (uint8_t)i;
        pg.slots[i].flags = 0;
        pg.own[i] = ChordOwn{};
    }
    r.key(Key::Right);
    ok(r.ui->harmonyCursor() == 1 && r.ui->face() == 0,
       "the right arrow walks to the next chord, not to the next page");
    r.key(Key::Up);
    r.key(Key::Down);
    ok(pg.length == 3 && r.ui->harmonyCursor() == 1, "+ and - are the lane, as anywhere");
    r.marked(Key::Copy);
    r.marked(Key::Paste);
    ok(pg.length == 4 && pg.slots[2].degree == 1 && pg.slots[3].degree == 2 && r.ui->harmonyCursor() == 2 &&
           has(r.toast(), "CHORD 3 TIED UP"),
       "C ties the chord to the hand, P ties it up after this one, and you stand at the copy: " + r.toast());
    r.key(Key::SongK);
    ok(pg.length == 3 && pg.slots[2].degree == 2, "one UNDO unties it");
    r.ui->harmonyJump(1);
    r.marked(Key::Clear);
    ok(pg.length == 2 && pg.slots[0].degree == 0 && has(r.toast(), "UNTIED"),
       "the small ring unties the chord you stand at: " + r.toast());
    r.key(Key::SongK);
    ok(pg.length == 3 && pg.slots[1].degree == 1 && pg.slots[2].degree == 2, "and UNDO ties it up again where it was");
    r.ui->harmonyJump(1);
    r.key(Key::Ok);
    ok(pg.slots[1].flags & kSlotBorrow, "OK borrows the chord you stand at");
    r.key(Key::Ok);
    ok(!(pg.slots[1].flags & kSlotBorrow), "and again puts it back in key");
    r.turn(0, 1);
    ok(pg.slots[1].degree == 2 && r.val(0) == "C", "CHORD: the next of the scale: " + r.val(0));
    for (int i = 0; i < 5; ++i) r.turn(0, 1);
    ok(pg.slots[1].degree == 0 && (pg.slots[1].flags & kSlotBorrow) && r.val(0) == "A",
       "past VII the borrowed ones: A major in A minor: " + r.val(0));
    r.turn(0, -1);
    ok(pg.slots[1].degree == 6 && !(pg.slots[1].flags & kSlotBorrow), "and back");
    ok(r.val(1) == "GROUND'S", "STACK: as the Ground stacks, until it is turned");
    for (int i = 0; i < 5; ++i) r.turn(1, 1);
    ok(pg.own[1].stack == CK_SEVENTH + 1 && r.val(1) == "SEVENTH" && pg.own[0].stack == 0,
       "STACK: a seventh on this chord alone: " + r.val(1));
    ok(r.val(2) == "GROUND'S: 1 BAR", "BARS: its first stop is the Ground's RATE, and says what that is: " + r.val(2));
    r.turn(2, 1);
    ok(pg.own[1].beats == 1 && r.val(2) == "A BEAT", "then a beat: " + r.val(2));
    r.turn(2, 1);
    ok(pg.own[1].beats == 2 && r.val(2) == "HALF A BAR", "half a bar");
    for (int i = 0; i < 9; ++i) r.turn(2, 1);
    ok(pg.own[1].beats == cap::kChordBeats && r.val(2) == "4 BARS", "four bars at the most: " + r.val(2));
    for (int i = 0; i < 9; ++i) r.turn(2, -1);
    pg.rate = 2;
    ok(pg.own[1].beats == 0 && r.val(2) == "GROUND'S: 2 BARS",
       "and all the way down it follows RATE again: " + r.val(2));
    pg.rate = 1;
    for (int i = 0; i < 7; ++i) r.turn(2, 1);
    r.turn(3, -1);
    r.turn(3, -1);
    r.turn(3, -1);
    ok(pg.own[1].push == lim::kChordPush.hi && r.val(3) == "1/8 EARLY",
       "PUSH: left is earlier, an eighth at the most: " + r.val(3));
    r.turn(3, 1);
    r.turn(3, 1);
    r.turn(3, 1);
    r.turn(3, 1);
    ok(pg.own[1].push == lim::kChordPush.lo && r.val(3) == "1/16 LATE", "and a sixteenth late: " + r.val(3));
    r.turn(4, 1);
    ok(pg.own[1].bass == 1 && has(r.val(4), "3RD"), "BASS: the chord's third under it: " + r.val(4));
    for (int i = 0; i < 6; ++i) r.turn(4, 1);
    ok(pg.own[1].bass == kBassHold && has(r.val(4), "HOLD"),
       "its last stop holds the bass of the chord before: " + r.val(4));
    ok(has(r.val(5), "NEAR"), "VOICING: led from the chord before, and it says where that came out: " + r.val(5));
    r.turn(5, 1);
    r.turn(5, 1);
    ok(ownInv(pg.own[1]) == 2 && r.val(5) == "1ST INV", "or pinned: " + r.val(5));
    r.turn(6, 1);
    r.turn(6, 1);
    ok(ownSpread(pg.own[1]) == 2 && r.val(6) == "OPEN", "SPREAD of its own: " + r.val(6));
    r.turn(7, 1);
    ok(ownOctave(pg.own[1]) == 1 && r.val(7) == "HIGH", "OCTAVE: " + r.val(7));
    r.turn(7, -1);
    r.turn(7, -1);
    ok(ownOctave(pg.own[1]) == -1 && ownSpread(pg.own[1]) == 2 && ownInv(pg.own[1]) == 2,
       "one of the three leaves the other two alone");
    r.key(Key::SongK);
    ok(ownOctave(pg.own[1]) != -1 && ownSpread(pg.own[1]) == 2, "UNDO takes the OCTAVE turn back, and no other knob's");
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.ui->harmonyCursor() == 3 && r.ui->harmonySlot() == 2, "past the last chord, the NEXT berth");
    {   // no chord there yet: CHORD ties one up, as the last one is, and turns it; no other knob changes the boat
        // before
        const Progression before = pg;
        r.sv.now += 2000;
        r.turn(1, 1);
        r.turn(4, 1);
        ok(memcmp(&before, &pg, sizeof pg) == 0 && has(r.toast(), "TURN CHORD FIRST") && r.val(0) == "NEW CHORD",
           "at NEXT the other knobs turn nothing and say TURN CHORD FIRST: " + r.toast() + " / " + r.val(0));
        r.sv.now += 2000;
        r.turn(0, 1);
        ok(pg.length == 4 && pg.slots[3].degree == before.slots[2].degree + 1 &&
               pg.slots[2].degree == before.slots[2].degree && r.ui->harmonyCursor() == 3 && r.ui->harmonySlot() == 3 &&
               has(r.toast(), "CHORD 4 TIED UP"),
           "CHORD turned at NEXT ties up a chord there, one up from the last, and you stand on it: " + r.toast());
        r.turn(0, 1);
        ok(pg.length == 4 && pg.slots[3].degree == before.slots[2].degree + 2, "and turns it on from there");
        r.key(Key::SongK);
        ok(memcmp(&before, &pg, sizeof pg) == 0 && r.ui->harmonyCursor() == 3,
           "one UNDO takes the new chord away again");
    }
    r.chordKeys();
    r.tap(4);
    ok(pg.length == 3, "a chord key is heard, and without REC nothing is written");
    r.key(Key::Rec);
    r.tap(4);
    ok(pg.length == 4 && pg.slots[3].degree == 4 && pg.own[3].beats == 0 && r.ui->harmonyCursor() == 4,
       "with REC on it ties up one more there, and you stand at the berth after it");
    r.ui->harmonyJump(0);
    r.tap(5);
    ok(pg.slots[0].degree == 5 && r.ui->harmonyCursor() == 1, "at a chord a lane key writes it, and you step on");
    r.ui->keyDown(Key::Shift);
    r.tap(2);
    r.ui->keyUp(Key::Shift);
    ok(r.ui->harmonyCursor() == 1 && pg.slots[2].degree == 2 && r.ui->sel() == 2,
       "nine dots + a lane key: that lane, and nothing written");
    pg.length = 3;
    pg.own[2].beats = 2;
    r.ui->harmonyJump(2);
    r.marked(Key::Clear);
    ok(pg.length == 2 && pg.own[2].beats == 0,
       "an untied chord leaves an empty berth: the next one tied up there has no length of its own");
    r.ui->harmonyJump(2);
    r.tap(0);
    ok(pg.length == 3 && pg.own[2].beats == 0, "and it is a chord as the Ground has them");
    pg.length = 12;
    r.ui->harmonyJump(9);
    pg.rate = 8;
    pg.own[9].beats = 0;
    ok(r.val(2) == "GROUND'S: 8 BARS", "a chord the Ground makes longer than four bars says so on BARS: " + r.val(2));
    pg.rate = 1;
    pg.own[4].voice = 0xe0;
    sanitize(*r.pj);
    ok(ownOctave(pg.own[4]) == 0 && pg.own[4].voice == 0, "a voicing byte with bits no stop has comes back plain");
    pg.length = cap::kChordSlots;
    r.ui->harmonyJump(cap::kChordSlots);
    ok(r.ui->harmonyCursor() == cap::kChordSlots - 1, "sixteen chords: there is no berth past them");
    r.marked(Key::Paste);
    ok(pg.length == cap::kChordSlots && has(r.toast(), "SIXTEEN"), "and P says so: " + r.toast());
    pg.length = 1;
    r.ui->harmonyJump(0);
    r.marked(Key::Clear);
    ok(pg.length == 1 && has(r.toast(), "ONE CHORD STAYS"), "the last chord can't be untied: " + r.toast());
    r.key(Key::Spare);
    labels = true;
    for (int i = 0; i < 8; ++i) labels = labels && r.label(i) == kUpper[i];
    ok(labels, "the knob key: KEY, the Ground's STACK, RATE, ADVANCE / SCALE WANDER SPREAD TURNAROUND");
    r.turn(1, 1);
    ok(pg.stack == 1, "the Ground's STACK: a seventh");
    r.turn(2, 1);
    ok(pg.rate == 2, "RATE: two bars a chord");
    r.turn(5, 1);
    ok(pg.wander > 0, "WANDER");
    r.turn(7, 1);
    ok(pg.turnaround == 1 && r.val(7) == "ON", "TURNAROUND");
    Ground& g = r.pj->grounds[r.tp.pat];
    r.turn(3, 1);
    ok(pg.advance == ADV_BAR && has(r.toast(), "NO WORLD"),
       "ADVANCE with no world on the Ground stays on BAR and says why: " + r.toast());
    g.worlds[0].type = core::unit::Fireflies;
    g.worlds[1].type = core::unit::Sandpile;
    const int inA = worlds::find(core::unit::Fireflies)->channels, inB = worlds::find(core::unit::Sandpile)->channels;
    r.turn(3, 1);
    ok(pg.advance == ADV_WORLD && pg.world == 0 && pg.channel == 0 && r.cell(2).dis && r.val(3) == "FIRE FLY 1",
       "ADVANCE: FIREFLIES' first channel; RATE is then dimmed: " + r.val(3));
    for (int i = 0; i < inA; ++i) r.turn(3, 1);
    ok(pg.world == 1 && pg.channel == 0 && r.val(3).substr(0, 5) == "SAND ",
       "past its channels, SANDPILE's: " + r.val(3));
    for (int i = 0; i < inB + 3; ++i) r.turn(3, 1);
    ok(pg.world == 1 && pg.channel == inB - 1, "and it stops on the last");
    g.worlds[0].type = core::unit::Sandpile;
    ok(r.val(3).substr(0, 5) == "SAN2 ", "the same World twice: " + r.val(3));
    g.worlds[0].type = 0;
    ok(r.val(3).substr(0, 3) != "SAN", "the only World needs no name: " + r.val(3));
    g.worlds[0].type = core::unit::Fireflies;
    r.key(Key::Spare);
    ok(r.label(0) == "CHORD" && r.cell(2).dis && r.cell(3).dis,
       "the knob key again: the chord's knobs, and with a World moving the chords BARS and PUSH are dimmed");
    r.turn(2, 1);
    ok(has(r.toast(), "WORLD"), "and say why: " + r.toast());
    r.key(Key::Spare);
    g.worlds[1].type = core::kNoUnit;
    ok(r.val(3) == "NOTHING", "a world that has gone moves nothing, and ADVANCE says so");
    r.turn(3, -1);
    ok(pg.advance == ADV_BAR && r.val(3) == "BAR" && !r.cell(7).dis, "a turn down brings BAR and RATE back");
    r.key(Key::Spare);
    pg.length = 2;
    r.ui->harmonyJump(0);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.ui->face() == 0 && r.ui->harmonyCursor() == 2, "two chords: two steps to the NEXT berth");
    r.key(Key::Right);
    ok(r.ui->face() == 0 && r.ui->harmonyCursor() == 2, "and there the walk ends: nothing leaves the page");
    r.key(Key::Left);
    ok(r.ui->face() == 0, "the left arrow there: HARMONY again");
}

// Whole on the lanes that play chords, the root on a lane of one voice
static void testHarmonyHeard() {
    Rig r;
    Progression& pg = r.pj->grounds[r.tp.pat].prog;
    pg.length = 4;
    for (int i = 0; i < 4; ++i) {
        pg.slots[i].degree = 0;
        pg.slots[i].flags = 0;
    }
    for (int l = 0; l < kLanes; ++l) r.lane(l).h.pitch = (uint8_t)Follow::Free;
    r.lane(5).h.pitch = r.lane(6).h.pitch = r.lane(7).h.pitch = (uint8_t)Follow::Chord;
    r.pj->sounds[5].voices = 1;
    r.pj->sounds[6].voices = 4;
    r.pj->sounds[7].voices = 4;
    r.pj->sounds[7].mute = 1;
    r.harmony();
    r.chordKeys();
    r.key(Key::Rec);
    const auto on = [&](int lane) {
        std::vector<int> p;
        for (auto& o : r.rec.ons)
            if (o.lane == lane) p.push_back(o.pitch);
        return p;
    };
    r.ui->layerDown(0);
    r.run(4);
    const std::vector<int> root1 = on(5), triad1 = on(6);
    ok(pg.slots[0].degree == 0 && has(r.toast(), "I WRITTEN"), "stopped: lane key 1 writes I: " + r.toast());
    ok(root1.size() == 1 && triad1.size() == 3 && on(7).empty() && r.rec.ons.size() == 4,
       "and it is heard: a root on the lane of one voice, a triad on the next, nothing on a muted lane: " +
           std::to_string(r.rec.ons.size()));
    ok(triad1.size() == 3 && triad1[0] < triad1[1] && triad1[1] < triad1[2] && triad1[2] - triad1[0] <= 11,
       "the triad is three notes inside an octave");
    r.run(2000);
    ok(r.rec.offs.empty(), "it sounds while the key is down");
    r.ui->layerUp(0);
    r.run(2000);
    ok(r.rec.offs.size() == 4, "and ends when it is up: " + std::to_string(r.rec.offs.size()));
    r.rec.ons.clear();
    r.tap(3);
    r.run(4);
    const std::vector<int> root4 = on(5);
    ok(root4.size() == 1 && root1.size() == 1 && ((root4[0] - root1[0]) % 12 + 12) % 12 == 5,
       "lane key 4: the IV, a fourth over the I (in any octave)");
    r.rec.ons.clear();
    r.turn(0, 1);
    r.ui->tick();
    r.run(4);
    ok(pg.slots[2].degree == 1 && r.rec.ons.size() == 4,
       "the CHORD knob changes the chord you stand at and the new chord is heard: " + std::to_string(r.rec.ons.size()));
    r.rec.ons.clear();
    r.key(Key::Left);
    r.run(4);
    const std::vector<int> back = on(5);
    ok(r.ui->harmonySlot() == 1 && back.size() == 1 && back[0] == root4[0],
       "a step along the jetty: the chord reached is heard");
    r.rec.ons.clear();
    r.lane(5).h.pitch = r.lane(6).h.pitch = r.lane(7).h.pitch = (uint8_t)Follow::Free;
    const int at = r.ui->harmonySlot();
    r.tap(4);
    r.run(4);
    ok(pg.slots[at].degree == 4 && r.rec.ons.empty() && has(r.toast(), "NO LANE PLAYS V"),
       "no lane plays chords: written, and the page says why it is silent: " + r.toast());
    r.lane(5).h.pitch = (uint8_t)Follow::Chord;
    r.key(Key::Play);
    r.run(40);
    r.rec.ons.clear();
    const uint32_t dropped = r.tp.live.dropped();
    r.tap(2);
    r.run(2);
    ok(r.ui->waiting().chord == 2 && r.tp.live.dropped() == dropped,
       "playing, a chord key lands on the bar as before: " + r.toast());
}

static void testHarmonyHold() {
    Rig r;
    Progression& pg = r.pj->grounds[r.tp.pat].prog;
    pg.length = 4;
    for (int i = 0; i < 4; ++i) {
        pg.slots[i].degree = 0;
        pg.slots[i].flags = 0;
    }
    r.ui->keyDown(Key::Info);
    r.tap(4);
    r.ui->keyUp(Key::Info);
    ok(pg.slots[0].degree == 0 && r.ui->mode() == Mode::Play, "stopped: a chord is only heard; the hold opens no page");
    r.key(Key::Info);
    r.key(Key::Rec);
    r.ui->keyDown(Key::Info);
    r.tap(4);
    r.tap(3);
    r.ui->keyUp(Key::Info);
    ok(pg.slots[0].degree == 4 && pg.slots[1].degree == 3 && r.ui->mode() == Mode::Info,
       "on HARMONY with REC on: V then IV written at the cursor, and the page stays");
    r.ui->keyDown(Key::Info);
    r.tap(7);
    r.ui->keyUp(Key::Info);
    ok(pg.slots[2].degree == 3, "lane key 8: the last chord again");
    const int k0 = r.pj->key;
    r.ui->keyDown(Key::Info);
    r.tap(9);
    r.tap(8);
    r.ui->keyUp(Key::Info);
    ok(r.pj->key == k0 && pg.slots[3].degree == 0 && has(r.toast(), "END AT EIGHT"),
       "lane keys 9 and 10 are no chord, and say so: " + r.toast());
    r.key(Key::Rec);
    r.key(Key::Lane);
    r.key(Key::Info);
    ok(r.ui->mode() == Mode::Info, "INFO tapped alone opens HARMONY");
    r.key(Key::Info);
    for (int i = 0; i < 4; ++i) pg.slots[i].degree = 0;
    pg.rate = 4;
    r.key(Key::Play);
    r.run(200);
    ok(r.tp.chordDegree == 0, "playing: I sounds");
    r.ui->keyDown(Key::Info);
    r.tap(5);
    r.ui->keyUp(Key::Info);
    ok(r.ui->waiting().chord == 5 && r.tp.chordDegree == 0, "a tapped VI waits for the bar line");
    int blocks = 0;
    while (r.tp.chordDegree != 5 && blocks < 4000) {
        r.run(1);
        ++blocks;
    }
    ok(r.tp.chordDegree == 5 && pg.slots[0].degree == 0, "VI sounds from the bar line; the progression keeps its slot");
    r.lands(core::LandGrid::Step);
    r.ui->keyDown(Key::Info);
    r.tap(1);
    r.ui->keyUp(Key::Info);
    blocks = 0;
    while (r.tp.chordDegree != 1 && blocks < 4000) {
        r.run(1);
        ++blocks;
    }
    ok(r.tp.chordDegree == 1 && blocks <= 200,
       "LANDS on 16TH: II on the next step, not the bar (" + std::to_string(blocks) + " blocks)");
    r.ui->keyDown(Key::Rec);
    r.ui->keyDown(Key::Info);
    r.tap(4);
    r.ui->keyUp(Key::Info);
    const int slot = r.tp.chordSlot;
    blocks = 0;
    while (r.tp.chordDegree != 4 && blocks < 4000) {
        r.run(1);
        ++blocks;
    }
    r.ui->keyUp(Key::Rec);
    ok(r.tp.chordDegree == 4 && pg.slots[r.tp.chordSlot].degree == 4 && slot == r.tp.chordSlot,
       "REC held: V lands and is written into its slot");
    ok(r.ui->mode() != Mode::Record, "and REC's release does not open the recorder");
}

// app/ChordKeys.h: stopped, a chord writes the slot; playing, it lands on the bar and stays while held.
static void testChordKeyboard() {
    Rig r;
    Progression& pg = r.pj->grounds[r.tp.pat].prog;
    r.pj->key = 9;
    r.pj->scale = kScaleMinor;
    pg.length = 4;
    pg.rate = 1;
    for (int i = 0; i < 4; ++i) {
        pg.slots[i].degree = 0;
        pg.slots[i].flags = 0;
    }
    NoteSet down;
    auto press = [&](std::initializer_list<int> ns) {
        r.ui->chordKeys(down);
        for (int n : ns) {
            down.set(n);
            midi::Control c;
            c.what = midi::Ctl::ChordKey;
            c.index = (uint8_t)n;
            r.ui->midiControl(c);
        }
        r.ui->chordKeys(down);
    };
    auto lift = [&] {
        down = NoteSet{};
        r.ui->chordKeys(down);
    };
    r.key(Key::Info);
    r.key(Key::Rec);   // HARMONY, and what is played is written
    r.ui->keyDown(Key::Info);
    press({62, 66, 69});
    lift();
    r.ui->keyUp(Key::Info);
    ok(pg.slots[0].degree == 3 && (pg.slots[0].flags & kSlotBorrow) && r.ui->harmonySlot() == 1 &&
           has(r.toast(), "IV BORROWED"),
       "stopped: D F# A in A minor writes IV borrowed, the cursor moves on: " + r.toast());
    ok(r.ui->mode() == Mode::Info, "and HARMONY's hold leaves the page as it is");
    press({67});
    lift();
    ok(pg.slots[1].degree == 6 && !(pg.slots[1].flags & kSlotBorrow), "one finger on G: VII");
    press({60, 61});
    lift();
    ok(r.ui->harmonySlot() == 2 && has(r.toast(), "NO CHORD IN KEY"),
       "no chord of the key: said, nothing written: " + r.toast());
    r.key(Key::SongK);
    ok(pg.slots[1].degree == 0 && pg.slots[0].degree == 3, "UNDO takes back one chord");
    for (int i = 0; i < 4; ++i) {
        pg.slots[i].degree = 0;
        pg.slots[i].flags = 0;
    }
    r.ui->keyDown(Key::Info);
    press({67});
    lift();
    r.ui->keyUp(Key::Info);
    r.tp.pat = 1;
    ok(r.ui->harmonySlot() == 0, "another Ground's chords are written from its first slot");
    r.tp.pat = 0;
    pg.slots[0].degree = pg.slots[1].degree = pg.slots[2].degree = pg.slots[3].degree = 0;
    r.key(Key::Rec);
    r.key(Key::Lane);
    r.key(Key::Play);
    const auto toBar = [&](int bar) {
        for (int b = 0; r.tp.gstep < bar * cap::kStepsPerBar + 1 && b < 20000; ++b) {
            r.run(1);
            r.ui->chordKeys(down);
        }
    };
    toBar(0);
    press({65, 69, 72});
    for (int b = 0; b < 100; ++b) {
        r.run(1);
        r.sv.now += 1;
        r.ui->chordKeys(down);
    }
    ok(r.tp.chordDegree == 0 && r.ui->waiting().chord == 5, "playing: F A C waits for the bar line: " + r.toast());
    toBar(1);
    ok(r.tp.chordDegree == 5, "VI from the bar");
    toBar(2);
    ok(r.tp.chordDegree == 5, "held: still VI a bar later");
    toBar(3);
    ok(r.tp.chordDegree == 5, "and another");
    lift();
    toBar(4);
    ok(r.tp.chordDegree == 0 && pg.slots[1].degree == 0, "let go: the progression goes on, as it was");
    r.ui->keyDown(Key::Rec);
    press({62, 65, 69});
    for (int b = 0; b < 100; ++b) {
        r.run(1);
        r.sv.now += 1;
        r.ui->chordKeys(down);
    }
    toBar(6);
    lift();
    r.ui->keyUp(Key::Rec);
    ok(pg.slots[1].degree == 3 && pg.slots[2].degree == 3 && pg.slots[3].degree == 0,
       "REC held: a chord held for two bars is written in both slots");
}

// app/Learned.h: every knob either learns the one value it turns or says no.
static void testLearn() {
    using engines::colour::FILTER;
    auto cc = [](Rig& r, int n, int v, int ch = 0) {
        r.ui->midiIn({midi::Type::ControlChange, (uint8_t)ch, (uint8_t)n, (uint8_t)v});
        r.ui->midiKnobs();
    };
    auto learn = [](Rig& r, int enc, int d = 1) {
        r.ui->keyDown(Key::Info);
        r.ui->turn(enc, d);
        r.ui->keyUp(Key::Info);
    };
    {   // CABLES' rate: by the stamps, however seldom the main loop looks
        // 1 pulse a beat at 30 BPM ... 48 at 300
        for (const double perMinute : {30.0, 120.0, 240.0, 2328.0, 2880.0, 2892.0, 2976.0, 4176.0, 11520.0, 14400.0})
            for (const int pass : {1, 5, 16, 30, 50}) {
                Arrivals in;
                uint32_t word = 0;
                in.look(word, 1000);
                const double each = 60000.0 / perMinute;
                double t = each;
                int first = 0, changes = 0, was = 0, lines = 0;
                uint32_t now = 1000;
                const auto looks = [&](bool comes) {
                    now += (uint32_t)pass;
                    // as the interrupt has it: to a block
                    for (; comes && 1000 + t <= now; t += each)
                        word = Arrivals::more(word, (uint32_t)((1000 + t) / 0.7256) * 7256u * Arrivals::kFine / 10000u);
                    in.look(word, now);
                };
                while (now < 31000) {
                    looks(true);
                    if (in.perMinute && !first) first = in.perMinute;
                    changes += in.perMinute != was;
                    was = in.perMinute;
                    lines += in.on;
                }
                const std::string how = std::to_string(in.perMinute) + " for " + std::to_string(perMinute) +
                    ", a pass of " + std::to_string(pass);
                ok(in.on && fabs(in.perMinute - perMinute) <= 0.5 + perMinute / 500,
                   "what comes in is measured: " + how);
                ok(fabs(first - perMinute) <= 1 + perMinute / 200,
                   "and from the first number on: " + std::to_string(first) + ", " + how);
                ok(changes <= 3,
                   "a steady clock's number stands still: " + std::to_string(changes) + " changes, " + how);
                const float at = in.at(now);
                ok(at >= (float)in.count && at <= (float)in.count + 1.0f, "and runs on between two");
                while (now < 33400) looks(false);
                ok(perMinute == 30 || !in.on, "2.4 s of silence: nothing comes in, " + how);
                while (now < 36700) looks(false);
                ok(!in.on, "and 5.6 s after the slowest there is, " + how);
            }
    }
    {   // TAUGHT: moving one finds its row, the small ring forgets it
        Rig r;
        const auto open = [&] {
            r.home();
            r.ui->debugFirstPages();
            r.shiftKey(Key::File);
            r.key(Key::Right);
            r.key(Key::Right);
        };
        open();
        ok(r.ui->onTaught() && r.label(4) == "ROW" && r.cell(4).dis && r.ui->taughtRow() == -1,
           "TAUGHT, with nothing taught");
        r.marked(Key::Clear);
        ok(has(r.toast(), "NOTHING TO CLEAR"), "nothing to forget: " + r.toast());
        r.turn(4, 1);
        ok(has(r.toast(), "NO CONTROLLER TAUGHT"), "and the knob says so: " + r.toast());
        r.mix();
        learn(r, 0);
        cc(r, 74, 10);
        learn(r, 1);
        cc(r, 75, 10);
        learn(r, 2);
        cc(r, 76, 10, 4);
        open();
        ok(r.val(4) == "1/3", "a row each: " + r.val(4));
        cc(r, 76, 90, 4);
        ok(r.val(4) == "3/3" && r.ui->controllers().at(2).last == 90,
           "the one that moves comes to its row: " + r.val(4));
        cc(r, 76, 90, 5);
        ok(r.val(4) == "3/3" && r.ui->movedCc().cc == 76 && r.ui->movedCc().channel == 5,
           "one that is not taught moves no row, and is named");
        r.turn(4, -3);
        ok(r.val(4) == "1/3", "the row stops at the top");
        r.turn(4, 1);
        ok(r.val(4) == "2/3", "the knob is the row too");
        cc(r, 76, 40, 4);
        ok(r.val(4) == "2/3", "a row picked by hand stays while a worn controller chatters");
        const Project was = *r.pj;
        r.marked(Key::Clear);
        r.sv.now += 30;
        r.marked(Key::Clear);
        ok(r.ui->controllers().count() == 3 && has(r.toast(), "AGAIN FORGETS CC 75"),
           "the ring asks, and a bounce is no answer: " + r.toast());
        r.sv.now += 500;
        r.marked(Key::Clear);
        ok(r.ui->controllers().count() == 2 && r.ui->controllers().at(0).cc == 74 &&
               r.ui->controllers().at(1).cc == 76 && has(r.toast(), "CC 75 FORGOTTEN"),
           "the ring forgets the row, and the rest stay in order: " + r.toast());
        ok(!memcmp(&was, r.pj, sizeof was), "and nothing in the song moves");
        // first UNDO: the list's; next: the song's (its controller turned the PAN)
        r.sv.now += 3000;
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: CC 75") && !memcmp(&was, r.pj, sizeof was) && r.ui->controllers().find(75, 0) >= 0,
           "UNDO straight after a forget has the row again, and leaves the song alone: " + r.toast());
        r.sv.now += 500;
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE") && memcmp(&was, r.pj, sizeof was) && r.ui->controllers().count() == 3,
           "the next press undoes the song's last change, as on any page: " + r.toast());
        r.shiftKey(Key::SongK);
        ok(!memcmp(&was, r.pj, sizeof was), "and REDO has it again");
        ok(r.ui->controllers().at(1).cc == 75 && r.val(4) == "2/3",
           "the row is in its old place, and under the hand: " + r.val(4));
        r.sv.now += 3000;
        r.marked(Key::Clear);
        r.sv.now += 500;
        r.marked(Key::Clear);
        ok(r.ui->controllers().count() == 2 && r.ui->controllers().find(75, 0) < 0, "forgotten again");
        r.ui->midiKnobs();
        ok(!has(r.sv.controllers, "75 1") && has(r.sv.controllers, "76 5"), "the card has it so: " + r.sv.controllers);
        for (int i = 0; i < 4; ++i) {
            r.sv.now += 500;
            r.marked(Key::Clear);
        }
        ok(!r.ui->controllers().count() && r.val(4) == "-", "the last one gone");
        r.mix();
        learn(r, 0);
        cc(r, 74, 10);
        learn(r, 1);
        cc(r, 75, 10);
        open();
        r.turn(4, -1);
        r.sv.now += 2500;
        cc(r, 75, 60);
        ok(r.val(4) == "2/2", "and later the one that moves comes to its row again");
    }
    {
        Rig r;
        r.mix();
        const int before = r.pj->sounds[0].colour[engines::colour::LEVEL];
        const Mode was = r.ui->mode();
        const Project p0 = *r.pj;
        learn(r, 0);
        ok(!memcmp(&p0, r.pj, sizeof(Project)) && has(r.toast(), "NOW MOVE A CONTROLLER") && r.ui->mode() == was,
           "the knob asks for a controller, and stays where it was: " + r.toast());
        cc(r, 74, 127, 2);
        ok(r.ui->controllers().count() == 1 && has(r.toast(), "CC 74 TURNS"), "learned: " + r.toast());
        ok(!memcmp(&p0, r.pj, sizeof(Project)), "learning it turns nothing");
        cc(r, 74, 0, 2);
        const KnobRef k = r.ui->controllers().at(0).knob;
        LearnedSpot s;
        ok(knobSpot(*r.pj, 0, k, s) && *(int16_t*)s.at == s.lo, "0 is the knob's bottom");
        cc(r, 74, 127, 2);
        ok(*(int16_t*)s.at == s.hi, "127 its top");
        cc(r, 74, 0, 3);
        ok(*(int16_t*)s.at == s.hi, "another channel's 74 is another controller");
        ok(r.sv.controllerWrites == 1 && r.sv.controllers.compare(0, 7, "74 3 V ") == 0,
           "the list is on the card: " + r.sv.controllers);
        r.key(Key::SongK);
        ok(*(int16_t*)s.at != s.hi, "a sweep is one gesture to UNDO");
        Rig r2;
        r2.sv.controllers = r.sv.controllers;
        r2.ui->readControllers();
        cc(r2, 74, 127, 2);
        ok(r2.ui->controllers().count() == 1 && r2.ui->controllers().at(0).knob == k && knobSpot(*r2.pj, 0, k, s) &&
               *(int16_t*)s.at == s.hi,
           "and is read back at the next start");
        r.key(Key::Play);
        learn(r, 0);
        cc(r, 75, 10, 2);
        ok(r.ui->controllers().count() == 1 && r.ui->controllers().at(0).cc == 75 && r.sv.controllerWrites == 1,
           "a knob has one controller; playing, the card waits");
        r.key(Key::Stop);
        r.ui->midiKnobs();
        ok(r.sv.controllerWrites == 2, "STOP writes it");
        learn(r, 0);
        r.key(Key::Clear);
        r.ui->midiKnobs();
        ok(r.ui->controllers().count() == 0 && has(r.toast(), "CC 75 FORGOTTEN") && r.sv.controllers.empty(),
           "the small ring forgets it: " + r.toast());
        // the fixed map is back
        learn(r, 0);
        r.key(Key::Lane);
        cc(r, 87, 20);
        ok(r.ui->controllers().count() == 0 && r.pj->fx.punch[kPunchAmount] == 20, "another key: nothing is learned");
        r.mix();
        learn(r, 0);
        cc(r, 87, 20);
        const int punch = r.pj->fx.punch[kPunchAmount];
        cc(r, 87, 99);
        ok(r.pj->fx.punch[kPunchAmount] == punch && r.ui->controllers().count() == 1,
           "a CC of the fixed map can learn too, and then has only that job");
        (void)before;
    }
    // the small ring forgets its controller, and never clears the lane
    for (const int where : {0, 1, 2}) {   // the lane's sound, its knob on MIX, a gold one
        Rig r;
        if (where) r.mix();
        else r.page(kFaceColour);
        const int enc = where == 2 ? 7 : 0;
        const std::string at = where == 2 ? "a gold knob: " : where ? "a lane's knob on MIX: " : "a sound's knob: ";
        setSource(r.pj->grounds[0].lanes[0], SRC_STEPS);
        setStepOn(stepAt(r.pj->grounds[0], 0, 0), true);
        r.ui->undoing().start();
        if (where == 2) {
            r.ui->keyDown(Key::Spare);
            r.ui->turn(enc, 1);
            r.ui->turn(enc, -1);
        }
        r.ui->undoing().start();
        const std::unique_ptr<Project> p0(new Project(*r.pj));
        const auto ring = [&](const char* says) {
            r.key(Key::Clear);
            ok(!memcmp((const void*)p0->grounds, (const void*)r.pj->grounds, sizeof p0->grounds) &&
                   !r.ui->undoing().undos() && has(r.toast(), says),
               at + "the small ring says " + says + ": " + r.toast());
        };
        r.ui->keyDown(Key::Info);
        r.ui->turn(enc, 1);
        ok(has(r.toast(), "NOW MOVE A CONTROLLER"), at + r.toast());
        ring("HAS NO CONTROLLER");
        const std::string name = r.toast().substr(0, r.toast().find(" HAS"));
        ring("HAS NO CONTROLLER");
        cc(r, 76, 10);
        ok(!r.ui->controllers().count(), at + "the ring ended the question");
        r.ui->turn(enc, 1);
        cc(r, 76, 10);
        ok(r.ui->controllers().count() == 1 && has(r.toast(), ("CC 76 TURNS " + name).c_str()),
           at + "it is named as the ring named it, " + name + ": " + r.toast());
        r.ui->turn(enc, 1);
        ring("CC 76 FORGOTTEN");
        ring("HAS NO CONTROLLER");
        r.ui->keyUp(Key::Info);
        if (where == 2) r.ui->keyUp(Key::Spare);
        ok(!r.ui->controllers().count(), at + "forgotten");
        r.key(Key::Clear);
        ok(has(r.toast(), "AGAIN EMPTIES 1"), at + "INFO let go, the ring is the lane's again: " + r.toast());
    }
    {   // greyed knobs, and ones nothing can learn, too
        Rig r;
        setSource(r.pj->grounds[0].lanes[0], SRC_STEPS);
        setStepOn(stepAt(r.pj->grounds[0], 0, 0), true);
        int none = 0;
        std::set<std::string> faces;
        for (int pg = 0; pg < 24; ++pg) {   // four faces of six places; fewer come round again
            const Place at[] = {Place::Excite, Place::Colour, Place::Movers, Place::Fx, Place::World, Place::Mix};
            if (pg % 4 == 0) r.key(viewOf(at[pg / 4]).key);
            else r.key(Key::Right);
            faces.insert(std::to_string(pg / 4) + r.labels(0) + r.labels(4));
            for (int i = 0; i < 8; ++i) {
                r.ui->keyDown(Key::Info);
                r.ui->turn(i, 1);
                none += !has(r.toast(), "NOW MOVE");
                r.key(Key::Clear);
                r.ui->keyUp(Key::Info);
                ok(stepOn(stepAt(r.pj->grounds[0], 0, 0)) && has(r.toast(), "HAS NO CONTROLLER"),
                   "page " + std::to_string(pg) + ", knob " + std::to_string(i) + ": " + r.toast());
            }
        }
        ok(faces.size() >= 10, "faces seen: " + std::to_string(faces.size()));
        ok(none > 0, "some of them cannot learn one: " + std::to_string(none));
    }
    {   // the controller moved next was meant for it: it throws no lane until it has rested
        Rig r;
        r.home();
        r.ui->keyDown(Key::Info);
        r.ui->keyDown(Key::Spare);
        r.ui->turn(0, 1);
        r.ui->keyUp(Key::Spare);
        r.ui->keyUp(Key::Info);
        ok(has(r.toast(), "NO CONTROLLER FOR SWING"), r.toast());
        const auto thrown = [&] { return r.ui->thrown(0) & 1; };
        for (int v = 60; v < 128; v += 4) {
            r.sv.now += 20;
            cc(r, 20, v);
        }
        ok(!thrown() && has(r.toast(), "NO CONTROLLER FOR SWING"),
           "the controller moved for it throws no lane: " + r.toast());
        cc(r, 21, 127);
        ok(r.ui->thrown(0) & 2, "another one has its job");
        cc(r, 21, 0);
        r.sv.now += 1100;
        cc(r, 20, 127);
        ok(thrown(), "rested, it throws lane 1 again");
        cc(r, 20, 0);
        const auto asked = [&] {
            r.sv.now += 1100;
            r.home();
            r.ui->keyDown(Key::Info);
            r.ui->turn(0, 1);
            r.ui->keyUp(Key::Info);
            ok(has(r.toast(), "NO CONTROLLER FOR TEMPO"), r.toast());
        };
        asked();
        cc(r, 20, 0);
        ok(!thrown(), "a throw is let go, whatever was asked");
        cc(r, 90, 5);
        cc(r, 23, 127);
        ok(!(r.ui->thrown(0) & 8), "one with no job twitched: the next is still the one that was meant");
        asked();
        r.ui->layerDown(1);
        r.ui->layerUp(1);
        cc(r, 23, 127);
        ok(r.ui->thrown(0) & 8, "a lane key ends the wait too");
        cc(r, 23, 0);
        r.mix();
        learn(r, 7);
        cc(r, 74, 0);
        const int16_t level = r.pj->sounds[1].colour[engines::colour::LEVEL];
        asked();
        cc(r, 74, 127);
        ok(r.pj->sounds[1].colour[engines::colour::LEVEL] != level,
           "a controller that has a knob turns it, whatever was asked");
        learn(r, 0);   // the next key lets it go
        r.key(Key::Lane);
        cc(r, 20, 127);
        ok(thrown(), "a key pressed since: the controller is not that knob's");
        Text t;
        untaught(*r.pj, 20, 0, t);
        ok(t == "CC 20, CH 1 throws lane 1 into DELAY until you teach it a knob", t.c_str());
        t.clear();
        untaught(*r.pj, 61, 15, t);
        ok(t == "CC 61, CH 16 throws lane 10 into REVERB until you teach it a knob", t.c_str());
        t.clear();
        untaught(*r.pj, 87, 0, t);
        ok(t == "CC 87, CH 1 turns FILTER of the whole mix until you teach it a knob", t.c_str());
        t.clear();
        untaught(*r.pj, 74, 0, t);
        ok(t == "CC 74, CH 1 just moved: it has learned no knob", t.c_str());
    }
    {
        Rig r;
        r.mixPage(MixPages::Pump);
        learn(r, 5);
        cc(r, 70, 0);
        cc(r, 70, 90);
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: ALL HOLD"), "a sweep of gold PUMP's HOLD: " + r.toast());
    }
    {
        Rig r;
        r.mixPage(MixPages::SendA);
        for (int i = 0; i < 8 && !r.ui->controllers().count(); ++i) {
            learn(r, i);
            if (has(r.toast(), "NOW MOVE")) cc(r, 70, 0);
        }
        LearnedSpot s;
        ok(r.ui->controllers().count() == 1 && knobSpot(*r.pj, 0, r.ui->controllers().at(0).knob, s),
           "a desk knob learns");
        const int home = *(int16_t*)s.at;
        r.ui->keyDown(Key::StepK);
        cc(r, 70, home > s.hi / 2 ? 0 : 127);
        const int away = *(int16_t*)s.at;
        r.ui->keyUp(Key::StepK);
        ok(away != home && *(int16_t*)s.at == home, "TEMP takes a controller's sweep home");
    }
    {   // an engine's knob waits for its engine; a world's is whatever world is there
        Rig r;
        r.pj->sounds[0].engine = core::unit::Metal;
        app::makeSound(r.pj->sounds[0], core::unit::Metal, engines::paramsOf);
        r.key(viewOf(Place::Excite).key);
        for (int i = 0; i < 8 && !r.ui->controllers().count(); ++i) {
            learn(r, i);
            if (has(r.toast(), "NOW MOVE")) cc(r, 71, 0);
        }
        ok(r.ui->controllers().count() == 1 && r.ui->controllers().at(0).knob.unit == core::unit::Metal,
           "an engine knob learns");
        app::makeSound(r.pj->sounds[0], core::unit::Drum, engines::paramsOf);
        const Project p0 = *r.pj;
        cc(r, 71, 127);
        cc(r, 71, 3);
        ok(!memcmp(&p0, r.pj, sizeof(Project)), "another engine on the lane: the controller waits");
    }
    {
        Rig r;
        r.pj->sounds[0].engine = core::unit::Prism;
        app::makeSound(r.pj->sounds[0], core::unit::Prism, engines::paramsOf);
        int n = 0, seen = 0;
        const core::ParamDef* d = engines::paramsOf(core::unit::Prism, &n);
        for (int i = 0; i < n; ++i) {
            if (!(d[i].flags & core::kDown)) continue;
            LearnedSpot s;
            ok(knobSpot(*r.pj, 0, KnobRef{KnobRef::Value, 0, (uint8_t)i, core::unit::Prism}, s),
               std::string(d[i].name) + " can be learned");
            ok(ccValue(s, 0) == d[i].hi && ccValue(s, 127) == d[i].lo + 1 && ccValue(s, 40) > ccValue(s, 90),
               std::string(d[i].name) + " runs down as the controller goes up");
            ++seen;
        }
        ok(seen == 2, "BITS and RATE: " + std::to_string(seen));
    }
    {   // a sampler lane: every knob but the sample learns
        Rig r;
        makeNewProject(*r.pj);
        const int lane = 7;
        ok(r.ui->project().sounds[lane].engine == core::unit::Sampler, "lane 8 plays a sample");
        r.ui->ps.sel = lane;
        int learned = 0;
        std::string bad;
        for (int face : kLanePageIds)
            for (int e = 0; e < kParamsPerPage; ++e) {
                if (face == PG_MOD) continue;   // what is left of it is on FILTER
                const auto [page, at] = pageKnob(face, e);
                const app::ParamDef& p = pageDef(page).p[at];
                r.ui->ps.mode = Mode::Sound;
                r.ui->ps.page = face;
                if (!strcmp(p.name, "-")) continue;
                const Project p0 = *r.pj;
                const int stands = r.ui->placeOfKnob(e);
                learn(r, stands);
                const bool takes = has(r.toast(), "NOW MOVE");
                if (memcmp(&p0, r.pj, sizeof(Project))) bad += std::string(" ") + p.name + " moved;";
                if (takes == (p.unit == Unit::Sample)) {
                    bad += std::string(" ") + p.name + ": " + r.toast() + ";";
                    continue;
                }
                if (!takes) continue;
                ++learned;
                cc(r, 31, 64);
                for (const int v : {0, 127}) {
                    cc(r, 31, v);
                    const int want = !!v != countsDown(p) ? samplerMax(page, at, p.max) : p.min,
                              now = r.pj->sounds[lane].params[lanePageIndex(page) * kParamsPerPage + at];
                    app::Text shown;
                    formatParam(shown, page, at, want, &r.ui->samples());
                    if (now != want)
                        bad +=
                            std::string(" ") + p.name + " at " + std::to_string(v) + " is " + std::to_string(now) + ";";
                    if (page != PG_LOOP && r.val(stands) != shown.c_str())
                        bad += std::string(" ") + p.name + " shows " + r.val(stands) + ", not " + shown.c_str() + ";";
                }
            }
        ok(learned == 47 && bad.empty(), "a sampler's knobs learn: " + std::to_string(learned) + bad);
        makeNewProject(*r.pj);
        r.ui->ps.page = PG_SLC;
        learn(r, SLC_GRID);
        cc(r, 31, 0);
        learn(r, SLC_MODE);
        cc(r, 32, 64);
        const auto settle = [&] {
            for (int i = 0; i < 10; ++i) {
                r.sv.now += 60;
                r.ui->tick();
            }
            const SliceMap* m = findSlices(*r.pj, r.pj->sounds[lane].params[0]);
            return m ? (int)m->count : 0;
        };
        cc(r, 32, 0);
        cc(r, 32, 127);
        const int before = settle();
        cc(r, 31, 127);
        const int after = settle();
        ok(before > 0 && after > before,
           "a grid by a controller cuts again: " + std::to_string(before) + " slices, then " + std::to_string(after));
    }
    {   // every place, face and knob; a no is not silent
        Rig r;
        int learned = 0, not_ = 0, wrong = 0;
        for (Key k : {Key::Lane, Key::Osc1, Key::Osc2, Key::Sub, Key::Flt1, Key::Flt2, Key::Grit, Key::Amp, Key::ModK,
                      Key::Mixer})
            for (int f = 0; f < kFacesPerKey; ++f)
                for (int e = 0; e < 8; ++e) {
                    r.key(Key::Lane);
                    if (r.ui->mode() != Mode::Play) r.key(Key::Lane);
                    if (k != Key::Lane) r.key(k);
                    for (int i = 0; i < f && k != Key::Lane; ++i) r.key(Key::Right);
                    r.sv.now += 5000;
                    r.ui->tick();
                    learn(r, e);
                    if (!has(r.toast(), "NOW MOVE")) {
                        ++not_;
                        continue;
                    }
                    const Project p0 = *r.pj;
                    cc(r, 30, 1);
                    cc(r, 30, 127);
                    cc(r, 30, 0);
                    const Project p1 = *r.pj;
                    int moved = 0;
                    LearnedSpot s;
                    knobSpot(*r.pj, r.tp.pat, r.ui->controllers().at(0).knob, s);
                    const size_t at = (size_t)((uint8_t*)s.at - (uint8_t*)r.pj);
                    for (size_t b = 0; b < sizeof(Project); ++b)
                        if (((const uint8_t*)&p0)[b] != ((const uint8_t*)&p1)[b] &&
                            (b < at || b >= at + (size_t)s.wide))
                            ++moved;
                    wrong += moved != 0 || r.ui->controllers().count() != 1;
                    ++learned;
                }
        printf("learn: %d knobs learn, %d say no\n", learned, not_);
        ok(learned > 60 && !wrong,
           "each learned knob moves its own value and nothing else: " + std::to_string(learned) + ", wrong " +
               std::to_string(wrong));
    }
    {   // one knob to a controller, the song and TEMP, for as long as the slot holds that effect
        Rig r;
        fx::lane::Settings& t = r.pj->sounds[3].slots;
        t.rec[1].effect = core::unit::LaneDelay;
        const auto off = [&](const void* p) { return (uint32_t)((const uint8_t*)p - (const uint8_t*)r.pj); };
        const KnobRef k = knobAt(*r.pj, 0, off(&t.rec[1].v[2]));
        LearnedSpot at;
        int n = 0;
        const core::ParamDef* d = engines::paramsOf(core::unit::LaneDelay, &n);
        ok(k == KnobRef{KnobRef::Effect, 3, 18, core::unit::LaneDelay} && knobSpot(*r.pj, 0, k, at) &&
               at.at == &t.rec[1].v[2] && at.lo == d[2].lo && at.hi == d[2].hi && at.def == d + 2,
           "a slot's knob can be learned");
        int16_t amp[kFxParams] = {2, 90, 70, 50, 80, 64, 3, 90};
        const int in = ampToSlot(r.pj->sounds[5].slots, amp);
        ok(in >= 0 && knobSpot(*r.pj, 0, KnobRef{KnobRef::Value, 5, 1, core::unit::FxAmp}, at) &&
               at.at == &r.pj->sounds[5].slots.rec[in].v[old_amp::slotValue(1)],
           "a controller that learned an old amp's DRIVE turns it in its slot");
        ok(!knobAt(*r.pj, 0, off(&t.rec[1].effect)).kind && !knobAt(*r.pj, 0, off(&t.rec[0].v[2])).kind &&
               !knobAt(*r.pj, 0, off(&t.order)).kind,
           "which effect it is, an empty slot and the order are no knobs");
        ok(!strcmp(knobWords(*r.pj, SongKnob{core::unit::LaneDelay, MoveKind::Slot, 18, 3}).knob.c_str(), d[2].name),
           "it goes by its name");
        LearnedList l, again;
        l.learn(20, 0, k);
        char text[LearnedList::kTextMax];
        l.print(text, sizeof text);
        again.parse(text);
        ok(again.count() == 1 && again.at(0).knob == k, "the card's file keeps it");
        t.rec[1].effect = core::unit::LaneRoom;
        ok(!knobSpot(*r.pj, 0, k, at), "another effect there: it does nothing");
        // past a sampler's pages: no table is read past its end (only a sanitizer build sees the read)
        bool none = true;
        for (int i = kLanePages * kParamsPerPage; i < 256; ++i)
            none &= !knobSpot(*r.pj, 0, KnobRef{KnobRef::Value, 0, (uint8_t)i, core::unit::Sampler}, at);
        ok(none, "a sampler's value past its pages is no knob");
    }
    {
        LearnedList l;
        l.parse(
            "74 3 V 0 65535 12\nhello\n\n300 1 V 0 1 1\n7 0 V 0 1 1\n7 17 V 0 1 1\n8 1 X 0 1 1\n9 1 W 1 0 4\n10 1 V 1");
        ok(l.count() == 2 && l.at(0).channel == 2 && l.at(0).knob.unit == 65535 && l.at(1).knob.kind == KnobRef::World,
           "good lines only: " + std::to_string(l.count()));
        LearnedList full;
        for (int i = 0; i < cap::kLearned; ++i)
            full.learn(100 + i % 19, 14 - i / 19, KnobRef{KnobRef::Value, 9, (uint8_t)(200 + i), 65000});
        ok(full.count() == cap::kLearned && !full.learn(5, 0, KnobRef{KnobRef::Master, 0, 0, 0}), "full says no");
        char t[LearnedList::kTextMax];
        full.print(t, sizeof(t));
        LearnedList back;
        back.parse(t);
        ok(back.count() == cap::kLearned && back.at(cap::kLearned - 1).knob == full.at(cap::kLearned - 1).knob,
           "all of it fits the file");
        const LearnedSpot bi{{nullptr, 2, -1000, 1000}}, uni{{nullptr, 2, 0, 1000}};
        ok(ccValue(bi, 0) == -1000 && ccValue(bi, 64) == 0 && ccValue(bi, 127) == 1000 && ccValue(uni, 0) == 0 &&
               ccValue(uni, 127) == 1000,
           "64 is a two-sided knob's middle");
        static Project pj;
        makeNewProject(pj);
        WorldSetup& w = pj.grounds[0].worlds[0];
        w.type = core::unit::Tombola;
        LearnedSpot spin;
        const auto at = [&](int v) {
            w.knobs[0] = (uint8_t)ccValue(spin, v);
            return (int)worlds::stopOf(*spin.world, w.knobs, 0).shows;
        };
        ok(knobSpot(pj, 0, KnobRef{KnobRef::World, 0, 0, 0}, spin) && at(0) == -7 && at(64) == 0 && at(73) == 1 &&
               at(82) == 2 && at(127) == 7,
           "a World's knob goes from setting to setting");
    }
}

// app/Learned.h MorphHold: a pedal between home and the last TEMP hold
static void testMorph() {
    auto cc = [](Rig& r, int n, int v) {
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)n, (uint8_t)v});
        r.ui->midiKnobs();
    };
    auto hold = [](Rig& r) {
        r.mixPage(MixPages::SendA);
        r.ui->keyDown(Key::StepK);
        for (int e = 0; e < 8; ++e) r.ui->turn(e, e % 2 ? -9 : 9);
        r.away = *r.pj;
        r.ui->keyUp(Key::StepK);
    };
    {
        Rig r;
        const Project home = *r.pj;
        cc(r, 89, 100);
        ok(!memcmp(&home, r.pj, sizeof(Project)) && has(r.toast(), "TURN KNOBS WITH TEMP"),
           "nothing to morph to yet, and it says so");
        cc(r, 89, 0);
        hold(r);
        ok(!memcmp(&home, r.pj, sizeof(Project)) && memcmp(&home, &r.away, sizeof(Project)), "TEMP let go: home");
        cc(r, 89, 127);
        ok(!memcmp(&r.away, r.pj, sizeof(Project)) && r.ui->tempHeld(), "the pedal down: the whole hold, again");
        cc(r, 89, 64);
        ok(memcmp(&r.away, r.pj, sizeof(Project)) && memcmp(&home, r.pj, sizeof(Project)), "half way");
        cc(r, 89, 1);
        ok(!memcmp(&home, r.pj, sizeof(Project)) && !r.ui->tempHeld(), "a worn pedal's rest: home, and let go");
        cc(r, 89, 127);
        cc(r, 89, 0);
        ok(!memcmp(&home, r.pj, sizeof(Project)), "again");
        cc(r, 89, 90);
        r.ui->keyDown(Key::StepK);
        const Project at = *r.pj;
        cc(r, 89, 10);
        ok(!memcmp(&at, r.pj, sizeof(Project)), "the TEMP key down: the pedal waits");
        r.ui->keyUp(Key::StepK);
        ok(!memcmp(&home, r.pj, sizeof(Project)) && !r.ui->tempHeld(), "let go: home");
        hold(r);
        cc(r, 89, 127);
        ok(r.sv.saveSlot(4, home), "slot 5 written");
        r.tp.wires.set(Wire::SongChange, 1);
        midi::Control c;
        c.what = midi::Ctl::LoadSlot;
        c.index = 4;
        r.ui->midiControl(c);
        ok(!r.ui->tempHeld() && !memcmp(&home.fx, &r.pj->fx, sizeof(home.fx)),
           "a load with the pedal down: the new song, at home");
        const Project loaded = *r.pj;
        cc(r, 89, 60);
        ok(!memcmp(&loaded, r.pj, sizeof(Project)), "and the old song's hold is gone");
    }
    {
        Rig r;
        const Project home = *r.pj;
        hold(r);
        r.key(Key::Play);
        cc(r, 89, 127);
        cc(r, 89, 0);
        ok(!memcmp(&home.fx, &r.pj->fx, sizeof(home.fx)) && tempPending(r.tp.temp),
           "at rest it is home before the line");
        cc(r, 89, 127);
        ok(!memcmp(&r.away.fx, &r.pj->fx, sizeof(home.fx)) && r.ui->tempHeld(),
           "pressed again before it: the hold goes on");
        cc(r, 89, 0);
        ok(!memcmp(&home.fx, &r.pj->fx, sizeof(home.fx)), "and home again");
    }
    {
        Rig r;
        hold(r);
        r.ui->undoing().start();
        const auto mute = [&](int l) {
            r.ui->keyDown(Key::Mute);
            r.ui->layerDown(l);
            r.ui->layerUp(l);
            r.ui->keyUp(Key::Mute);
        };
        const auto wait = [&](uint32_t ms) {
            for (uint32_t t = 0; t < ms; t += 20) {
                r.sv.now += 20;
                r.ui->tick();
            }
        };
        cc(r, 89, 64);
        const Project half = *r.pj;
        const int kept = r.sv.keeps;
        mute(1);
        wait(5000);
        ok(r.sv.keeps == kept + 1 && r.pj->sounds[1].mute, "the work file is kept with the pedal down");
        mute(2);
        r.key(Key::SongK);
        ok(!r.pj->sounds[2].mute && r.pj->sounds[1].mute && has(r.toast(), "MUTE"),
           "UNDO takes the last mute, and that alone: " + r.toast());
        r.key(Key::SongK);
        ok(!memcmp(&half, r.pj, sizeof(Project)), "then the first, and the pedal's values are where it has them");
        r.key(Key::SongK);
        ok(has(r.toast(), "NOTHING TO UNDO"), "the pedal's own move is no gesture: " + r.toast());
        r.mixPage(MixPages::SendA);
        const Project was = *r.pj;
        r.ui->turn(0, -3);
        const Project turned = *r.pj;
        ok(memcmp(&was, &turned, sizeof(Project)), "a knob turned");
        cc(r, 89, 90);
        const Project more = *r.pj;
        cc(r, 89, 0);
        size_t moved = 0, wrong = 0;
        const uint8_t *w = (const uint8_t*)&was, *t = (const uint8_t*)&turned, *m = (const uint8_t*)&more,
                      *n = (const uint8_t*)r.pj;
        for (size_t i = 0; i < sizeof(Project); ++i)
            if (w[i] != t[i]) {
                ++moved;
                wrong += m[i] != t[i] || n[i] != t[i];
            }
        ok(moved && !wrong, "it stays where the hand put it, with the pedal further down and with it home");
        r.key(Key::SongK);
        cc(r, 89, 64);
        ok(!memcmp(&half, r.pj, sizeof(Project)), "one UNDO, and from its rest the pedal has every knob again");
        cc(r, 89, 0);
    }
    {   // the song is what the same hands make of it with no pedal
        Rig a, b;
        hold(a);
        hold(b);
        for (Rig* r : {&a, &b}) r->key(Key::Lane);   // (the hands stay off the pedal's knobs)
        a.ui->undoing().start();
        b.ui->undoing().start();
        uint32_t seed = 7;
        const auto dice = [&](int n) {
            seed = seed * 1664525u + 1013904223u;
            return (int)((seed >> 16) % (uint32_t)n);
        };
        int differ = 0, undone = 0;
        for (int i = 0; i < 1200; ++i) {
            const int what = dice(8), x = dice(8), d = dice(2) ? 3 : -3, at = dice(128);
            if (dice(2)) cc(a, 89, at);
            for (Rig* r : {&a, &b}) {
                switch (what) {
                    case 0:
                    case 1:
                        r->ui->keyDown(Key::Mute);
                        r->ui->layerDown(x);
                        r->ui->layerUp(x);
                        r->ui->keyUp(Key::Mute);
                        break;
                    case 2:
                    case 3:
                        r->key(Key::Mixer);
                        r->ui->turn(x % 2, d);
                        break;
                    case 4:
                        r->ui->keyDown(Key::Glob);
                        r->ui->layerDown(x);
                        r->ui->layerUp(x);
                        r->ui->keyUp(Key::Glob);
                        break;
                    case 5:
                    case 6:
                        r->key(Key::SongK);
                        ++undone;
                        break;
                    default:
                        r->ui->keyDown(Key::Shift);
                        r->key(Key::SongK);
                        r->ui->keyUp(Key::Shift);
                        break;
                }
                for (int k = 0; k < 3; ++k) {
                    r->sv.now += 300;
                    r->ui->tick();
                }
            }
            if (i % 5 == 0) {
                cc(a, 89, 0);
                differ += memcmp(a.pj, b.pj, sizeof(Project)) != 0;
            }
        }
        ok(undone > 200 && !differ,
           "with it at rest the two songs are the same: " + std::to_string(differ) + " differ");
    }
    {
        Rig r;
        hold(r);
        r.ui->keyDown(Key::Info);
        r.key(Key::StepK);
        r.ui->keyUp(Key::Info);
        ok(!r.ui->tempHeld() && has(r.toast(), "NOW MOVE"), "HARMONY + TEMP asks for a controller");
        cc(r, 11, 5);
        ok(has(r.toast(), "CC 11 TURNS MORPH") && r.sv.controllers == "11 1 T 0 0 0\n", "learned: " + r.toast());
        cc(r, 11, 127);
        ok(!memcmp(&r.away, r.pj, sizeof(Project)), "CC 11 is the pedal");
        cc(r, 11, 0);
        app::makeSound(r.pj->sounds[0], core::unit::Metal, engines::paramsOf);
        r.key(viewOf(Place::Excite).key);
        r.ui->keyDown(Key::StepK);
        for (int e = 0; e < 8; ++e) r.ui->turn(e, 5);
        r.ui->keyUp(Key::StepK);
        app::makeSound(r.pj->sounds[0], core::unit::Drum, engines::paramsOf);
        const Project drum = *r.pj;
        cc(r, 11, 127);
        ok(!memcmp(&drum, r.pj, sizeof(Project)), "METAL's turns mean nothing to DRUM");
        cc(r, 11, 0);
    }
}

// app/PhraseChords.h: three bars gives the Ground a MIDI file's chords, scrolling never does.
static void testPhraseChords() {
    Rig r;
    r.sv.bank = &HostServices::chordPhrase();
    Progression& pg = r.pj->grounds[r.tp.pat].prog;
    pg.wander = 20;
    pg.stack = 1;
    pg.advance = ADV_WORLD;
    const Progression was = pg;
    r.key(Key::Sub);
    r.key(Key::Ok);
    ok(!memcmp(&pg, &was, sizeof pg), "a lane with no phrase: three bars leaves the chords");
    if (r.ui->mode() != Mode::Step) r.key(Key::Sub);
    r.toPhrase();
    ok(phraseAt(*r.pj, r.ui->lane().phrase) && !memcmp(&pg, &was, sizeof pg),
       "the phrase is on the lane, the Ground keeps its chords");
    r.key(Key::Ok);
    ok(pg.length == 4 && pg.rate == 2 && pg.slots[1].degree == 3 && pg.slots[1].flags == kSlotBorrow &&
           pg.slots[3].degree == 6 && pg.advance == ADV_BAR,
       "three bars: the file's four chords, two bars each");
    ok(pg.wander == 20 && pg.stack == 1 && has(r.toast(), "CHORDS FROM NIGHT BUS"),
       "WANDER and STACK stay the player's: " + r.toast());
    r.key(Key::SongK);
    ok(!memcmp(&pg, &was, sizeof pg), "UNDO brings the old chords back");
}

// With REC on: stopped, they write step after step; playing, where they fall; a picked hit takes the note.
static void testNoteKeys() {
    Rig r;
    int li = 0;
    while (li < kLanes && r.pj->sounds[li].engine == core::unit::Sampler) ++li;
    ok(li < kLanes, "a synth lane to play");
    r.ui->keyDown(Key::Shift);
    r.tap(li);
    r.ui->keyUp(Key::Shift);
    Ground& g = r.pj->grounds[r.tp.pat];
    LaneHead& h = g.lanes[li];
    h.pitch = (uint8_t)Follow::Key;
    h.base = 0;
    setSource(h, SRC_STEPS);
    r.pj->key = 0;
    r.pj->scale = kScaleMajor;
    // as the position its lane counts: app/Spelling.h
    const auto notch = [&](int i) { return stepNotch(*r.pj, g, li, stepAt(g, li, i)); };
    const auto rest = [&](int i) {
        setStepOn(stepAt(g, li, i), false);
        setStepNotch(*r.pj, g, li, i, 0);
    };
    for (int i = 0; i < h.len; ++i) rest(i);
    r.noteKeys();
    r.ui->ps.cursor = 0;
    const Ground none = g;
    r.tap(2);
    ok(!memcmp(&none, &g, sizeof none), "stopped, REC off and no hit picked: a key only plays");
    r.key(Key::Rec);
    r.tap(2);
    ok(stepOn(stepAt(g, li, 0)) && notch(0) == 2 && r.ui->ps.cursor == 0,
       "stopped with REC on: lane key 3 writes degree III at the cursor, which stays on it");
    r.noteKeys();
    r.step(1);
    r.turn(5, -1);
    ok(stepAt(g, li, 0).vel != 100 && !stepOn(stepAt(g, li, 1)),
       "picked, the knobs are that note's, and no other step is touched");
    r.tap(3);
    ok(notch(0) == 3 && !stepOn(stepAt(g, li, 1)), "and a key gives it another note, REC or not");
    r.tap(2);
    r.key(Key::Osc2);
    r.tap(4);
    ok(notch(0) == 2 && notch(1) == 4 && r.ui->ps.cursor == 1, "the next key writes on the next step");
    r.key(Key::Ok);
    r.tap(5);
    ok(notch(1) == 5 && stepOn(stepAt(g, li, 1)) && !stepOn(stepAt(g, li, 2)),
       "OK takes the last note off, and the next key writes there");
    r.pickStep(1);
    r.tap(6);
    ok(notch(1) == 6 && r.ui->ps.cursor == 1 && r.ui->stepMode().picked(), "a step picked: a key gives it its note");
    r.key(Key::Osc2);
    rest(1);
    stepAt(g, li, 4).gate = 120;   // what a note taken off left
    r.ui->ps.cursor = 4;   // a held key's note is the knobs' and the arrows'
    r.ui->layerDown(4);
    ok(r.ui->ps.cursor == 4, "held, the cursor stays on the note it wrote");
    for (int i = 0; i < 5; ++i) r.key(Key::Right);
    ok(gateLen(stepAt(g, li, 4).gate) == 6 * kGatePerStep, "each right arrow makes it a step longer");
    r.key(Key::Left);
    r.ui->layerUp(4);
    ok(gateLen(stepAt(g, li, 4).gate) == 5 * kGatePerStep && r.ui->ps.cursor == 4,
       "left, a step shorter; let go, the cursor stays on it");
    r.ui->layerDown(1);
    r.ui->layerDown(2);
    r.ui->layerUp(1);
    r.ui->layerUp(2);
    ok(notch(9) == 1 && notch(10) == 2 && r.ui->ps.cursor == 10,
       "past the long note's end, keys that overlap write a step each");
    r.key(Key::Osc2);
    r.key(Key::Rec);
    for (int i = 4; i < 11; ++i) rest(i);
    r.step(0);
    r.ui->ps.cursor = 0;
    ok(r.label(4) == "NOTE" && has(r.val(4), "III"), "NOTE shows the degree: " + r.val(4));
    r.ui->ps.cursor = 1;
    r.noteKeys();
    r.step(1);
    r.tap(PlayKeys::kUp);
    r.tap(2);
    r.tap(PlayKeys::kDown);
    ok(notch(1) == 9 && has(r.val(4), "III +1"),
       "lane key 3 with the keys an octave up: degree III an octave up: " + r.val(4));
    h.pitch = (uint8_t)Follow::Chord;   // (the note stays E an octave up, named by the new lens)
    ok(has(r.val(4), "3RD +1"),
       "on a CHORD lane NOTE is a chord tone (the same E: the chord's third, an octave up): " + r.val(4));
    const int other = (li + 1) % kLanes;
    r.laneOn(other);
    ok(r.ui->sel() == other && r.ui->mode() == Mode::Notes,
       "the page's key held and a lane key: that lane, on the same page");
    r.laneOn(li);
    h.pitch = (uint8_t)Follow::Free;
    r.ui->ps.stepPage = 0;
    const bool was = stepOn(stepAt(g, li, 3));
    const int had = notch(3);
    r.step(0);
    r.tap(3);
    ok(stepOn(stepAt(g, li, 3)) != was && notch(3) == had, "STEPS: lane key 4 toggles step 4, and writes no note");
    r.noteKeys();
    h.pitch = (uint8_t)Follow::Key;
    for (int i = 0; i < h.len; ++i) setStepOn(stepAt(g, li, i), false);
    r.key(Key::Play);
    r.run(300);
    r.ui->keyDown(Key::Rec);
    r.tap(4);
    r.run(2);
    r.ui->keyUp(Key::Rec);
    r.ui->tick();
    int on = 0, note = -1;
    for (int i = 0; i < h.len; ++i)
        if (stepOn(stepAt(g, li, i))) {
            ++on;
            note = notch(i);
        }
    ok(on == 1 && note == 4,
       "playing with REC: the note is written where it fell (" + std::to_string(on) + " steps, note " +
           std::to_string(note) + ")");
    for (int i = 0; i < h.len; ++i) {
        setStepOn(stepAt(g, li, i), false);
        stepAt(g, li, i).gate = 120;
    }
    h.gate = 20;
    const int step = (int)(44100 * 60.0 / r.pj->bpm / 4 / 32);   // blocks
    const auto held = [&](int key, int blocks) {   // the length of the note REC writes for a key held that long
        r.ui->keyDown(Key::Rec);
        r.ui->layerDown(key);
        r.run(blocks);
        r.ui->keyUp(Key::Rec);
        r.ui->tick();
        r.ui->layerUp(key);
        r.run(2);
        r.ui->tick();
        for (int i = 0; i < h.len; ++i)
            if (stepOn(stepAt(g, li, i)) && notch(i) == key) return gateLen(stepAt(g, li, i).gate);
        return -1;
    };
    const int longer = held(6, step * 6), tap = held(7, step / 3);
    ok(longer == 6 * kGatePerStep,
       "and it is as long as its key was held, REC let go before it or not: " + std::to_string(longer));
    ok(tap == 20, "a tap has the lane's own length: " + std::to_string(tap));
    const auto fill = [&](int n, uint8_t gate) {
        for (int i = 0; i < h.len; ++i) {
            StepCore& st = stepAt(g, li, i);
            setStepNotch(*r.pj, g, li, i, n);
            setStepOn(st, true);
            st.gate = gate;
        }
    };
    fill(2, gateOf(6 * kGatePerStep));
    ok(held(7, step / 3) == 20, "over a longer note, too");
    std::unique_ptr<Project> before(new Project);
    const auto same = [&] { return memcmp(before->grounds, r.pj->grounds, sizeof before->grounds) == 0; };
    for (const bool home : {false, true}) {
        fill(6, 20);
        *before = *r.pj;
        if (home) r.home();
        const int k = home ? li : 6;
        r.key(Key::Rec);
        r.ui->layerDown(k);
        r.run(step * 3);
        r.ui->tick();
        const bool wrote = !same();
        r.key(Key::SongK);
        r.run(step * 3);
        r.ui->layerUp(k);
        r.run(2);
        r.ui->tick();
        ok(wrote && same(), std::string(home ? "HOME" : "STEP") + ": UNDO while the key is held keeps, after it is up");
        r.key(Key::Rec);
    }
    r.noteKeys();
    fill(2, 20);
    r.ui->keyDown(Key::Rec);
    r.ui->layerDown(6);
    r.run(step * 3);
    r.ui->keyUp(Key::Rec);
    r.key(Key::Stop);
    r.run(step * 5);
    r.ui->layerUp(6);
    r.run(2);
    r.ui->tick();
    int stopped = -1;
    for (int i = 0; i < h.len; ++i)
        if (notch(i) == 6) stopped = gateLen(stepAt(g, li, i).gate);
    ok(abs(stopped - 3 * kGatePerStep) <= 2, "STOP ends the length of a key still held: " + std::to_string(stopped));
}

static void testSongNames() {
    Rig r;
    const auto name = [&](int slot) {
        SlotInfo si;
        return r.sv.slotInfo(slot, si) ? std::string(si.name) : std::string("-");
    };
    snprintf(r.pj->name, sizeof r.pj->name, "WINTER COAT");
    for (int i = 0; i < 3; ++i) {
        r.memory(i);
        r.saves();
    }
    ok(name(0) == "WINTER COAT" && name(1) == "WINTER COAT 2" && name(2) == "WINTER COAT 3",
       "copies are numbered: " + name(0) + ", " + name(1) + ", " + name(2));
    r.memory(2);
    r.saves();
    ok(name(2) == "WINTER COAT 3", "saved again where it is, it keeps its name: " + name(2));
    snprintf(r.pj->name, sizeof r.pj->name, "FIFTEEN LETTERS");
    r.memory(3);
    r.saves();
    r.memory(4);
    r.saves();
    ok(name(3) == "FIFTEEN LETTERS" && name(4) == "FIFTEEN LETTE 2",
       "a long one makes room for its number: " + name(4));
    r.memory(4);
    ok(r.label(0) == "CURSOR" && r.label(1) == "CHARACTER" && !r.cell(0).dis,
       "on the loaded song's row the name can be typed");
    r.turn(0, 14);
    for (int k = 0; k < 80 && r.val(1) != "SPACE"; ++k) r.turn(1, -1);
    ok(std::string(r.pj->name) == "FIFTEEN LETTE",
       "a last character turned to a space leaves the name shorter: '" + std::string(r.pj->name) + "'");
    r.turn(1, 1);
    ok(std::string(r.pj->name) == "FIFTEEN LETTE A",
       "and past the end it grows again: '" + std::string(r.pj->name) + "'");
    r.saves();
    ok(name(4) == "FIFTEEN LETTE A", "saving keeps it: " + name(4));
    r.memory(1);
    const std::string was = r.pj->name;
    ok(r.cell(0).dis && r.cell(1).dis, "another row's name cannot be typed");
    r.turn(1, 3);
    ok(was == r.pj->name && has(r.toast(), "LOAD OR SAVE IT FIRST"), "and it says why: " + r.toast());
}

static void testProjectFile() {
    Rig r;
    r.harmony();
    r.key(Key::Spare);
    ok(r.ui->mode() == Mode::Info && r.label(0) == "KEY" && r.label(4) == "SCALE",
       "HARMONY, a level up: KEY, and SCALE under it");
    r.turn(0, 9);
    r.turn(4, 2);
    ok(r.pj->key == 9 && std::string(kScales[r.pj->scale].name) == "MINOR", "A minor");
    r.turn(0, -9);
    r.turn(1, -2);
    r.key(Key::Spare);
    r.memory();
    ok(r.ui->mode() == Mode::ProjectM && r.label(4) == "ROW", "MEMORY: ROW picks the row");
    toRow(*r.ui, 2);
    ok(r.ui->slot() == 2 && r.val(4) == "3 EMPTY", "+ and - pick card slot 3: " + r.val(4));
    r.key(Key::Ok);
    ok(has(r.toast(), "SLOT 3 IS EMPTY"), "loading an empty slot says so");
    r.shiftKey(Key::Ok);
    ok(!r.sv.card[2].empty() && has(r.toast(), "SAVED: ") && !nameOfFirmware(r.pj->name),
       "SHIFT + OK saves the whole project to slot 3");
    ok(r.ui->loadedSlot() == 2 && r.val(4) == "3", "the slot is no longer empty");
    const int bpm = r.pj->bpm, root = laneEd(*r.pj, 0, 0).root, cut = partEd(*r.pj, 0).pages[PG_FLT1][1];
    r.pj->bpm = 77;
    laneEd(*r.pj, 0, 0).root = 30;
    partEd(*r.pj, 0).pages[PG_FLT1][1] = 5;
    laneEd(*r.pj, 0, 7).smpParam(PG_SMP, 0) = 3;
    r.okLoad();
    ok(r.pj->bpm == bpm && laneEd(*r.pj, 0, 0).root == root && partEd(*r.pj, 0).pages[PG_FLT1][1] == cut &&
           laneEd(*r.pj, 0, 7).sample() != 3,
       "OK loads it back: tempo, lanes, sounds, samples");
    ok(has(r.toast(), " AS SAVED"), "says what was loaded: " + r.toast());
    r.key(Key::SongK);
    ok(r.pj->bpm == 77 && laneEd(*r.pj, 0, 0).root == 30, "UNDO undoes the load");
    r.okLoad();
    // UNDO never touches a file: a save over the slot stays saved
    r.pj->bpm = 99;
    r.saves();
    ok(has(r.toast(), "SAVED: ") && !r.ui->asking(), "over its own earlier save it needs no second press");
    r.undoes();
    {
        SlotInfo si;
        r.sv.slotInfo(2, si);
        ok(si.bpm == 99, "UNDO leaves the saved file");
    }
    {
        Rig n;
        n.memory(2);
        n.saves();
        memset(n.pj->name, 0, sizeof(n.pj->name));
        n.saves();
        SlotInfo si;
        ok(n.sv.slotInfo(2, si) && si.name[0] && si.name[0] != ' ',
           "all its letters taken off, it gets a made-up name");
    }
    {
        const auto older = r.sv.before[2];
        r.pj->bpm = 99;
        r.ui->startedOn({2, false});
        r.memory(2);
        r.saves();
        ok(!older.empty() && r.sv.before[2] == older && has(r.toast(), "SAVED: "),
           "nothing changed: SAVED, and nothing is written");
        r.key(Key::Ok);
        ok(has(r.toast(), "SAVED: "), "three bars straight after a save does nothing");
        ok(r.label(2) == "VERSION" && r.val(2) == "NEWEST", "PROJECTS knows two saves: " + r.val(2));
        r.turn(2, -1);
        ok(r.val(2) == "LAST SAVE" && r.ui->saveBefore() && r.ui->saveBefore()->bpm == bpm,
           "the one before, on the tape");
        r.turn(2, 1);
        ok(r.val(2) == "NEWEST" && !r.ui->saveBefore(), "and back");
        r.turn(2, -1);
        r.turn(4, 1);
        r.turn(4, -1);
        ok(r.val(2) == "NEWEST", "another row and back: the newest again");
        r.turn(2, -1);
        r.sv.now += 1000;
        r.key(Key::Ok);
        ok(r.pj->bpm == bpm && has(r.toast(), "LAST SAVE") && r.ui->edited() && r.ui->loadedSlot() == 2,
           "it opens as a change over the newest: " + r.toast());
        r.undoes();
        ok(r.pj->bpm == 99, "UNDO brings the newest back");
        r.memory(2);
        ok(r.val(2) == "NEWEST", "a load is done with it");
    }
    r.pj->bpm = (uint16_t)bpm;
    r.memory(2);
    r.saves();
    std::vector<uint8_t> bad = r.sv.card[2];
    bad[200] ^= 0xFF;
    r.sv.card[3] = bad;
    r.ui->refreshCard();
    r.key(Key::Right);
    r.pj->bpm = 101;
    r.okLoad();
    ok(r.pj->bpm == 101 && has(r.toast(), "SLOT 4 UNREADABLE"), "a damaged file is refused, the project stays");
    Project* p = new Project;
    makeDefaultProject(*p);
    laneEd(*p, 0, 0).n = 0;
    laneEd(*p, 0, 0).st[0].chord = 200;
    p->bpm = 5;
    partEd(*p, 0).voices = 40;
    sanitize(*p);
    ok(laneEd(*p, 0, 0).n == 1 && laneEd(*p, 0, 0).st[0].chord == kChordCount - 1 && p->bpm == 40 &&
           partEd(*p, 0).voices == cap::kLaneVoices,
       "sanitize clamps a damaged project");
    delete p;
}

static void testSilentKnobs() {
    Rig r;
    struct M {
        Key k;
        int presses;
        const char* name;
        int faces = 0;
    };
    const M modes[] = {{Key::Lane, 0, "PLAY"}, {Key::Sub, 1, "STEPS"}, {Key::Sub, 1, "CHORD", 2},
                       {Key::Mixer, 1, "MIX"}, {Key::Info, 1, "INFO"}, {Key::File, 1, "MEMORY"}};
    std::string silent;
    for (const M& m : modes)
        for (int k = 0; k < 8; ++k) {
            Rig q;
            for (int i = 0; i < m.presses; ++i) q.key(m.k);
            for (int i = 0; i < m.faces; ++i) q.key(Key::Right);
            Cell c = q.cell(k);
            if (c.dis || c.ro) continue;
            auto snap = [&]() {
                std::vector<uint8_t> s((const uint8_t*)q.pj, (const uint8_t*)q.pj + sizeof(Project));
                s.push_back((uint8_t)q.tp.pat);
                s.push_back((uint8_t)q.tp.nextPat);
                s.push_back((uint8_t)q.tp.songIdx);
                s.push_back((uint8_t)q.ui->slot());
                s.push_back((uint8_t)q.ui->autoDegrade());
                return s;
            };
            const auto s0 = snap();
            // there the knob key shows other knobs
            const auto turns = [&](int by) {
                if (q.ui->mode() == Mode::Mixer || q.ui->mode() == Mode::Info || q.ui->mode() == Mode::Play)
                    q.turn(k, by);
                else q.farTurn(k, by);
            };
            turns(1);
            bool changed = snap() != s0;
            if (!changed) {
                turns(-1);
                changed = snap() != s0;
            }
            if (!changed) silent += std::string(m.name) + " " + c.label.c_str() + ", ";
        }
    ok(silent.empty(), "every knob that looks like a setting changes something: " + silent);
    (void)r;
}

static void testReviewFindings() {
    {
        Rig r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto a = r.lane(0);
        a.mute = 0;
        a.eu = 0;
        a.n = 2;
        for (auto s : a.st) {
            s.ov = 1;
            s.gate = 40;
            s.note = 0;
        }
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run(2000);
        std::vector<int> ended;
        bool ok1 = true;
        for (auto& f : r.rec.offs) {
            for (int h : ended)
                if (h == f.handle) ok1 = false;
            ended.push_back(f.handle);
        }
        ok(ok1 && r.rec.offs.size() + 2 >= r.rec.ons.size(),
           "overlapping notes of one pitch: each end releases its own note, once");
    }
    {
        Rig r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) {
                l.mute = 0;
                l.eu = 0;
                l.n = 1;
                l.st[0].ov = 1;
                l.st[0].chord = 10;
                l.st[0].gate = 127;
            }
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run(6000);
        r.tp.playing = 0;
        r.run(4000);
        ok(r.rec.ons.size() == r.rec.offs.size() && r.seq->pending() == 0,
           "10 lanes of 5-note chords at gate 127: every note ends (" + std::to_string(r.rec.ons.size()) + " on, " +
               std::to_string(r.rec.offs.size()) + " off)");
    }
    {
        Rig r;
        r.key(Key::Play);
        r.run(10);
        r.key(Key::Play);
        r.key(Key::Play);
        r.run(10);
        ok(r.tp.playing && r.tp.gstep >= 0, "STOP + PLAY between blocks: still playing, from the top");
    }
    {
        Rig r;
        partEd(*r.pj, 7).voices = 8;
        r.tap(7);
        r.key(Key::PartK);
        r.farTurn(3, 1);
        ok(partEd(*r.pj, 7).type == PT_CATHODE && partEd(*r.pj, 7).voices == 5,
           "sampler with 8 voices made a synth: 5 voices");
        r.key(Key::SongK);
        ok(partEd(*r.pj, 7).type == PT_SAMPLER && partEd(*r.pj, 7).voices == 8, "undo: a sampler with 8 again");
    }
    {
        Rig r;
        r.tap(6);
        r.key(Key::PartK);
        r.farTurn(3, -1);
        ok(r.toast() == "LANE 7 NOW SAMPLER", "the full toast: " + r.toast());
    }
    {
        Rig r;
        r.sv.level = 1;
        r.ui->tick();
        ok(has(r.toast(), "CPU: "), "the governor climbing says what it gave up: " + r.toast());
        r.sv.level = 0;
        r.ui->tick();
        ok(has(r.toast(), "RESTORED: "), "and what it took back");
    }
    {
        Rig r;
        r.step();
        r.lockStep(1, Key::Mixer);
        ok(r.ui->lockOpen(), "lock open");
        r.tp.pat = 1;
        ok(!r.ui->lockOpen(), "after a pattern switch the lock is closed at once (before tick)");
    }
    {
        Project* p = new Project;
        makeDefaultProject(*p);
        Ground& g0 = p->grounds[0];
        clearLocks(g0, 0);
        g0.locks[g0.nLocks++] = {0, 9, 0, 10};
        g0.locks[g0.nLocks++] = {0, 9, 0, 20};
        std::sort(g0.locks, g0.locks + g0.nLocks,
                  [](const StepLock& a, const StepLock& b) { return a.pos != b.pos ? a.pos < b.pos : a.key < b.key; });
        sanitize(*p);
        auto s = laneEd(*p, 0, 0).st[0];
        ok(s.nLocks == 1, "sanitize: no duplicate locks");
        delete p;
    }
}

// `names` become "Kick/<name>.wav", sorted, after the built-ins
static void fakeCard(SampleLib& lib, std::vector<int16_t>& store, std::vector<std::string>& paths,
                     std::vector<std::string> names) {
    lib = SampleLib();
    buildFactorySamples(lib, store.data(), store.size());
    std::sort(names.begin(), names.end());
    paths.clear();
    paths.reserve(names.size());
    const int cat = lib.addCategory("KICK");
    for (const std::string& n : names) {
        paths.push_back("Kick/" + n + ".wav");
        SampleItem& it = lib.items[lib.count++];
        memset(&it, 0, sizeof(it));
        snprintf(it.name, sizeof(it.name), "%s", n.c_str());
        it.cat = (uint8_t)cat;
        it.path = paths.back().c_str();
    }
}

static void testSamplePaths() {
    static SampleLib a, b, c;
    std::vector<int16_t> sa(kFactoryFrames), sb(kFactoryFrames), sc(kFactoryFrames);
    std::vector<std::string> pa, pb, pc;
    fakeCard(a, sa, pa, {"Bravo", "Delta"});
    fakeCard(b, sb, pb, {"Alpha", "Bravo", "Charlie", "Delta"});
    fakeCard(c, sc, pc, {"Alpha", "Delta"});
    const int bravoA = a.find("Kick/Bravo.wav"), deltaA = a.find("Kick/Delta.wav");
    ok(bravoA == 12 && deltaA == 13 && a.find("@Kick 808") == 0 && a.find("Kick/None.wav") < 0,
       "sample keys: card paths and built-in names");
    Project* pj = new Project;
    makeDefaultProject(*pj);
    laneEd(*pj, 0, 7).smp[0][0] = (int16_t)bravoA;
    laneEd(*pj, 3, 8).st[5].setLock(lockKey(PG_SMP, 0), (int16_t)deltaA);
    MemSink sink;
    ok(writeProject(*pj, sink, &a), "saved with the sample paths");
    {
        Project* out = new Project;
        Project* scratch = new Project;
        int missing = -1;
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out, &a, &missing) && missing == 0 && laneEd(*out, 0, 7).smp[0][0] == bravoA,
           "same card: same samples");
        delete out;
        delete scratch;
    }
    {
        Project* out = new Project;
        Project* scratch = new Project;
        int missing = -1;
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out, &b, &missing) && missing == 0, "a card with more samples: nothing missing");
        ok(laneEd(*out, 0, 7).smp[0][0] == b.find("Kick/Bravo.wav") &&
               laneEd(*out, 3, 8).st[5].lockValue(lockKey(PG_SMP, 0), -1) == b.find("Kick/Delta.wav"),
           "lane sample and sample lock follow their files (" + std::to_string(laneEd(*out, 0, 7).smp[0][0]) + "/" +
               std::to_string(laneEd(*out, 3, 8).st[5].lockValue(lockKey(PG_SMP, 0), -1)) + " Bravo " +
               std::to_string(bravoA) + " -> " + std::to_string(b.find("Kick/Bravo.wav")) + ")");
        ok(laneEd(*out, 0, 8).smp[0][0] == laneEd(*pj, 0, 8).smp[0][0], "built-in samples keep their numbers");
        delete out;
        delete scratch;
    }
    {
        Project* out = new Project;
        Project* scratch = new Project;
        int missing = -1;
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out, &c, &missing) && missing == 1 && laneEd(*out, 0, 7).smp[0][0] == 0,
           "a removed sample: 1 missing, its lane plays sample 0");
        delete out;
        delete scratch;
    }
    {
        std::vector<uint8_t> bad = sink.bytes;
        bad[bad.size() - 3] ^= 0x20;
        Project* out = new Project;
        Project* scratch = new Project;
        int missing = 0;
        MemSource src(bad);
        ok(!readProject(src, *scratch, *out, &a, &missing), "a damaged sample table fails the CRC");
        static std::vector<std::string> room;
        c.pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
        room.reserve(4);
        const int listed = c.count;
        MemSource again(bad), good(sink.bytes);
        ok(!readProject(again, *scratch, *out, &c, &missing) && c.count == listed,
           "a damaged file adds nothing to the samples listed");
        const auto lacks = [](const std::vector<uint8_t>& file, const SampleLib& lib) {
            MemSource s(file);
            return (int)songTells(s, lib).missing;
        };
        ok(lacks(sink.bytes, c) == 1 && lacks(sink.bytes, a) == 0 && c.count == listed,
           "a song says what it misses before it is loaded, and lists nothing");
        for (size_t cut = 0; cut < sink.bytes.size(); cut += 97)
            if (const int n = lacks({sink.bytes.begin(), sink.bytes.begin() + (long)cut}, c); n < 0 || n > 1)
                ok(false, "a cut file misses " + std::to_string(n));
        ok(readProject(good, *scratch, *out, &c, &missing) && missing == 1 && c.count == listed + 1 &&
               laneEd(*out, 0, 7).smp[0][0] == listed && !strcmp(c.items[listed].path, "Kick/Bravo.wav"),
           "a removed sample is listed by its path, and its lane keeps it");
        ok(lacks(sink.bytes, c) == 1, "listed as missing, it is missing still");
        delete out;
        delete scratch;
    }
    // its row on PROJECTS says what the song itself would
    for (int i = kDemoRow; i < 0; ++i) {
        static Project pj;
        makeFactoryProject(i - kDemoRow, pj);
        pj.key = (uint8_t)(i & 7);
        std::vector<uint8_t> file(256 * 1024);
        file.resize(encodeProject(pj, file.data(), (uint32_t)file.size(), engines::paramsOf, &a));
        MemSource src(file);
        const SongTold t = songTells(src, a);
        uint16_t lanes = 0;
        std::set<int> ridden;
        for (const Ground& g : pj.grounds)
            for (int l = 0; l < cap::kLanes; ++l) {
                if (lanePlaysOn(pj, g, l)) lanes |= (uint16_t)(1u << l);
                if (g.lanes[l].over && pj.sounds[l].engine != core::kNoUnit)
                    ridden.insert(g.worlds[g.lanes[l].world].type);
            }
        ridden.erase(core::kNoUnit);
        ok(t.known && t.lanes == lanes && t.key == pj.key && t.scale == pj.scale &&
               t.worlds == std::min(ridden.size(), (size_t)cap::kWorldSlots) &&
               (t.worlds ? ridden.count(t.world) == 1 : t.world == core::kNoUnit),
           std::string("a file tells its lanes, key and Worlds: ") + factoryProjectName(i - kDemoRow));
    }
    {
        Rig r;
        r.sv.lib = &a;
        laneEd(*r.pj, 0, 7).smp[0][0] = (int16_t)bravoA;
        r.memory();
        r.shiftKey(Key::Ok);
        r.sv.lib = &c;
        r.sv.now += 1000;
        r.key(Key::Ok);
        ok(has(r.toast(), "SAMPLES MISSING: 1"), "loading on a card without the sample says so: " + r.toast());
        r.memory();
        const int row = r.ui->slot();
        SlotInfo si;
        r.ui->turn(4, -1);
        r.ui->turn(4, 1);
        r.ui->tick();
        ok(r.ui->slot() == row && r.ui->slotInfo(row, si) && !si.told.missing, "a row passed over is not looked into");
        r.sv.now += 1000;
        r.ui->tick();
        ok(r.ui->slotInfo(row, si) && si.told.missing == 1, "its row says so before a load");
        r.sv.lib = &a;
        r.ui->samplesChanged();
        r.ui->tick();
        ok(r.ui->slotInfo(row, si) && !si.told.missing, "the sample back in the list: nothing is missing");
    }
    // app/SampleCache.h
    {
        static SampleLib l;
        std::vector<int16_t> st(kFactoryFrames), cache(1000);
        std::vector<std::string> ps;
        fakeCard(l, st, ps, {"A", "B", "C"});
        const int i0 = l.find("Kick/A.wav"), i1 = l.find("Kick/B.wav"), i2 = l.find("Kick/C.wav");
        size_t used = 0;
        for (int i : {i0, i1, i2}) {
            for (int k = 0; k < 100; ++k) cache[used + k] = (int16_t)(i * 1000 + k);
            l.items[i].data = &cache[used];
            l.items[i].length = 100;
            used += 100;
        }
        SampleSet keep;
        keep[i0] = keep[i2] = true;
        static SampleCache room;
        ok(room.makeHole(l, cache.data(), used, 300, keep, 101) == SampleCache::kNone && l.items[i1].data != nullptr,
           "no gap of 101 between the kept ones: nothing is dropped");
        ok(room.makeHole(l, cache.data(), used, 401, keep, 101) == 300 && l.items[i1].data != nullptr,
           "the free memory above is a gap too");
        ok(room.makeHole(l, cache.data(), used, 300, keep, 60) == 100 && l.items[i1].data == nullptr &&
               l.items[i0].data == &cache[0] && l.items[i2].data == &cache[200],
           "a hole: the unused sample is dropped, the kept ones do not move");
        l.items[i1].data = &cache[100];
        room.lift(l, cache.data(), used, keep);
        ok(!l.items[i0].data && !l.items[i1].data && !l.items[i2].data, "lifted: no hit can start on any of them");
        const size_t now = room.pack(l, cache.data());
        ok(now == 200 && l.items[i1].data == nullptr && l.items[i0].data == &cache[0] &&
               l.items[i2].data == &cache[100] && l.items[i2].data[0] == i2 * 1000 &&
               l.items[i2].data[99] == i2 * 1000 + 99,
           "packed: the unused sample is dropped, the last one moves down intact");
        ok(l.items[0].data != nullptr, "the built-in samples are not in the cache and stay");
    }
    delete pj;
}

// Which lane a note plays, what a lane sends, and the MIDI view
static void testMidiMap() {
    Project* pj = new Project;
    makeDefaultProject(*pj);
    ok(pj->sounds[0].midiCh == 1 && pj->sounds[6].midiCh == 7 && pj->sounds[7].midiCh == 10 &&
           pj->sounds[9].midiCh == 10,
       "default: lanes 1-7 on 1-7, 8-10 share 10");
    ok(lanesOnChannel(*pj, 10) == 3 && lanesOnChannel(*pj, 1) == 1 && lanesOnChannel(*pj, 11) == 0,
       "lanes per channel");
    MidiRoute r;
    const bool smp0 = isSampler(*pj, laneEd(*pj, 0, 0).part);
    ok(routeIn(*pj, 0, 1, 64, r) && r.lane == 0 && r.pitch == (smp0 ? 4 : 64), "channel 1 note 64: lane 1");
    ok(routeIn(*pj, 0, 10, 38, r) && r.lane == 8, "channel 10 note 38: lane 9");
    ok(r.pitch == (r.sampler ? 0 : laneEd(*pj, 0, 8).root), "a trigger note plays the lane's own sound");
    ok(!routeIn(*pj, 0, 10, 40, r), "channel 10 note 40: no lane");
    ok(!routeIn(*pj, 0, 11, 60, r), "channel 11: no lane");
    ok(noteOut(*pj, 8, 5, true) == 38 && noteOut(*pj, 8, 70, false) == 38,
       "a lane on a shared channel sends its trigger note");
    ok(noteOut(*pj, 0, 67, false) == 67, "a synth lane alone sends its pitch");
    ok(noteOut(*pj, 0, 7, true) == 67 && noteOut(*pj, 0, 100, true) == 127,
       "a sampler lane alone sends base + offset, clamped");
    {
        std::unique_ptr<Project> q(new Project(*pj));
        const auto put = [&](int l, Role role, core::UnitId engine) {
            q->sounds[l].role = (uint8_t)role;
            q->sounds[l].engine = engine;
        };
        const auto outs = [&] {
            return std::to_string(channelOut(*q, 7)) + " " + std::to_string(channelOut(*q, 8)) + " " +
                std::to_string(channelOut(*q, 9));
        };
        put(7, Role::Kick, core::unit::Drum);
        put(8, Role::Lead, core::unit::Prism);
        put(9, Role::Tom, core::unit::Sampler);
        ok(outs() == "10 9 10" && noteOut(*q, 8, 70, false) == 70, "a lead on lane 9 sends its notes on 9: " + outs());
        ok(noteOut(*q, 7, 70, false) == 36 && noteOut(*q, 9, 5, true) == 42,
           "a synth kick and a sampled tom still send their trigger notes");
        put(8, Role::None, core::unit::Prism);
        ok(channelOut(*q, 8) == 9, "a synth with no role is a tune");
        put(7, Role::Bass, core::unit::Sampler);
        put(9, Role::Pad, core::unit::Fm);
        ok(outs() == "8 9 11" && noteOut(*q, 7, -5, true) == 55, "three tunes, three channels: " + outs());
        q->sounds[2].midiCh = 8;
        ok(outs() == "9 11 12", "a channel another lane is on is not free: " + outs());
        q->sounds[8].midiCh = 3;
        q->sounds[3].midiCh = 3;
        ok(channelOut(*q, 8) == 3 && noteOut(*q, 8, 70, false) == 38 && channelOut(*q, 3) == 3,
           "a shared channel somebody chose is left as it is");
        q->sounds[8].midiCh = 0;
        ok(channelOut(*q, 8) == 0, "and so is OFF");
    }
    pj->sounds[9].midiCh = 0;
    pj->sounds[8].midiCh = 11;
    ok(lanesOnChannel(*pj, 10) == 1 && routeIn(*pj, 0, 10, 50, r) && r.lane == 7,
       "lane 8 alone on 10 hears every note");
    ok(!routeIn(*pj, 0, 0, 50, r) && !routeIn(*pj, 0, 17, 50, r), "channel 0 / 17 route nowhere");
    {
        MemSink sink;
        ok(writeProject(*pj, sink), "write");
        Project* out = new Project;
        Project* scratch = new Project;
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out) && out->sounds[8].midiCh == 11 && out->sounds[9].midiCh == 0,
           "the lane channels are saved");
        delete out;
        delete scratch;
    }
    delete pj;

    {   // a cable's knob is the device's own: UNDO says so, and what it would take back instead
        Rig c;
        c.home();
        c.turn(7, 3);   // LEVEL 1: the song's last change
        c.rests();
        const Project turned = *c.pj;
        c.info();
        c.key(Key::SongK);
        ok(has(c.toast(), "UNDONE") && memcmp(&turned, c.pj, sizeof turned),
           "CABLES, nothing of its own turned: UNDO takes back the song's last change, as on any page: " + c.toast());
        c.shiftKey(Key::SongK);
        ok(!memcmp(&turned, c.pj, sizeof turned), "and REDO has it again");
        const int clock = c.tp.wires.get(Wire::ClockIn);
        c.turn(0, 1);
        c.sv.now += 3000;
        c.ui->tick();
        c.key(Key::SongK);
        ok(has(c.toast(), "UNDONE: CLOCK IN") && !memcmp(&turned, c.pj, sizeof turned) &&
               c.tp.wires.get(Wire::ClockIn) == clock,
           "UNDO after CLOCK IN's turn takes it back, and leaves the song alone: " + c.toast());
        c.sv.now += 500;
        c.key(Key::SongK);
        ok(has(c.toast(), "UNDONE") && memcmp(&turned, c.pj, sizeof turned) && c.tp.wires.get(Wire::ClockIn) == clock,
           "the next press is the song's undo: " + c.toast());
    }
    Rig r2;
    r2.info();
    ok(r2.ui->projSub() == 1 && r2.ui->onCables(), "nine dots and INFO: CABLES");
    r2.key(Key::Right);
    ok(r2.ui->onWires() && !r2.ui->onCables(), "the arrow: LANES");
    ok(r2.labels(0) == "SENDS TO,PLAYS,AS NOTE,PATCH", "a lane's knobs: " + r2.labels(0));
    ok(r2.labels(4) == "HEARS,BASE NOTE,VOICES 1,PRIO 1" || r2.labels(4) == "HEARS,TRIG NOTE,VOICES 1,PRIO 1",
       "and below: " + r2.labels(4));
    ok(r2.val(4) == "CH 1" && r2.val(0) == "SAME, CH 1" && r2.val(2) == "AS PLAYED" && r2.val(1) == "HERE + OUT" &&
           r2.val(3) == "LEAVE",
       "lane 1: " + r2.val(4) + ", " + r2.val(0) + ", " + r2.val(1));
    for (int i = 0; i < 8; ++i) r2.key(Key::Down);
    ok(r2.ui->sel() == 8 && r2.label(5) == "TRIG NOTE" && r2.val(5) == "38 D2", "lane 9: " + r2.val(5));
    r2.pj->sounds[8].role = (uint8_t)Role::Lead;
    ok(r2.val(0) == "SAME, CH 9", "a lead there: the channel its notes go out on: " + r2.val(0));
    r2.pj->sounds[8].role = (uint8_t)Role::Snare;
    r2.turn(5, 2);
    ok(r2.pj->sounds[8].midiNote == 40, "the knob sets the trigger note");
    r2.turn(4, -10);
    ok(r2.pj->sounds[8].midiCh == 0 && r2.val(4) == "OFF" && r2.cell(5).dis,
       "HEARS down to OFF; the note is then unused");
    r2.turn(4, 30);
    ok(r2.pj->sounds[8].midiCh == 16, "HEARS stops at 16");
    r2.turn(0, 3);
    r2.turn(2, 200);
    r2.turn(3, 12);
    r2.turn(1, 9);
    ok(r2.val(0) == "CH 16" && r2.pj->sounds[8].out.note == 128 && r2.val(1) == "HERE ONLY" &&
           r2.pj->sounds[8].out.patch == 12,
       "each stops at its end: " + r2.val(0) + ", " + r2.val(2) + ", " + r2.val(1) + ", " + r2.val(3));
    ok(r2.cell(0).dis && r2.cell(2).dis && r2.cell(3).dis,
       "HERE ONLY: nothing goes out, and the knobs of what goes out say so");
    r2.key(Key::SongK);
    r2.key(Key::SongK);
    r2.key(Key::SongK);
    r2.key(Key::SongK);
    ok(!r2.pj->sounds[8].out.ch && !r2.pj->sounds[8].out.note && !r2.pj->sounds[8].out.plays &&
           !r2.pj->sounds[8].out.patch,
       "UNDO, a knob at a time");
    r2.ui->layerDown(3);
    r2.ui->layerUp(3);
    ok(r2.ui->sel() == 3 && r2.val(4) == "CH 4", "a lane key picks the lane here too");
    r2.key(Key::Up);
    ok(r2.ui->sel() == 2, "UP: the lane before");
    r2.key(Key::Info);
    ok(r2.ui->onChords(), "INFO alone from there: HARMONY");
    r2.home();
    r2.shiftKey(Key::File);
    r2.shiftKey(Key::File);
    ok(r2.ui->mode() == Mode::Play, "nine dots and the top right F twice goes home");
}

// UI state that pointed past the model after the model changed under it
static void testSettle() {
    {
        Rig r;
        r.tap(7);
        ok(isSampler(*r.pj, r.ui->part()), "lane 8 plays a sampler part");
        r.key(Key::PartK);
        r.turn(1, 30);
        ok(r.ui->browseCat() > 0, "a sample category picked");
        r.tap(0);
        ok(!isSampler(*r.pj, r.ui->part()) && r.ui->browseCat() == 0 && !r.val(1).empty(),
           "a synth lane: the preset categories, from the first");
        ok(r.ui->browseIdx() == 0, "and the list from the top");
    }
    {
        Rig r;
        r.tap(0);
        r.page(enginePage("FILTER"));
        r.tap(7);
        ok(r.ui->page() == PG_SFLT, "FILTER on a synth lane, then a sampler lane: its FILTER page");
        r.key(Key::Flt1);
        r.tap(0);
        ok(r.ui->page() == enginePage("OSC"), "SAMPLE on a sampler lane, then a synth lane: OSC");
    }
    {
        Rig r;
        r.ln().n = 16;
        r.key(Key::Copy);
        r.ln().n = 24;
        r.step();
        r.pickStep(23);
        ok(r.ui->cursor() == 23, "cursor on step 24");
        r.home();
        r.key(Key::Paste);
        r.step();
        r.cell(0);
        ok(r.ln().n == 16 && r.ui->cursor() < 16 && r.ui->stepPage() <= 1,
           "pasted 16 steps: cursor " + std::to_string(r.ui->cursor()));
    }
    {
        Rig r;
        r.step();
        r.ln().n = 16;
        r.ui->layerDown(7);
        r.ln().n = 4;
        r.sv.now += 450;
        r.ui->tick();
        r.ui->layerUp(7);
        ok(!r.ui->lockOpen(), "held step 8 on a lane now 4 long: no lock");
    }
    {
        Rig r;
        r.step();
        auto L = r.ln();
        r.lockStep(4, viewOf(Place::Body).key);
        ok(r.ui->lockOpen() && r.ui->lockIdx() == 4, "lock on step 5");
        r.page(enginePage("FILTER"));
        r.ui->layerDown(6);
        r.sv.now += 400;
        r.ui->tick();
        r.turn(0, 3);
        r.ui->layerUp(6);
        ok(L.st[6].hasLock(engines::prism::CUTOFF) && !L.st[4].hasLock(engines::prism::CUTOFF),
           "hold step 7 + turn: step 7's lock, not step 5's");
        ok(r.ui->lockOpen() && r.ui->lockIdx() == 6, "the lock stays on step 7");
        r.step();
        int noteKnob = -1;
        for (int i = 0; i < 8; ++i)
            if (r.label(i) == "NOTE") noteKnob = i;
        if (noteKnob >= 0) {
            const int before5 = L.st[5].note, before6 = L.st[6].note;
            r.ui->layerDown(5);
            r.turn(noteKnob, 2);
            r.ui->layerUp(5);
            ok(L.st[5].note != before5 && L.st[6].note == before6,
               "back in STEP: hold step 6 + turn NOTE edits step 6");
        } else ok(false, "a held step has a NOTE knob: " + r.labels(0) + " / " + r.labels(4));
    }
}

static void testFx() {
    for (int v = 0; v < FX_SENDS; ++v) {
        for (int i = 0; i < kFxParams; ++i) {
            const FxParamDef& d = fxDef(v, i);
            const int def = fxDefault(v, i);
            Text t;
            formatFx(t, d, def);
            ok(def >= 0 && def <= fxMax(d) && !t.empty(),
               std::string("default ") + fxViewName(v) + " " + d.name + " = " + t.c_str());
            if (!d.list)
                ok(fabs(fxReal(d, def) - d.defReal) <= (d.exp ? d.defReal * 0.06 : (d.b - d.a) / 127.0 * 0.6 + 1e-9),
                   std::string("the default is the stored default: ") + fxViewName(v) + " " + d.name);
            ok(fxReal(d, 0) == (d.list ? 0 : d.a) || d.list, "the low end");
        }
    }
    ok(fabs(fxReal(fxDef(FX_DELAY, 1), 127) - 1000.0) < 1e-6 && fabs(fxReal(fxDef(FX_COMP, 1), 0) + 60.0) < 1e-9,
       "the ends of the ranges are the real limits");
    ok(fabs(delayMs(3, 0, 120) - 250.0) < 1e-9 && fabs(delayMs(1, 0, 120) - 500.0) < 1e-9 &&
           fabs(delayMs(2, 0, 120) - 375.0) < 1e-9,
       "tempo-synced delay times");
    ok(delayMs(0, 127, 120) > 999.0 && delayMs(0, 0, 120) < 21.0, "FREE: the TIME knob");
    ok(compRatio(8) == 100 && compRatio(3) == 4, "compressor ratios");
    {
        Text t0, t1, t2, t3;
        formatFx(t0, fxDef(FX_COMP, 1), 0);
        formatFx(t1, fxDef(FX_COMP, 1), fxDefault(FX_COMP, 1));
        formatFx(t2, fxDef(FX_AMP, 2), fxDefault(FX_AMP, 2));
        formatFx(t3, fxDef(FX_AMP, 4), 127);
        ok(t0 == "-60 dB" && t1 == "-18 dB" && t2 == "0.0 dB" && t3 == "12.0 dB",
           std::string("dB formats: ") + t0.c_str() + " " + t1.c_str() + " " + t2.c_str() + " " + t3.c_str());
        Text u0, u1, u2;
        formatFx(u0, fxDef(FX_REVERB, 1), 126);
        formatFx(u1, fxDef(FX_DELAY, 3), 127);
        formatFx(u2, fxDef(FX_COMP, 3), 70);
        ok(u0 == "30 s" && u1 == "12 kHz",
           std::string("units do not round into the next: ") + u0.c_str() + " " + u1.c_str());
        Text fz;
        formatFx(fz, fxDef(FX_REVERB, 1), 127);
        ok(fz == "FREEZE", std::string("REVERB DECAY's top stop reads FREEZE: ") + fz.c_str());
    }
    ok(fabs(delayMs(5, 0, 120) - 125.0) < 1e-9 && fabs(delayMs(6, 0, 120) - 500.0 / 3) < 1e-9 &&
           fabs(delayMs(7, 0, 120) - 250.0 / 3) < 1e-9 && fabs(delayMs(4, 0, 120) - 187.5) < 1e-9,
       "1/16, triplet and dotted 1/16 delay times");

    Project* pj = new Project;
    makeDefaultProject(*pj);
    bool quiet = true;
    for (int p = 0; p < 3; ++p)
        for (int i = 0; i < kSends; ++i) quiet = quiet && sendOf(*pj, p, i) == 0 && pj->fx.send[p][i] == 0;
    ok(quiet && pj->fx.comp[0] == 0 && pj->fx.amp[0][0] == 0 && pj->fx.amp[2][0] == 0,
       "defaults: no sends, comp off, amps off");
    pj->fx.delay[0] = 99;
    pj->fx.reverb[1] = -5;
    pj->fx.amp[1][6] = 200;
    pj->fx.send[0][2] = 4000;
    pj->fx.send[2][3] = 77;
    pj->fx.send[1][1] = 9;
    sanitizeFx(pj->fx);
    ok(pj->fx.delay[0] == 7 && pj->fx.reverb[1] == 0 && pj->fx.amp[1][6] == 3 && pj->fx.send[0][2] == 0 &&
           pj->fx.send[2][3] == 0,
       "sanitize clamps lists and values, the spare send is 0");
    ok(pj->fx.send[1][1] == 0,
       "no send column lives in a project (the two sends are the sound's COLOUR, the chorus is a slot's)");
    pj->fx.slots[0] = pj->fx.slots[1] = SLOT_CHORUS;
    pj->fx.punch[kPunchModel] = 9;
    sanitizeFx(pj->fx);
    ok(pj->fx.slots[0] == SLOT_CHORUS && pj->fx.slots[1] != SLOT_CHORUS &&
           pj->fx.punch[kPunchModel] == kPunchModels - 1,
       "two slots never hold the same effect; PUNCH's MODEL is clamped");
    delete pj;

    {
        Rig r;
        const auto model = [&](int by) {
            r.key(Key::Spare);
            r.turn(0, by);
            r.key(Key::Spare);
        };
        r.mixPage(MixPages::SendA);
        model(1);
        ok(has(r.labels(0), "CROSS") && r.val(2) == "100%",
           "PINGPONG crosses from the first click: " + r.labels(0) + " " + r.val(2));
        for (int i = 0; i < 4; ++i) model(1);
        ok(has(r.labels(0), "INTERVAL") && r.val(2) == "+12", "PITCH climbs an octave: " + r.val(2));
        std::string stops;
        for (int i = 0; i < 7; ++i) {
            r.turn(2, -1);
            stops += r.val(2) + " ";
        }
        ok(stops == "+7 +5 0 -5 -7 -12 -12 " && r.pj->fx.delay[kFxCharacter] == 0,
           "INTERVAL is a stop a click: " + stops);
        r.mixPage(MixPages::SendB);
        model(1);
        model(1);
        ok(!strcmp(fxDef(FX_REVERB, kFxModel).list[r.pj->fx.reverb[kFxModel]], "SPRING") && !has(r.labels(4), "MOD"),
           "SPRING has no MOD: " + r.labels(4));
        r.pj->fx.reverb[2] = 127;
        ok(r.val(5) == "4.0 kHz", "DAMP reads what SPRING plays: " + r.val(5));
        r.turn(5, -1);
        ok(r.pj->fx.reverb[2] == 63, "and is heard from its first click down");
        r.turn(5, 99);
        ok(r.pj->fx.reverb[2] == 64, "SPRING's DAMP ends at 4 kHz");
    }
    {
        Rig r;
        r.pj->fx.slots[0] = SLOT_CHORUS;
        r.ui->keyDown(Key::ModK);
        r.ui->layerDown(2);
        ok(has(r.toast(), "LANE 3 INTO CHORUS"), "a throw says what the lane goes into: " + r.toast());
    }
    {
        Rig r;
        r.ui->keyDown(Key::ModK);
        r.ui->layerDown(2);
        ok(r.sv.thrown[0] == (1u << 2) && r.ui->thrown(0) == (1u << 2) && has(r.toast(), "LANE 3 INTO DELAY"),
           "FX held + lane 3: thrown into A");
        r.ui->layerUp(2);
        ok(r.sv.thrown[0] == 0, "let go: the throw ends");
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        ok(r.sv.thrown[0] == (1u << 2) && has(r.toast(), "THROW STAYS"), "pressed again in the same hold: latched");
        r.ui->keyUp(Key::ModK);
        ok(r.ui->mode() == Mode::Play && r.sv.thrown[0] == (1u << 2) && r.sv.thrown[1] == 0,
           "FX let go after a throw: no page; the latch stays");
        r.ui->keyDown(Key::ModK);
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.ui->keyUp(Key::ModK);
        ok(r.sv.thrown[0] == 0 && has(r.toast(), "THROW OFF"), "a press on a latched lane lets it go");
        r.key(Key::ModK);
        ok(r.ui->mode() == Mode::Fx, "FX tapped alone opens the page");
    }
    {
        Rig r;
        auto ctl = [&](midi::Ctl w, int i, int v) {
            midi::Control c;
            c.what = w;
            c.index = (uint8_t)i;
            c.value = (uint8_t)v;
            r.ui->midiControl(c);
        };
        r.tp.wires.set(Wire::SongChange, 1);
        r.pj->bpm = 99;
        ok(r.sv.saveSlot(4, *r.pj), "slot 5 written");
        r.pj->bpm = 77;
        ctl(midi::Ctl::LoadSlot, 4, 0);
        ok(r.pj->bpm == 99 && r.ui->loadedSlot() == 4 && has(r.toast(), "LOADED"),
           "PC 4 loads slot 5, as LOAD does: " + r.toast());
        ctl(midi::Ctl::LoadSlot, 9, 0);
        ok(r.pj->bpm == 99 && has(r.toast(), "SLOT 10 IS EMPTY"),
           "an empty slot says so and loads nothing: " + r.toast());
        ctl(midi::Ctl::Ground, 3, 0);
        ok(r.tp.pat == 3, "CC69 = 3, stopped: P4 at once");
        r.key(Key::Play);
        ctl(midi::Ctl::Ground, 6, 0);
        ok(r.tp.pat == 3 && r.tp.nextPat == 6 &&
               r.ui->waiting().groundBars == (r.pj->grounds[3].bars > 1 ? r.pj->grounds[3].bars : 0) &&
               r.ui->waiting().ground == 6 && r.toast().empty(),
           "playing: P7 queued for the end of P4: " + r.toast());
        r.key(Key::Stop);
        ctl(midi::Ctl::Punch, 0, 20);
        ok(r.pj->fx.punch[kPunchAmount] == 20, "CC87 sets PUNCH");
        ctl(midi::Ctl::Throw, 2, 1);
        ok(r.sv.thrown[0] == (1u << 2) && r.ui->thrown(0) == (1u << 2) && has(r.toast(), "LANE 3 INTO DELAY"),
           "CC22 >= 64: lane 3 thrown into A, on screen");
        ctl(midi::Ctl::Throw, 2, 1);
        ok(r.sv.thrown[0] == (1u << 2) && r.ui->thrown(0) == (1u << 2), "a repeat changes nothing");
        ctl(midi::Ctl::Throw, 2, 0);
        ok(r.sv.thrown[0] == 0 && r.ui->thrown(0) == 0 && has(r.toast(), "THROW OFF"), "CC22 < 64 lets it go");
        r.ui->midiIn({midi::Type::ControlChange, 0, 54, 127});
        ok(r.sv.thrown[1] == (1u << 2) && r.ui->thrown(1) == (1u << 2) && !r.ui->thrown(0) &&
               has(r.toast(), "LANE 3 INTO REVERB"),
           "CC54: lane 3 into slot B: " + r.toast());
        r.ui->midiIn({midi::Type::ControlChange, 0, 54, 0});
        ok(!r.sv.thrown[1] && !r.ui->thrown(1), "and out");
        ctl(midi::Ctl::SlotOn, 1, 0);
        ok(r.sv.slotOff == 2u && has(r.toast(), "SEND REVERB OFF"), "CC86 < 64: slot B off");
        ctl(midi::Ctl::SlotOn, 1, 1);
        ok(r.sv.slotOff == 0, "and on");
        ctl(midi::Ctl::InsertOn, 7, 0);
        ok(r.sv.insertOff == (1u << 7) && has(r.toast(), "LANE 8 AMP OFF"), "CC109 < 64: lane 8's insert off");
    }
}

// Each by its own cost(); COLOUR's detail rungs go first, then the engine's shed(), then voices.
static void testLaneDetail() {
    namespace col = engines::colour;
    Project* pj = new Project;
    makeDefaultProject(*pj);
    Sound& so = pj->sounds[0];
    app::makeSound(so, core::unit::Metal, engines::paramsOf);
    so.voices = 3;
    cost::PartDesc d = partDesc(*pj, 0);
    ok(d.voiceAt[0] > 0.0f && fabsf(cost::partCost(d) - (3 * d.voiceAt[0] + d.laneAt[0])) < 1e-5f,
       "a METAL lane is costed by its row: " + std::to_string(d.voiceAt[0]) + " u a voice");
    ok(d.laneAt[0] == 0.0f && d.colourMask[d.details] == 0, "a neutral COLOUR costs nothing and has no rung");
    const int engineRungs = d.details;
    bool falling = engineRungs >= 1;
    for (int k = 1; k <= d.details; ++k)
        falling = falling && d.voiceAt[k] < d.voiceAt[k - 1] && d.engineMask[k] > d.engineMask[k - 1];
    ok(falling, "METAL's own shed rungs each save something: " + std::to_string(engineRungs));
    so.colour[col::FILTER] = -500;
    so.colour[col::ENV] = 400;
    so.colour[col::BITS] = 200;
    so.colour[col::RATE] = 100;
    d = partDesc(*pj, 0);
    ok(d.details == 1 + engineRungs && d.colourMask[1] == 3 && d.engineMask[1] == 0 && d.laneAt[1] > 0.0f &&
           d.laneAt[1] < d.laneAt[0],
       "COLOUR's come first: BITS and RATE in one step, for BITS under RATE saves nothing alone, and the filter stays: " +
           std::to_string(d.laneAt[0]) + " -> " + std::to_string(d.laneAt[1]));
    ok(d.voiceAt[1] == d.voiceAt[0] && d.voiceAt[d.details] < d.voiceAt[0], "then the row's rungs");
    so.colour[col::DRIVE] = 300;
    ok(partDesc(*pj, 0).details == engineRungs,
       "with DRIVE up RATE is kept: it has DRIVE worked out once a held sample, so without it the lane costs more");
    so.colour[col::BITS] = 0;
    so.colour[col::RATE] = 0;
    ok(partDesc(*pj, 0).details == engineRungs, "the filter's envelope is kept: without it the lane costs the same");
    so.colour[col::DRIVE] = 0;
    so.colour[col::BITS] = 200;
    so.colour[col::RATE] = 100;
    const float bare = voiceTotal(*pj);
    so.slots.rec[1] = {core::unit::LaneRoom, {500}};
    ok(voiceTotal(*pj) > bare + 0.5f,
       "the voice count includes a lane's own effects: " + std::to_string(voiceTotal(*pj) - bare) + " u for a room");
    so.slots.rec[1].v[0] = 0;
    ok(voiceTotal(*pj) == bare, "not one with its WET at 0");
    so.slots = {};
    Ladder lad;
    buildLadder(*pj, lad);
    int details = 0, firstSteal = -1, lastDetail = -1;
    for (int i = 0; i < lad.count; ++i) {
        if (lad.steps[i].part != 0) continue;
        if (lad.steps[i].action == cost::Action::Detail) {
            ++details;
            lastDetail = i;
        }
        if (lad.steps[i].action == cost::Action::StealVoice && firstSteal < 0) firstSteal = i;
    }
    ok(details == d.details && lastDetail < firstSteal,
       "the ladder takes every detail rung of the lane, before its voices: " + std::to_string(details));
    const cost::PartDesc all = cost::degraded(d, 0, lad.steps, lad.count, lad.count);
    ok(all.detail == all.details && all.colourMask[all.detail] == 3 && all.engineMask[all.detail] != 0 &&
           all.voices == 1,
       "at the bottom: every rung taken, one voice");
    app::makeSound(pj->sounds[1], core::unit::Drum, engines::paramsOf);
    ok(partDesc(*pj, 1).voiceAt[0] > 0.0f, "a DRUM lane is costed by its row");
    {   // a lane's own effects go before its voices, an amp last; one that costs nothing is no rung
        cost::PartDesc parts[kSounds];
        for (int i = 0; i < kSounds; ++i) parts[i] = partDesc(*pj, i);
        const float dry = cost::partCost(parts[0]);
        const cost::PartDesc& p = parts[0];
        float units[cost::kLaneFx] = {0.5f, 2.8f, 0.7f};
        cost::setSlots(parts[0], units, units, 0);
        ok(p.slotsHeld == 3 && p.slotsMask[1] == 2 && p.slotsMask[2] == 6 && p.slotsMask[3] == 7,
           "the dearest effect goes first, the cheapest last");
        ok(std::fabs(cost::partCost(p) - dry - 4.0f) < 1e-3f && p.slotsAt[3] == 0.0f,
           "they count while they are held, and not after");
        buildLadder(*pj, parts, lad);
        int out = 0, last = -1, steal = -1;
        for (int i = 0; i < lad.count; ++i) {
            if (lad.steps[i].part != 0) continue;
            if (lad.steps[i].action == cost::Action::LaneFx) {
                ++out;
                last = i;
            }
            if (lad.steps[i].action == cost::Action::StealVoice && steal < 0) steal = i;
        }
        ok(out == 3 && steal > last, "the ladder takes all three before the lane loses a voice");
        float two[cost::kLaneFx] = {0.5f, 0.0f, 0.7f};
        cost::setSlots(parts[0], units, units, 2);
        ok(p.slotsHeld == 3 && p.slotsMask[1] == 4 && p.slotsMask[2] == 5 && p.slotsMask[3] == 7,
           "but one marked `last` goes after the others, however dear");
        fx::lane::Settings amped = {};
        amped.rec[0].effect = core::unit::LaneAmp;
        amped.rec[1].effect = core::unit::LaneRoom;
        for (int k = 0; k < 2; ++k) fx::lane::defaults(*fx::lane::find(amped.rec[k].effect), amped.rec[k].v);
        ok(fx::lane::unitsOf(amped).last == 1, "and that is what an amp is: it is the lane's sound (#1452)");
        cost::setSlots(parts[0], two, two, 0);
        ok(p.slotsHeld == 2 && p.slotsMask[2] == 5, "one that costs nothing is left alone");
        const float amp[cost::kLaneFx] = {4.4f, 0.0f, 1.6f}, lite[cost::kLaneFx] = {1.2f, 0.0f, 1.6f};
        cost::setSlots(parts[0], amp, lite, 0);
        ok(std::fabs(cost::partCost(p) - dry - 6.0f) < 1e-3f && p.slotsLiteMask == 1 && p.slotsMask[1] == 4,
           "an amp counts in full, and once it is lite a room is dearer");
        buildLadder(*pj, parts, lad);
        int litened = -1, firstOut = -1;
        for (int i = lad.count - 1; i >= 0; --i) {
            if (lad.steps[i].part != 0) continue;
            if (lad.steps[i].action == cost::Action::LaneFxLite) litened = i;
            if (lad.steps[i].action == cost::Action::LaneFx) firstOut = i;
        }
        ok(litened >= 0 && litened < firstOut && std::fabs(lad.steps[litened].saved() - 3.2f) < 1e-2f,
           "its cheaper way comes before any effect goes");
    }
    delete pj;
}

// The most any settings of any engine cost a voice with every detail rung taken: a knob whose cost shed() can't take
// back shows here, and so does a rung kDetails has no room for.
static void testShedFloor() {
    constexpr float kFloor = 2.45f;   // PRISM's ADDITIVE into a BP or HP with all it keeps
    Project* pj = new Project;
    makeDefaultProject(*pj);
    Sound& so = pj->sounds[0];
    uint32_t seed = 1;
    auto draw = [&](int lo, int hi) {
        seed = seed * 1664525u + 1013904223u;
        return lo + (int)((seed >> 8) % (uint32_t)(hi - lo + 1));
    };
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc* d = engines::at(e);
        if (!d->cost) continue;
        float worst = 0.0f, whole = 0.0f;
        int moved = 0, priced = 0;
        for (int n = 0; n < 2000; ++n) {
            app::makeSound(so, d->id, engines::paramsOf);
            for (int p = 0; p < d->nParams; ++p) {   // half the knobs at an end
                const core::ParamDef& k = d->params[p];
                const int at = draw(0, 3);
                so.params[p] = (int16_t)(at == 0 ? k.lo : at == 1 ? k.hi : draw(k.lo, k.hi));
            }
            for (int c = 0; c < engines::colour::kOfSound; ++c)
                so.colour[c] = (int16_t)draw(engines::colour::kParamDefs[c].lo, engines::colour::kParamDefs[c].hi);
            so.colour[engines::colour::COMP] = (int16_t)(n % 3 * 500);   // (the lane's strip, two times of three)
            // HitCtx::costOnly: a patch made only to be costed costs what the playing one does, whole and rung by rung
            alignas(16) unsigned char plays[cap::kPatchBytes], costed[cap::kPatchBytes], shed[cap::kPatchBytes];
            d->compile(so.params, {44100.0f}, plays);
            d->compile(so.params, {44100.0f, nullptr, nullptr, nullptr, true}, costed);
            bool as = d->cost(plays) == d->cost(costed);
            for (int k = 1; d->shed && k <= 8; ++k) {
                memcpy(shed, plays, d->patchBytes);
                d->shed(shed, (uint8_t)((1u << k) - 1));
                d->shed(costed, (uint8_t)((1u << k) - 1));
                as = as && d->cost(shed) == d->cost(costed);
            }
            priced += !as;
            const cost::PartDesc pd = partDesc(*pj, 0);
            worst = fmaxf(worst, pd.voiceAt[pd.details]);
            whole = fmaxf(whole, pd.voiceAt[0]);
            // recoloured is the same as worked out from nothing (a card on every lane relies on it)
            cost::PartDesc re = pd;
            so.colour[engines::colour::LOW] = (int16_t)(n % 2 * 60);
            for (int c = 0; c < engines::colour::kOfSound; ++c)
                so.colour[c] = draw(0, 1)
                    ? engines::colour::kParamDefs[c].def
                    : (int16_t)draw(engines::colour::kParamDefs[c].lo, engines::colour::kParamDefs[c].hi);
            recolourDesc(*pj, 0, pj->sounds[0], re);
            const cost::PartDesc fresh = partDesc(*pj, 0);
            bool same = re.details == fresh.details && re.amp == fresh.amp;
            for (int k = 0; same && k <= fresh.details; ++k)
                same = re.voiceAt[k] == fresh.voiceAt[k] && re.laneAt[k] == fresh.laneAt[k] &&
                    re.engineMask[k] == fresh.engineMask[k] && re.colourMask[k] == fresh.colourMask[k];
            moved += !same;
        }
        ok(priced == 0,
           std::string(d->name) + ": a patch made to be costed costs what the played one does: " +
               std::to_string(priced) + " of 2000 differ");
        ok(moved == 0,
           std::string(d->name) + ": recoloured is as described anew: " + std::to_string(moved) + " of 2000 differ");
        ok(worst <= kFloor,
           std::string(d->name) + ": at most " + std::to_string(worst) + " u a voice with every rung taken (" +
               std::to_string(whole) + " whole)");
    }
    delete pj;
}

static void testFxCost() {
    Project* pj = new Project;
    makeDefaultProject(*pj);
    const float base = voiceTotal(*pj);
    ok(fabsf(fxCostOf(*pj)) < 1e-6f && !fxDesc(*pj).fx, "no effects in use: no cost");
    setSend(*pj, 0, 1, 40);
    setSend(*pj, 1, 0, 20);
    pj->fx.comp[0] = 1;
    ok(fabsf(fxCostOf(*pj) - (cost::kCostReverb + cost::kCostDelay + cost::kCostComp)) < 1e-5f,
       "the shared effects in use are summed: " + std::to_string(fxCostOf(*pj)));
    ok(fabsf(voiceTotal(*pj) - base - fxCostOf(*pj)) < 1e-5f, "the voice total includes them");
    pj->fx.amp[2][0] = 2;
    pj->ampHeld = 1u << 2;   // holding a slot (the Instrument copies FxSection's binding in)
    ok(fabsf(partCost(*pj, 2) - cost::partCost(partDesc(*pj, 2))) < 1e-6f && partDesc(*pj, 2).amp == 2,
       "a part's cost includes its amp");
    {
        Project q = *pj;
        q.ampHeld = 0;
        ok(partDesc(q, 2).amp == 0, "an amp holding no slot is not costed");
    }
    Ladder lad;
    buildLadder(*pj, lad);
    bool seenFx = false, seenAmp = false;
    int firstFx = -1, firstOther = -1;
    for (int i = 0; i < lad.count; ++i) {
        const auto st = lad.steps[i];
        if (st.part == kSounds) {
            seenFx = true;
            if (firstFx < 0) firstFx = i;
        } else if (st.action != cost::Action::StealVoice && firstOther < 0) firstOther = i;
        if (st.action == cost::Action::AmpOff || st.action == cost::Action::AmpLite) seenAmp = true;
    }
    ok(seenFx && seenAmp, "the ladder has steps for the shared effects and for the amp");
    // cost/Degrade.h kShedOrder
    ok(firstFx >= 0 && firstOther >= 0 && firstOther < firstFx,
       "the parts' own options are given up before the effects: " + std::to_string(firstOther) + " < " +
           std::to_string(firstFx));
    Text t;
    for (int i = 0; i < lad.count; ++i)
        if (lad.steps[i].part == kSounds) {
            describeStep(t, lad.steps[i]);
            break;
        }
    ok(has(t.c_str(), "FX: reverb off"), std::string("the biggest saving first, named: ") + t.c_str());
    float prev = effTotal(*pj, lad, 0);
    bool mono = true;
    for (int lv = 1; lv <= lad.count; ++lv) {
        const float e = effTotal(*pj, lad, lv);
        mono = mono && e <= prev + 1e-5f;
        prev = e;
    }
    ok(mono, "every step lowers the total (or leaves it)");
    ok(effTotal(*pj, lad, lad.count) < voiceTotal(*pj) - 1.0f,
       "walked to the end the sends are gone and the voices are down");
    const cost::PartDesc fx0 = degradedPart(*pj, kSounds, lad, lad.count);
    ok(fx0.fx == (cost::kFxDelay | cost::kFxComp),
       "at the bottom of the ladder only the delay and the compressor are left (never shed)");
    delete pj;
}

static int idleSound(Project& p) {   // a synth lane emptied on every Ground
    const int s = 6;
    for (int g = 0; g < kGrounds; ++g) {
        auto l = laneEd(p, g, s);
        l.eu = 0;
        l.k = 0;
        for (auto st : l.st) st.ov = 0;
    }
    refreshIdleParts(p);
    return isIdlePart(p, s) && !isSampler(p, s) ? s : -1;
}
static void testParts() {
    {
        Rig r;
        bool each = true;
        for (int i = 0; i < kSounds; ++i) {
            static_cast<Panel&>(*r.ui).selectLane(i);
            each = each && r.ui->part() == i;
        }
        ok(each, "selecting a lane shows its own sound");
        static_cast<Panel&>(*r.ui).selectLane(6);
        r.key(Key::Mixer);
        const int16_t was = r.pj->sounds[6].colour[engines::colour::LEVEL],
                      next = r.pj->sounds[5].colour[engines::colour::LEVEL];
        r.turn(7, -3);
        ok(r.pj->sounds[6].colour[engines::colour::LEVEL] < was &&
               r.pj->sounds[5].colour[engines::colour::LEVEL] == next,
           "MIX's last knob is the selected lane's level, and only its");
        r.home();
    }
    {
        Project* p = new Project;
        makeDefaultProject(*p);
        const int d = idleSound(*p);
        ok(d >= 0, "a lane emptied on every pattern plays nothing");
        if (d >= 0) {
            const float before = voiceTotal(*p);
            Ladder l;
            partEd(*p, d).voices = 5;
            p->fx.amp[d][0] = 3;
            buildLadder(*p, l);
            bool onIdle = false;
            for (int i = 0; i < l.count; ++i) onIdle = onIdle || l.steps[i].part == d;
            ok(!onIdle, "the ladder has nothing to give up on a sound that plays nothing");
            laneEd(*p, 9, d).st[0].ov = 1;
            refreshIdleParts(*p);
            ok(!isIdlePart(*p, d), "a step on any Ground makes a sound count");
            ok(voiceTotal(*p) > before, "and the budget charges it");
        }
        delete p;
    }
    {   // a sound with no steps, and its sends, count only while it plays
        Project* p = new Project;
        makeDefaultProject(*p);
        const int d = idleSound(*p);
        if (d >= 0) {
            partEd(*p, d).voices = 5;
            setSend(*p, d, 1, 90);
            const bool quiet = !(fxMaskOf(*p, p->idle) & cost::kFxReverb);
            const float before = voiceTotal(*p);
            refreshIdleParts(*p, 1u << d);
            ok(!isIdlePart(*p, d) && voiceTotal(*p) > before,
               "a sound played from MIDI goes into the budget while it sounds");
            Ladder l;
            buildLadder(*p, l);
            bool on = false;
            for (int i = 0; i < l.count; ++i) on = on || l.steps[i].part == d;
            ok(on, "and the ladder can take from it");
            ok(quiet || (fxDesc(*p).fx & cost::kFxReverb), "and its sends count");
        }
        delete p;
    }
    {   // in and out with each live note would change the ladder under the others
        Rig r;
        const int d = idleSound(*r.pj);
        auto after = [&](uint32_t ms) {
            r.sv.now += ms;
            r.ui->tick();
        };
        ok(d >= 0, "(an idle sound to play live)");
        after(100);
        if (d >= 0) {
            ok(isIdlePart(*r.pj, d), "a sound with no steps and no note is idle");
            r.sv.active[d] = 1;
            after(100);
            ok(!isIdlePart(*r.pj, d), "a note on it brings it in");
            r.sv.active[d] = 0;
            after(5100);
            ok(!isIdlePart(*r.pj, d), "and it stays in through a gap between notes");
            after(6000);
            ok(isIdlePart(*r.pj, d), "and goes when it has been quiet for ten seconds");
        }
    }
    {   // every sound at its dearest
        Project* p = new Project;
        makeDefaultProject(*p);
        for (int i = 0; i < kSounds; ++i) {
            laneEd(*p, 0, i).st[0].ov = 1;
            auto q = partEd(*p, i);
            if (q.type == PT_SAMPLER) continue;
            q.voices = 5;
            q.pages[PG_OSC2][6] = 100;
            q.pages[PG_SUB][0] = 100;
            q.pages[PG_FLT1][0] = 7;
            q.pages[PG_SUB][4] = 4;
            q.pages[PG_SUB][5] = 30;
            q.pages[PG_FLT1][3] = 100;
            q.pages[PG_FLT2][0] = 2;
            p->fx.amp[i][0] = 3;
        }
        refreshIdleParts(*p);
        setSend(*p, 0, 1, 80);
        setSend(*p, 0, 0, 80);
        p->fx.comp[0] = 1;
        Ladder l;
        buildLadder(*p, l);
        ok(l.count < cost::kMaxSteps, "the ladder of ten sounds at their dearest fits: " + std::to_string(l.count));
        bool all = true;
        for (int i = 0; i < kSounds; ++i) all = all && degradedPart(*p, i, l, l.count).voices == 1;
        ok(all, "and walking all of it leaves one voice on each sound");
        delete p;
    }
    {
        Project* v = new Project;
        makeDefaultProject(*v);
        partEd(*v, 9).preset = 321;
        partEd(*v, 9).level = 55;
        v->fx.amp[9][0] = 4;
        v->fx.slots[0] = SLOT_CHORUS;
        v->fx.slots[1] = SLOT_DELAY;
        v->fx.punch[kPunchModel] = 1;
        v->fx.punch[kPunchAmount] = 100;
        MemSink sink;
        ok(writeProject(*v, sink), "write ten sounds");
        Project* out = new Project;
        Project* scratch = new Project;
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out) &&
               out->sounds[9].colour[engines::colour::LEVEL] == v->sounds[9].colour[engines::colour::LEVEL] &&
               out->sounds[9].slots.rec[0].effect == core::unit::LaneAmp && out->sounds[9].slots.rec[0].v[1] == 3 &&
               out->fx.slots[0] == SLOT_CHORUS && out->fx.slots[1] == SLOT_DELAY && out->fx.punch[kPunchModel] == 1 &&
               out->fx.punch[kPunchAmount] == 100,
           "sound 10 comes back from the card, and the slots and PUNCH with it");
        delete v;
        delete out;
        delete scratch;
    }
}

static std::vector<int16_t> burstLoop(const std::vector<uint32_t>& at, uint32_t frames, double level = 0.8) {
    std::vector<int16_t> d(frames, 0);
    uint32_t x = 1234567;
    for (uint32_t pos : at)
        for (uint32_t i = 0; i < 6000 && pos + i < frames; ++i) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            const double env = exp(-(double)i / 900.0) * level;
            d[pos + i] = (int16_t)(env * 30000.0 * ((double)(x >> 16) / 32768.0 - 1.0));
        }
    return d;
}

static void setSlices(Project& pj, int sample, const std::vector<uint32_t>& at, uint32_t frames) {
    SliceMap* m = sliceMapFor(pj, sample);
    memset(m, 0, sizeof(*m));
    m->sample = (int16_t)sample;
    m->frames = frames;
    for (uint32_t s : at) {
        Slice& q = m->s[m->count++];
        q.start = s;
        q.level = 127;
    }
}

static void testSlices() {
    const uint32_t rate = 44100, frames = rate * 2;
    {
        std::vector<uint32_t> truth;
        for (int i = 0; i < 8; ++i) truth.push_back((uint32_t)(i * 11025 + (i % 3) * 500));
        const std::vector<int16_t> d = burstLoop(truth, frames);
        SliceMap m;
        m.sample = 5;
        const int n = detectSlices(d.data(), frames, rate, 64, 0, m);
        ok(n == 8 && m.frames == frames && m.sample == 5, "eight attacks are eight slices: " + std::to_string(n));
        bool near = n == 8;
        for (int i = 0; near && i < 8; ++i) near = fabs((double)m.s[i].start - truth[i]) < rate * 0.006;
        ok(near, "each slice starts within 6 ms of its attack");
        bool ordered = true;
        for (int i = 1; i < n; ++i) ordered = ordered && m.s[i].start > m.s[i - 1].start;
        ok(ordered && m.s[0].start == 0, "in order, from the start of the sample");
        ok(m.s[0].level == 127 && m.s[0].pitch == 0 && m.s[0].flags == 0, "and each as it was recorded");
        std::vector<int16_t> mix = burstLoop({0, 44100}, frames);
        const std::vector<int16_t> soft = burstLoop({22050}, frames, 0.0025);
        for (uint32_t i = 0; i < frames; ++i) mix[i] = (int16_t)(mix[i] + soft[i]);
        // a little noise floor
        for (uint32_t i = 3000; i < frames; ++i) mix[i] = (int16_t)(mix[i] + ((i * 7919) % 41 - 20));
        SliceMap hi, lo;
        const int nHi = detectSlices(mix.data(), frames, rate, 127, 0, hi),
                  nLo = detectSlices(mix.data(), frames, rate, 0, 0, lo);
        ok(nHi > nLo, "a higher SENS finds more: " + std::to_string(nHi) + " against " + std::to_string(nLo));
        {   // the top end hardly moves, and the kick is a hit all the same. A bass note that only rings on is not
            std::vector<int16_t> ring(frames, 0);
            uint32_t x = 99;
            for (uint32_t i = 0; i < frames; ++i) {
                x ^= x << 13;
                x ^= x >> 17;
                x ^= x << 5;
                // a hat every half second, a kick half way between
                const uint32_t in = i % 22050, k = (i + 11025) % 22050;
                const double kick = k < 9000 && i >= 11025
                    ? 9000.0 * exp(-(double)k / 4000.0) * sin(2.0 * 3.14159265 * 55.0 * k / rate)
                    : 0.0;
                ring[i] = (int16_t)(6000.0 * exp(-(double)in / 9000.0) * ((double)(x >> 16) / 32768.0 - 1.0) + kick);
            }
            const int both = detectSlices(ring.data(), frames, rate, 64, 0, m);
            bool found = both == 8;
            for (int i = 1; found && i < 8; ++i) found = fabs((double)m.s[i].start - i * 11025) < rate * 0.01;
            ok(found, "a kick under a ringing hat is cut as the hat is: " + std::to_string(both) + " of 8");
            std::vector<int16_t> note(frames);
            for (uint32_t i = 0; i < frames; ++i)
                note[i] = (int16_t)(12000.0 * exp(-(double)i / 60000.0) * sin(2.0 * 3.14159265 * 41.2 * i / rate));
            ok(detectSlices(note.data(), frames, rate, 64, 0, m) == 1, "a low note that rings is one slice");
        }
        const std::vector<int16_t> silent(frames, 0);
        ok(detectSlices(silent.data(), frames, rate, 127, 0, m) == 1, "silence is one slice");
        {   // a take that waited for its first sound in a noisy room
            std::vector<int16_t> late(rate / 2 + d.size());
            for (size_t i = 0; i < late.size(); ++i) late[i] = i < rate / 2 ? (int16_t)(i % 7 * 9) : d[i - rate / 2];
            SliceMap a, b;
            const int plain = detectSlices(d.data(), frames, rate, 64, 0, a),
                      waited = detectSlices(late.data(), (uint32_t)late.size(), rate, 64, 0, b);
            ok(waited == plain && fabs((double)b.s[0].start - rate / 2) < rate * 0.01,
               "the wait before the first sound is no slice: " + std::to_string(waited) + " of " +
                   std::to_string(plain));
        }
        ok(detectSlices(nullptr, frames, rate, 64, 0, m) == 1 && detectSlices(d.data(), 10, rate, 64, 0, m) == 1,
           "no sample, or a tiny one, is one slice");
        ok(detectSlices(d.data(), frames, rate, 64, 16, m) == 16 &&
               fabs((double)m.s[8].start - frames / 2) < rate * 0.003,
           "GRID 16: sixteen equal parts");
        std::vector<uint32_t> many;
        for (int i = 0; i < 40; ++i) many.push_back((uint32_t)i * 2100);
        const std::vector<int16_t> busy = burstLoop(many, frames);
        const int nb = detectSlices(busy.data(), frames, rate, 100, 0, m);
        ok(nb == kSlices, "more attacks than the table holds: the table is full: " + std::to_string(nb));
        ok(guessBeats(rate * 4, rate, 120) == 3, "four seconds at 120 is 8 beats");
        ok(guessBeats(rate * 2, rate, 174) == 3 || guessBeats(rate * 2, rate, 174) == 2,
           "two seconds near 174: 4 or 8 beats");
        {   // a search that stops and goes on
            const auto same = [&](const std::vector<int16_t>& w, uint32_t hz, uint32_t piece) {
                static SliceMap all, bits;
                all = bits = SliceMap{};
                const uint32_t len = (uint32_t)w.size();
                detectSlices(w.data(), len, hz, 90, 0, all);
                int calls = 1;
                while (!detectSlices(w.data(), len, hz, 90, 0, bits, piece)) ++calls;
                return memcmp(&all, &bits, sizeof(all)) == 0 ? calls : 0;
            };
            ok(same(busy, rate, 1) == 401 && same(mix, rate, 5000) > 10 && same(d, 22050, 44100) > 2 &&
                   same(d, rate, frames * 2) == 2 && same(silent, rate, 9999) > 1,
               "cut in pieces of any size, a sample gets the same slices");
            SliceMap a{}, b{};
            detectSlices(mix.data(), frames, rate, 90, 0, a);
            detectSlices(d.data(), frames, rate, 90, 0, b, 30000);   // given up for another sample
            while (!detectSlices(mix.data(), frames, rate, 90, 0, b, 30000)) {}
            ok(memcmp(&a, &b, sizeof(a)) == 0, "a search given up leaves nothing in the next one");
            detectSlices(mix.data(), frames, rate, 90, 0, b, 30000);
            detectSlices(d.data(), frames, rate, 90, 0, m);   // a press cuts at once, in between
            while (!detectSlices(mix.data(), frames, rate, 90, 0, b, 30000)) {}
            ok(memcmp(&a, &b, sizeof(a)) == 0, "nor does a cut made at once in the middle of it");
        }
        SliceMap e;
        memset(&e, 0, sizeof(e));
        e.frames = 1000;
        e.count = 2;
        e.s[1].start = 500;
        e.s[1].pitch = 3;
        e.s[1].level = 127;
        ok(splitSlice(e, 1, nullptr) && e.count == 3 && e.s[2].start == 750 && e.s[2].pitch == 3,
           "split halves a slice, both keep its settings");
        ok(mergeSlice(e, 2) && e.count == 2 && e.s[1].start == 500, "merge joins it to the one before");
        ok(!mergeSlice(e, 0), "the first has none before it");
        e.s[1].start = 990;
        ok(!splitSlice(e, 1, nullptr), "too short to split");
    }
    auto arm = [](Rig& r, int laneIdx, int mode, std::vector<uint32_t> at, uint32_t len) {
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto l = r.lane(laneIdx);
        l.mute = 0;
        l.eu = 0;
        l.n = 16;
        l.arp.mode = 0;
        for (auto s : l.st) {
            s.ov = 0;
            s.chord = 0;
            s.prob = 100;
            s.clearLocks();
        }
        l.smpParam(PG_SLC, SLC_MODE) = (int16_t)mode;
        setSlices(*r.pj, l.sample(), at, len);
        r.pj->swing = 0;
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
    };
    const double stepF = [] { return 44100.0 * 60.0 / 120.0 / 4.0; }();
    {
        Rig r;
        r.pj->bpm = 120;
        arm(r, 7, SLICE_STEP, {0, 1000, 2000, 3000}, 44100);
        auto l = r.lane(7);
        for (int i : {0, 1, 2, 5}) l.st[i].ov = 1;
        l.st[2].setLock(lockKey(PG_SLC, SLC_SLICE), 4);
        r.run((int)(stepF * 6.5 / 32));
        std::string got;
        for (auto& o : r.rec.ons) got += std::to_string(o.slice) + " ";
        ok(got == "0 1 3 1 ", "steps play their place in the loop, a lock picks another: " + got);
        l.smpParam(PG_SLC, SLC_RANDOM) = 127;
        for (int i = 0; i < 16; ++i) l.st[i].ov = 1;
        l.st[2].removeLock(lockKey(PG_SLC, SLC_SLICE));
        r.rec.ons.clear();
        r.run((int)(stepF * 64 / 32));
        bool seen[4] = {};
        for (auto& o : r.rec.ons)
            if (o.slice >= 0 && o.slice < 4) seen[o.slice] = true;
        ok(seen[0] && seen[1] && seen[2] && seen[3] && r.rec.ons.size() > 40, "RANDOM reaches every slice");
        l.smpParam(PG_SLC, SLC_RANDOM) = 0;
        l.smpParam(PG_SLC, SLC_REVRND) = 127;
        r.rec.ons.clear();
        r.run((int)(stepF * 8 / 32));
        bool allRev = !r.rec.ons.empty();
        for (auto& o : r.rec.ons) allRev = allRev && o.sliceRev == 1;
        ok(allRev, "RND REV at the top turns every hit round");
        l.smpParam(PG_SLC, SLC_REVRND) = 0;
        SliceMap* m = sliceMapFor(*r.pj, l.sample());
        m->s[1].flags = SLICE_MUTED;
        r.rec.ons.clear();
        r.run((int)(stepF * 8 / 32));
        bool none = !r.rec.ons.empty();
        for (auto& o : r.rec.ons) none = none && o.slice != 1;
        ok(none, "a muted slice does not play");
    }
    {
        Rig r;
        arm(r, 7, SLICE_OFF, {0, 1000}, 44100);
        r.lane(7).st[0].ov = 1;
        r.run(200);
        ok(!r.rec.ons.empty() && r.rec.ons[0].slice == -1, "MODE OFF plays the sample as ever");
    }
    {
        Rig r;
        r.pj->bpm = 120;   // 4 beats at 120 are 2 s
        const uint32_t len = 88200;
        const std::vector<uint32_t> at = {0, 7000, 22050, 30000, 44100, 66150};
        arm(r, 7, SLICE_SYNC, at, len);
        auto l = r.lane(7);
        l.n = 5;
        l.smpParam(PG_SLC, SLC_BEATS) = 2;
        const uint64_t t0 = r.seq->sampleClock();
        r.run((int)(88200.0 * 1.25 / 32));
        std::vector<int> order;
        std::vector<double> times;
        for (auto& o : r.rec.ons)
            if (o.lane == 7) {
                order.push_back(o.slice);
                times.push_back((double)(o.at - t0));
            }
        ok(order.size() >= 7 && order[0] == 0 && order[5] == 5 && order[6] == 0,
           "the slices play through in order and come round: " + std::to_string(order.size()));
        bool timed = order.size() >= 7;
        for (size_t i = 0; timed && i < 6; ++i) timed = fabs(times[i] - at[i]) <= 1.0;
        ok(timed, "each falls where it falls in the loop, inside its step");
        ok(timed && fabs(times[6] - 88200.0) <= 1.0, "and the loop comes round on the beat");
    }
    {
        Rig r;
        r.pj->bpm = 120;
        const std::vector<uint32_t> at = {0, 7000, 22050, 30000, 44100, 66150};
        arm(r, 7, SLICE_SYNC, at, 88200);
        r.lane(7).smpParam(PG_SLC, SLC_BEATS) = 2;
        LaneHead& f = r.pj->grounds[r.tp.pat].lanes[2];
        setSource(f, SRC_FOLLOW);
        f.follow = 7;
        r.lane(2).mute = 0;   // arm muted every other lane
        const uint64_t t0 = r.seq->sampleClock();
        r.run((int)(88200.0 / 32));
        std::vector<uint64_t> loop, echo;
        for (auto& o : r.rec.ons)
            if (o.lane == 7 || o.lane == 2) (o.lane == 7 ? loop : echo).push_back(o.at - t0);
        ok(loop.size() >= 6 && echo == loop,
           "a lane following a SYNC loop plays each of its slices, at the slice's time: " +
               std::to_string(echo.size()) + " of " + std::to_string(loop.size()));
    }
    {
        Rig r;
        r.pj->bpm = 90;
        const std::vector<uint32_t> at = {0, 7000, 22050};
        arm(r, 7, SLICE_SYNC, at, 88200);
        r.lane(7).smpParam(PG_SLC, SLC_BEATS) = 2;
        const uint64_t t0 = r.seq->sampleClock();
        r.run((int)(88200.0 * 1.2 / 32));
        const double scale = 120.0 / 90.0;
        bool timed = r.rec.ons.size() >= 3;
        for (size_t i = 0; timed && i < 3; ++i) timed = fabs((double)(r.rec.ons[i].at - t0) - at[i] * scale) <= 1.5;
        ok(timed, "at 90 BPM the loop stretches over the same four beats");
    }
    {
        Rig r;
        r.pj->bpm = 120;
        std::vector<uint32_t> at;
        // a zero crossing a little early, as GRID cuts
        for (int i = 0; i < 8; ++i) at.push_back((uint32_t)(i * stepF) - (i ? 40u : 0u));
        arm(r, 7, SLICE_SYNC, at, 88200);
        auto l = r.lane(7);
        l.smpParam(PG_SLC, SLC_BEATS) = 2;
        r.pj->swing = 30;
        l.st[4].prob = 0;
        const uint64_t t0 = r.seq->sampleClock();
        r.run((int)(stepF * 6.9 / 32));
        std::vector<int> order;
        std::vector<double> times;
        for (auto& o : r.rec.ons) {
            order.push_back(o.slice);
            times.push_back((double)(o.at - t0));
        }
        ok(order == std::vector<int>({0, 1, 2, 3, 5, 6}),
           "PROB on step 5 drops the slice of step 5, not its neighbour");
        // 40 frames early, stretched or squeezed with the step
        ok(times.size() == 6 && fabs(times[1] - (stepF * 1.3 - 40 * 1.3)) < 2.0,
           "the odd steps swing, and a slice keeps its own time");
        ok(times.size() == 6 && fabs(times[2] - (stepF * 2 - 40 * 0.7)) < 2.0 &&
               fabs(times[5] - (stepF * 6 - 40 * 0.7)) < 2.0,
           "the even ones do not");
    }
    {
        Rig r;
        r.pj->bpm = 120;
        const double sf = stepF;
        arm(r, 7, SLICE_SYNC, {0, (uint32_t)(1.9 * sf), (uint32_t)(2.0 * sf), (uint32_t)(3.0 * sf)},
            (uint32_t)(sf * 8));
        r.lane(7).smpParam(PG_SLC, SLC_BEATS) = 1;
        r.pj->swing = 50;
        r.run((int)(sf * 4.0 / 32));
        bool ordered = r.rec.ons.size() >= 3;
        for (size_t i = 1; i < r.rec.ons.size(); ++i)
            ordered = ordered && r.rec.ons[i].at >= r.rec.ons[i - 1].at && r.rec.ons[i].slice > r.rec.ons[i - 1].slice;
        ok(ordered, "swing does not swap slices");
    }
    {
        Rig r;
        r.pj->bpm = 120;
        std::vector<uint32_t> at;
        for (int i = 0; i < 8; ++i) at.push_back((uint32_t)i * 11025);
        arm(r, 7, SLICE_SYNC, at, 88200);
        auto l = r.lane(7);
        l.smpParam(PG_SLC, SLC_BEATS) = 1;   // 8 steps
        l.st[2].setLock(lockKey(PG_SLC, SLC_SLICE), 0);
        l.st[11].prob = 0;
        r.run((int)(stepF * 12.5 / 32));
        std::string got;
        for (auto& o : r.rec.ons) got += std::to_string(o.slice) + " ";
        ok(got == "0 1 2 3 4 5 6 7 0 1 2 " + std::string("4 "),
           "a lock of AUTO leaves the slice, and PROB on lane step 12 drops it: " + got);
    }
    {   // in SYNC PROB drops the step's slices, and its other locks reach them
        Rig r;
        r.pj->bpm = 120;
        std::vector<uint32_t> at;
        for (int i = 0; i < 16; ++i) at.push_back((uint32_t)i * 5512 + 200);   // one a step, a little late
        at[0] = 0;
        arm(r, 7, SLICE_SYNC, at, 88200);
        auto l = r.lane(7);
        l.smpParam(PG_SLC, SLC_BEATS) = 2;
        l.st[2].setLock(lockKey(PG_SLC, SLC_SLICE), 10);
        l.st[3].prob = 0;
        l.st[4].setLock(lockKey(PG_SFLT, 1), 40);
        r.run((int)(stepF * 7 / 32));
        std::string got;
        for (auto& o : r.rec.ons) got += std::to_string(o.slice) + " ";
        ok(got == "0 1 9 4 5 6 " || got == "0 1 9 4 5 6 7 ", "a locked step plays its slice, PROB 0 drops one: " + got);
        bool carried = false;
        for (auto& o : r.rec.ons)
            if (o.slice == 4) carried = o.nLocks == 1 && o.locks[0].key == lockKey(PG_SFLT, 1);
        ok(carried, "and a step's other locks go with its slices");
    }
    {
        Rig r;
        r.tap(7);
        r.soundKey(Key::Osc2);
        ok(r.ui->mode() == Mode::Sound && r.ui->page() == PG_SLC, "OSC 2 on a sampler lane opens SLICE");
        ok(r.label(0) == "MODE" && r.label(7) == "GRID", "with its eight knobs");
        r.turn(7, 3);
        r.turn(0, 2);
        r.sv.now += 200;
        r.ui->tick();
        const int smp = r.lane(7).sample();
        const SliceMap* m = findSlices(*r.pj, smp);
        ok(m && m->count == 16 && r.lane(7).smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC,
           "turning MODE on cuts the sample: " + std::to_string(m ? m->count : -1));
        r.key(Key::Ok);
        ok(r.ui->page() == PG_SLC && r.ui->sliceEdit() && r.label(0) == "SLICE" && r.label(7) == "MERGE",
           "OK on the SLICE face: one slice at a time");
        r.turn(0, 3);
        ok(r.ui->sliceSel() == 3 && r.val(0) == "4/16" && r.sv.sliceAuditions.back() == 3,
           "SLICE walks through them, and plays each");
        const uint32_t s3 = m->s[3].start;
        r.turn(1, 2);
        ok(m->s[3].start > s3 && m->s[3].start < m->s[4].start, "START moves it, between its neighbours");
        r.turn(2, 5);
        r.turn(3, -27);
        r.turn(4, 1);
        r.turn(5, -1);
        ok(m->s[3].pitch == 5 && m->s[3].level == 100 && (m->s[3].flags & SLICE_REVERSE) &&
               (m->s[3].flags & SLICE_MUTED),
           "pitch, level, reverse and mute are the slice's own");
        r.turn(6, 1);
        ok(m->count == 17 && m->s[4].pitch == 5, "SPLIT makes two, both as it was");
        r.turn(7, 1);
        ok(m->count == 16 && r.ui->sliceSel() == 2, "MERGE joins it to the one before, which is selected now");
        for (int i = 0; i < 7; ++i) r.key(Key::SongK);   // START, pitch, level, reverse, mute, SPLIT, MERGE
        ok(m->count == 16 && m->s[3].start == s3 && m->s[3].pitch == 0, "UNDO undoes the edits, one by one");
        // SPLIT at the 32-slice limit
        SliceMap* full = const_cast<SliceMap*>(findSlices(*r.pj, smp));
        full->count = kSlices;
        r.turn(6, 1);
        ok(full->count == kSlices && has(r.toast(), "SLICES ARE FULL"),
           "SPLIT at the 32-slice limit is disabled and says why: " + r.toast());
        r.key(Key::Ok);
        ok(r.ui->page() == PG_SLC && !r.ui->sliceEdit(), "and OK again: the whole sample");
        r.home();
        r.house(0);
        r.tap(7);
        r.step(1);
        ok(r.ui->stepSub() && r.label(1) == "STEP SLICE" && r.val(1) == "AUTO", "NOTES, on a step: its slice");
        r.turn(1, 3);
        auto st = r.lane(7).st[r.ui->cursor()];
        ok(st.lockValue(lockKey(PG_SLC, SLC_SLICE), 0) == 3 && r.val(1) == "3", "a lock on the step");
        r.turn(1, -3);
        ok(!st.hasLock(lockKey(PG_SLC, SLC_SLICE)), "AUTO takes the lock away");
        r.home();
    }
    for (int loops = 0; loops < 2; ++loops) {   // what the device works out from a new sample ends no REDO
        Rig r;
        r.tap(7);
        SampleItem& it = r.lib->items[r.lane(7).sample()];
        const int16_t* const there = it.data;
        const auto later = [&] {
            for (int i = 0; i < 20; ++i) {
                r.sv.now += 40;
                r.ui->tick();
            }
        };
        const auto made = [&] {
            return loops ? r.pj->loops[0].sample >= 0 : findSlices(*r.pj, r.lane(7).sample()) != nullptr;
        };
        const std::string n = loops ? "loop points" : "a cut";
        it.data = nullptr;
        if (loops) {
            r.lane(7).smpParam(PG_SMP, 3) = 2;
            r.lane(7).smpParam(PG_LOOP, LP_AUTO) = AUTO_OFF + 1;
        } else {
            r.soundKey(Key::Osc2);
            r.turn(0, 2);
        }
        later();
        r.house(0);
        const int len = r.pj->grounds[r.tp.pat].lanes[7].len;
        for (int k = 0; k < 8; ++k)
            if (r.label(k) == "LENGTH") r.turn(k, 3);
        later();
        r.key(Key::SongK);
        later();
        ok(r.ui->undoing().redos() == 1 && !made() && r.pj->grounds[r.tp.pat].lanes[7].len == len,
           n + ": LENGTH undone, the sample not in yet");
        it.data = there;
        later();
        ok(made() && r.ui->undoing().redos() == 1,
           n + " made once it is, and LENGTH can be redone: " + std::to_string(r.ui->undoing().redos()));
        r.shiftKey(Key::SongK);
        later();
        ok(made() && r.pj->grounds[r.tp.pat].lanes[7].len == len + 3 && !r.ui->undoing().redos(),
           n + ": REDO brings LENGTH back, and it stays");
    }
    {
        Rig r;
        r.tap(7);
        r.soundKey(Key::Osc2);
        r.turn(7, 1);
        r.turn(0, 1);
        const int smp = r.lane(7).sample();
        const SliceMap* m = findSlices(*r.pj, smp);
        ok(m && m->count == 4, "GRID 4 and STEP cut four");
        r.key(Key::Ok);
        r.turn(2, 5);
        r.key(Key::Ok);
        r.turn(7, 1);
        r.ui->tick();
        ok(m->count == 4, "the cut waits for the knob to stop");
        r.sv.now += 200;
        r.ui->tick();
        ok(m->count == 8 && m->s[0].pitch == 0, "then the sample is cut again");
        r.key(Key::SongK);
        ok(m->count == 4 && m->s[0].pitch == 5, "undo brings back the hand edits");
        r.home();
    }
    {   // a table for a file of another length is cut again, and UNDO stays
        Rig r;
        r.tap(0);
        static_cast<Panel&>(*r.ui).switchEngine(8, core::unit::Sampler);
        auto l = r.lane(8);
        l.smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        l.smpParam(PG_SLC, SLC_GRID) = 1;
        setSlices(*r.pj, l.sample(), {0, 10}, 99);
        r.farTurn(2, 1);   // something to undo
        const std::string before = r.toast();
        r.sv.now += 100;
        r.ui->tick();
        const SliceMap* m = findSlices(*r.pj, l.sample());
        ok(m && m->frames == r.lib->items[l.sample()].length && m->count == 4, "a lane off screen is cut again too");
        r.pj->slices[0].s[1].pitch = 3;
        r.sv.now += 100;
        r.ui->tick();
        ok(r.pj->slices[0].s[1].pitch == 3, "and then left alone");
    }
    {   // PRISM starts at its own level, the sampler on a sample for the lane's role
        Rig r;
        Sound& so = r.pj->sounds[8];
        int want = -1;
        for (int i = 0; i < r.lib->count && want < 0; ++i)
            if (i > 0 && r.lib->items[i].role) want = i;
        if (want < 0) {
            want = r.lib->count - 1;
            r.lib->items[want].role = (uint8_t)Role::Perc;
        }
        const uint8_t role = r.lib->items[want].role;
        for (int i = 0; i < want; ++i)
            if (r.lib->items[i].role == role) want = i;
        so.role = role;
        so.trim = 77;
        static_cast<Panel&>(*r.ui).switchEngine(8, core::unit::Sampler);
        ok(r.lane(8).sample() == want && so.trim != 77,
           "a new sampler lane plays the first sample of its role, at a start level");
        so.trim = 77;
        static_cast<Panel&>(*r.ui).switchEngine(8, core::unit::Prism);
        Sound bare;
        makeSound(bare, core::unit::Prism, engines::paramsOf);
        ok(so.engine == core::unit::Prism && so.trim < 0 && memcmp(so.params, bare.params, sizeof so.params) != 0,
           "and a new synth lane PRISM's start");
    }
    {
        Rig r;
        for (int i = 1; i < 5; ++i) {
            r.lib->items[i].cat = r.lib->items[1].cat;
            r.lib->items[i].role = i < 3 ? 0 : (uint8_t)Role::Chord;
        }
        r.ui->layerDown(8);
        r.ui->layerUp(8);
        r.soundKey(Key::Osc1);
        r.lane(8).smpParam(PG_SMP, 0) = 1;
        r.lane(8).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        const auto on = [&] {
            r.sv.now += 5000;
            r.ui->tick();
            r.turn(0, 1);
            return r.lane(8).smpParam(PG_SLC, SLC_MODE);
        };
        ok(on() == SLICE_SYNC && r.lane(8).sample() == 2, "another break plays on in SYNC");
        ok(on() == SLICE_OFF && r.lane(8).sample() == 3,
           "a stab over a break is no longer cut and run on its own clock");
        r.key(Key::SongK);
        ok(r.lane(8).sample() == 2 && r.lane(8).smpParam(PG_SLC, SLC_MODE) == SLICE_SYNC,
           "UNDO brings the break back as it ran");
        on();
        r.lane(8).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        ok(on() == SLICE_SYNC && r.lane(8).sample() == 4,
           "a stab the player runs in SYNC stays so from one to the next");
    }
    for (const bool playing : {false, true}) {   // a kit brings a long loop: the panel cuts it a piece a pass
        Rig r;
        r.tp.playing = playing;
        std::vector<uint32_t> hits;
        for (int i = 0; i < 16; ++i) hits.push_back((uint32_t)i * 13000);
        const std::vector<int16_t> loop = burstLoop(hits, 220500), other = burstLoop({0, 60000, 150000}, 220500);
        const auto brings = [&](int smp, const std::vector<int16_t>& w) {
            r.lib->items[smp].data = w.data();
            r.lib->items[smp].length = (uint32_t)w.size();
            r.lib->items[smp].rate = rate;
            r.lane(7).smpParam(PG_SMP, 0) = (int16_t)smp;
            r.lane(7).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        };
        const auto pass = [&](uint32_t ms) {
            r.sv.now += ms;
            r.ui->tick();
        };
        const auto cuts = [&](int smp) {
            const SliceMap* m = findSlices(*r.pj, smp);
            return m ? (int)m->count : 0;
        };
        const auto passes = [&](int smp) {
            int n = 0;
            for (; n < 40 && !cuts(smp); ++n) pass(n ? 5 : 60);
            return n;
        };
        brings(3, loop);
        const int n = passes(3);
        ok(n >= 5 && n < 10 && cuts(3) == 16,
           "five seconds take a few passes, one after the other: " + std::to_string(n));
        ok(!r.ui->edited(), "and a cut the device makes is no edit of the player's");
        brings(4, loop);
        ok(passes(4) < 10 && r.ui->edited(), "while the player's own, before it, stays one");
        brings(5, loop);
        pass(60);
        pass(5);
        brings(6, other);   // another kit lands in the middle
        ok(passes(6) < 10 && cuts(6) == 3 && !cuts(5), "a sample that comes in the middle gets its own slices");
        brings(5, loop);
        pass(60);
        r.lane(7).smpParam(PG_SLC, SLC_MODE) = SLICE_OFF;
        for (int i = 0; i < 40; ++i) pass(20);
        ok(!cuts(5), "a lane that stops asking gets none");
        r.lane(7).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        pass(60);
        r.ui->refreshSlices();
        ok(cuts(5) == 16, "and a press finishes at once");
    }
    {   // the device's own cut, then changes and a SAVE: UNDO back past all of it is not the song the slot has
        Rig r;
        std::vector<uint32_t> hits;
        for (int i = 0; i < 16; ++i) hits.push_back((uint32_t)i * 13000);
        const std::vector<int16_t> loop = burstLoop(hits, 220500);
        r.lib->items[3].data = loop.data();
        r.lib->items[3].length = (uint32_t)loop.size();
        r.lib->items[3].rate = rate;
        const auto rest = [&] {
            for (int i = 0; i < 100; ++i) {
                r.sv.now += 20;
                r.ui->tick();
            }
        };
        const auto save = [&] {
            r.memory();
            r.shiftKey(Key::Ok);
        };
        save();
        rest();
        const uint16_t bpm = r.pj->bpm;
        r.lane(7).smpParam(PG_SMP, 0) = 3;
        r.lane(7).smpParam(PG_SLC, SLC_MODE) = SLICE_SYNC;
        r.ui->startedOn({0, false});
        r.ui->undoing().start();
        rest();
        ok(findSlices(*r.pj, 3) && !r.ui->edited(), "(cut, and no change)");
        r.ui->undoing().begin(r.sv.now);
        r.pj->bpm = (uint16_t)(bpm + 7);
        r.ui->undoing().name("SPEED", true);
        rest();
        save();
        r.again(Key::Ok, true);
        ok(!r.ui->edited(), "(saved with the change)");
        const auto saved = r.sv.card[0];
        for (int i = 0; i < 3; ++i) {
            r.key(Key::SongK);
            ok(r.pj->bpm == bpm && r.ui->edited(),
               "UNDO past the change: the slot has another song " + std::to_string(i));
            rest();
            ok(r.ui->edited(), "and once it is cut again " + std::to_string(i));
        }
        save();
        ok(r.sv.card[0] != saved && r.sv.before[0] == saved, "SAVE writes this one, and that is the save before");
    }
    {
        Project* p = new Project;
        makeDefaultProject(*p);
        for (int i = 0; i < kSliceMaps; ++i) setSlices(*p, 100 + i, {0, 10}, 100);
        ok(sliceMapFor(*p, 200) != nullptr && sliceMapFor(*p, 200)->sample >= 100, "a map no lane plays can go");
        // step locks: ten sounds are fewer than the maps
        for (int i = 0; i < kSliceMaps; ++i)
            laneEd(*p, 1 + i / 8, 7).st[i % 8].setLock(lockKey(PG_SMP, 0), (int16_t)(100 + i));
        ok(sliceMapFor(*p, 200) == nullptr, "and all sixteen in use are safe");
        SampleSet used;
        Project* q = new Project;
        makeDefaultProject(*q);
        setSlices(*q, 321, {0, 10}, 100);
        samplesUsed(*q, used, kMaxSamples);
        ok(!used[321], "a cut no lane plays does not hold its sample in memory");
        int16_t map[kMaxSamples];
        for (int i = 0; i < kMaxSamples; ++i) map[i] = -1;
        remapSamples(*q, map, kMaxSamples);
        ok(!findSlices(*q, 321), "and has no meaning on another card");
        delete p;
        delete q;
        SliceMap e;
        const std::vector<int16_t> low(1984, 0);
        std::vector<int16_t> slow(1984);
        for (int i = 0; i < 1984; ++i) slow[i] = (int16_t)(20000 * sin(i * 0.002));
        ok(detectSlices(slow.data(), 1984, 44100, 64, 32, e) >= 2, "a short slow wave still cuts");
        bool apart = true;
        for (int i = 1; i < e.count; ++i) apart = apart && e.s[i].start > e.s[i - 1].start;
        ok(apart, "and no two slices share a start");
    }
}

static void testLoops() {
    const uint32_t rate = 44100;
    auto joinError = [](const std::vector<int16_t>& d, uint32_t s, uint32_t e) {
        double jump = fabs((double)d[s] - d[e - 1]), usual = 0;
        for (uint32_t i = s + 1; i < s + 2000 && i < d.size(); ++i)
            usual = std::max(usual, fabs((double)d[i] - d[i - 1]));
        return jump / (usual + 1);
    };
    {   // EQ AMP: a held note, a loop that does not fit its period
        std::vector<int16_t> d(rate * 2);
        for (uint32_t i = 0; i < d.size(); ++i)
            d[i] =
                (int16_t)(12000.0 * sin(2 * M_PI * 196.0 * i / rate) + 6000.0 * sin(2 * M_PI * 394.0 * i / rate + 0.4));
        const uint32_t s0 = 11003, e0 = 70007;
        const double before = joinError(d, s0, e0);
        uint32_t s = 0, e = 0;
        float corr = 0;
        ok(findLoopPoints(d.data(), (uint32_t)d.size(), rate, s0, e0, AUTO_AMP, 32, 0.0, s, e, corr),
           "EQ AMP finds a loop");
        ok(d[s] >= 0 && d[s - 1] < 0 && d[e] >= 0 && d[e - 1] < 0, "on two rising zero crossings");
        ok(joinError(d, s, e) < 1.0 && before > 2.0,
           "and the wave carries on through the join: " + std::to_string(before) + " -> " +
               std::to_string(joinError(d, s, e)));
        ok(fabs((double)s - s0) < rate && fabs((double)e - e0) < rate, "near where it was asked");
        ok(corr > 0.9f, "a held note's two ends are alike: " + std::to_string(corr));
    }
    {   // EQ POWER: noise that swells
        std::vector<int16_t> d(rate * 3);
        uint32_t x = 7;
        for (uint32_t i = 0; i < d.size(); ++i) {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            const double t = (double)i / rate;
            const double env = 0.15 + 0.1 * sin(2 * M_PI * 0.5 * t) + 0.07 * sin(2 * M_PI * 3.3 * t);
            d[i] = (int16_t)(env * ((double)(x >> 16) - 32768.0));
        }
        const uint32_t s0 = rate / 2, e0 = rate * 2 + 3000;
        auto level = [&](uint32_t from, uint32_t n) {
            double a = 0;
            for (uint32_t i = 0; i < n; ++i) a += (double)d[from + i] * d[from + i];
            return 10 * log10(a / n + 1);
        };
        const uint32_t w = rate / 10;
        uint32_t s = 0, e = 0;
        float corr = 1;
        ok(findLoopPoints(d.data(), (uint32_t)d.size(), rate, s0, e0, AUTO_POWER, 64, w, s, e, corr),
           "EQ POWER finds a loop");
        // what fades in, against what fades out
        const double was = fabs(level(s0 - w, w) - level(e0 - w, w)), now = fabs(level(s - w, w) - level(e - w, w));
        ok(now < 1.0 && now < was,
           "the two ends are equally loud: " + std::to_string(was) + " -> " + std::to_string(now) + " dB");
        ok(e > s && e - s > (e0 - s0) / 2, "and the loop stays long");
        ok(corr < 0.4f, "noise's two ends are not alike: " + std::to_string(corr));
    }
    {   // EQ POWER on a held note, and a burst nearby
        std::vector<int16_t> d(rate * 2);
        for (uint32_t i = 0; i < d.size(); ++i) d[i] = (int16_t)(9000.0 * sin(2 * M_PI * 220.0 * i / rate));
        for (uint32_t i = 60400; i < 60900; ++i) d[i] = (int16_t)(d[i] * 3);
        uint32_t s = 0, e = 0;
        float corr = 0;
        ok(findLoopPoints(d.data(), (uint32_t)d.size(), rate, 11003, 60000, AUTO_POWER, 32, 0.0, s, e, corr),
           "EQ POWER with no fade");
        ok(joinError(d, s, e) < 1.2, "the join is in step: " + std::to_string(joinError(d, s, e)));
        ok(!(e > 60300 && e < 61000), "and it stays off the burst: " + std::to_string(e));
    }
    {
        std::vector<int16_t> d(rate * 2);
        for (uint32_t i = 0; i < d.size(); ++i)
            d[i] = (int16_t)(12000.0 * exp(-(double)i / 40000.0) * sin(2 * M_PI * 110.0 * i / rate));
        uint32_t s = 0, e = 0;
        float corr = 0;
        ok(findLoopPoints(d.data(), (uint32_t)d.size(), rate, 0, (uint32_t)d.size() - 1, AUTO_AMP, 32, 0.0, s, e, corr),
           "a whole sample loops");
        ok(s >= 256 && e + 256 <= d.size(),
           "on points it can really compare: " + std::to_string(s) + " " + std::to_string(e));
    }
    {
        std::vector<int16_t> quiet(rate, 0);
        uint32_t s = 0, e = 0;
        float c = 0;
        ok(!findLoopPoints(quiet.data(), rate, rate, 100, 30000, AUTO_AMP, 32, 0.0, s, e, c) && s == 100 && e == 30000,
           "silence leaves EQ AMP's points alone");
        ok(!findLoopPoints(quiet.data(), rate, rate, 100, 30000, AUTO_POWER, 32, 0.0, s, e, c) && s == 100 &&
               e == 30000,
           "and EQ POWER's");
        ok(!findLoopPoints(nullptr, rate, rate, 100, 30000, AUTO_AMP, 32, 0.0, s, e, c), "and no sample");
        ok(!findLoopPoints(quiet.data(), rate, rate, 500, 100, AUTO_AMP, 32, 0.0, s, e, c),
           "and points the wrong way round");
    }
    {
        int16_t sm[8] = {0, 0, 127, 2, 0, 0, 0, 100}, lp[8] = {0, 127, LOOP_PCT, 0, 0, 0, 32, 0};
        LoopRegion r;
        loopRegion(sm, lp, 44100, 44100, r);
        ok(fabs(r.end - 44099) < 1 && fabs(r.fade - r.end * 0.5) < 1, "XFADE at the top in % is half the loop");
        lp[LP_UNIT] = LOOP_MS;
        loopRegion(sm, lp, 441000, 44100, r);
        ok(fabs(r.fade - 88200) < 1, "and in ms two seconds");
        lp[LP_XFADE] = 64;
        loopRegion(sm, lp, 441000, 44100, r);
        ok(r.fade > 44100 * 0.45 && r.fade < 44100 * 0.55,
           "the knob spreads the short fades: 64 is about half a second");
        lp[LP_XFADE] = 127;
        loopRegion(sm, lp, 44100, 44100, r);
        ok(r.fade <= (r.end - r.start) * 0.5 + 1e-9, "never more than half the loop");
        lp[LP_XFADE] = 0;
        lp[LP_SFINE] = 63;
        lp[LP_EFINE] = -63;
        LoopRegion q;
        loopRegion(sm, lp, 127 * 63 * 10, 44100, q);
        ok(fabs(q.start - 630) < 1 && fabs(q.end - (127 * 63 * 10 - 630)) < 1.5,
           "the fine knobs move the points inside one of START's steps");
        lp[LP_SFINE] = -63;
        loopRegion(sm, lp, 44100, 44100, q);
        ok(q.start == 0, "and stop at the sample's ends");
        loopRegion(sm, nullptr, 44100, 44100, q);
        ok(q.fade == 0, "a sample that does not loop has no fade");
    }
    {
        Rig r;
        r.tap(7);
        r.soundKey(Key::Sub);
        ok(r.ui->mode() == Mode::Sound && r.ui->page() == PG_LOOP && r.label(0) == "AUTO" && r.label(1) == "XFADE" &&
               r.label(3) == "CURVE",
           "SUB on a sampler lane opens LOOP");
        ok(r.val(1) == "OFF", "with no fade");
        r.turn(1, 64);
        ok(has(r.val(1), " ms"), "XFADE reads in ms: " + r.val(1));
        r.turn(2, 1);
        ok(has(r.val(1), "%"), "or in %: " + r.val(1));
        ok(r.cell(1).idle, "dim while the sample does not loop");
        r.lane(7).smpParam(PG_SMP, 3) = 2;
        ok(!r.cell(1).idle, "and lit when it does");
        r.turn(0, 2);
        ok(r.lane(7).smpParam(PG_LOOP, LP_AUTO) == AUTO_POWER && r.lane(7).smpParam(PG_LOOP, LP_CURVE) == CURVE_MATCH,
           "EQ POWER takes the curve made for it");
        r.turn(3, -1);
        r.turn(0, 1);
        ok(r.lane(7).smpParam(PG_LOOP, LP_CURVE) == CURVE_LOG, "and a knob already at its end leaves your curve alone");
        r.turn(3, -3);
        r.turn(0, -1);
        ok(r.lane(7).smpParam(PG_LOOP, LP_CURVE) == CURVE_MATCH, "and EQ AMP too: both know how alike the ends are");
        const int smp = r.lane(7).sample();
        const int16_t* sm = r.lane(7).smp[lanePageIndex(PG_SMP)];
        const int16_t* lp = r.lane(7).smp[lanePageIndex(PG_LOOP)];
        r.sv.now += 60;
        r.ui->tick();
        ok(!findLoopFit(*r.pj, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp), loopInKey(sm, lp)),
           "the search waits for the knobs to stop");
        r.sv.now += 300;
        r.ui->tick();
        const LoopFit* f =
            findLoopFit(*r.pj, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp), loopInKey(sm, lp));
        ok(f && f->end > f->start && f->frames == r.lib->items[smp].length, "then it finds the points");
        uint32_t s = 0, e = 0;
        double x = 0, lap = 0;
        ok(r.ui->shownLoop(s, e, x, lap, lp[LP_XFADE], smp) && s == f->start && e == f->end,
           "and the screen shows them");
        ok(!r.ui->shownLoop(s, e, x, lap, lp[LP_XFADE], smp + 1), "but not on a sample a step has locked instead");
        r.turn(6, 4);
        r.sv.now += 300;
        r.ui->tick();
        ok(findLoopFit(*r.pj, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp), loopInKey(sm, lp)),
           "SEARCH looks again");
        r.home();
        r.tap(7);
        r.soundKey(Key::Sub);
        r.turn(1, 5);
        r.home();
        Project* out = new Project;
        Project* scratch = new Project;
        MemSink sink;
        ok(writeProject(*r.pj, sink), "write loop points");
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out) &&
               findLoopFit(*out, smp, sm[1], sm[2], lp[LP_AUTO], lp[LP_SEARCH], loopFadeKey(lp), loopInKey(sm, lp)),
           "they come back from the card");
        delete out;
        delete scratch;
    }
    {
        Project* p = new Project;
        makeDefaultProject(*p);
        for (int i = 0; i < kLoopFits; ++i) {
            LoopFit* f = loopFitFor(*p);
            f->sample = (int16_t)(200 + i);
            f->frames = 100;
            f->start = 1;
            f->end = 2;
        }
        ok(loopFitFor(*p) != nullptr, "an entry no lane asks for can go");
        // a search must not throw out an entry somebody asks for: they would chase each other for ever
        for (int i = 0; i < kSounds; ++i) {
            partEd(*p, i).type = PT_SAMPLER;
            auto l = laneEd(*p, 0, i);
            l.smpParam(PG_SMP, 0) = (int16_t)(200 + i);
            p->loops[i].wantS = l.smpParam(PG_SMP, 1);
            p->loops[i].wantE = l.smpParam(PG_SMP, 2);
            p->loops[i].algo = (uint8_t)l.smpParam(PG_LOOP, LP_AUTO);
            p->loops[i].search = (uint8_t)l.smpParam(PG_LOOP, LP_SEARCH);
            p->loops[i].fadeKey = loopFadeKey(l.smp[lanePageIndex(PG_LOOP)]);
        }
        const LoopFit* f = loopFitFor(*p);
        ok(f && f - p->loops >= kSounds,
           "with every sound asking, the entry it gives is one none asks for (ten sounds, thirty-two entries)");
        p->loops[3].end = 500;
        sanitize(*p);
        ok(p->loops[3].sample == -1, "a damaged entry is dropped");
        int16_t map[kMaxSamples];
        for (int i = 0; i < kMaxSamples; ++i) map[i] = -1;
        map[200] = 7;
        remapSamples(*p, map, kMaxSamples);
        ok(p->loops[0].sample == 7 && p->loops[1].sample == -1, "numbers follow the card, and one that is gone goes");
        delete p;
    }
}

// The song is kept beside a recorder that waits or has a take undecided on; not while a take runs.
static void testKeptBesideATake() {
    for (const uint8_t state : {REC_IDLE, REC_ARMED, REC_TAKING, REC_DONE}) {
        Rig r;
        r.sv.recOn = true;
        const auto rest = [&] {
            for (int t = 0; t < 150; ++t) {
                r.sv.now += 20;
                r.ui->tick();
            }
        };
        rest();
        const int kept = r.sv.keeps;
        r.turn(1, 1);
        r.shiftKey(Key::Rec);
        r.sv.recNow.state = state;
        rest();
        ok((r.sv.keeps > kept) == (state != REC_TAKING),
           "recorder " + std::to_string(state) + ": the work is kept unless a take runs, " +
               std::to_string(r.sv.keeps - kept) + " times");
        r.sv.recNow.state = REC_DONE;
        rest();
        ok(r.sv.keeps > kept, "and once the take is over it is, from " + std::to_string(state));
    }
}

static void testRecord() {
    {
        Rig r;
        r.shiftKey(Key::Rec);
        ok(r.ui->mode() == Mode::Play && has(r.toast(), "DEVICE ONLY"), "REC says so where there is no recorder");
    }
    Rig r;
    r.sv.recOn = true;
    r.tap(7);
    r.shiftKey(Key::Rec);
    ok(r.ui->mode() == Mode::Record && r.sv.recListening, "REC opens the screen and the input");
    {   // goBack is not setMode
        Rig g;
        g.sv.recOn = true;
        g.shiftKey(Key::Rec);
        g.key(Key::Rec);
        ok(g.sv.recListening, "a take runs");
        g.key(Key::Lane);
        ok(g.ui->mode() == Mode::Play && !g.sv.recListening,
           "the LANE key leaves the REC screen properly: no take runs on out of sight");
        g.shiftKey(Key::Rec);
        ok(g.sv.recListening, "REC opens it again");
        g.key(Key::Mixer);
        ok(g.ui->mode() == Mode::Mixer && !g.sv.recListening, "another screen closes the input");
        g.shiftKey(Key::Rec);
        ok(g.ui->mode() == Mode::Record && g.sv.recListening, "and back on the REC screen the input is open again");
    }
    ok(r.label(0) == "HEARS" && r.label(3) == "THRESHOLD" && r.label(6) == "AUTO STOP" && r.label(7) == "BARS",
       "with its knobs");
    r.turn(0, 200);
    ok(r.sv.recFrom == REC_FOLLY && r.val(0) == "FOLLY", "HEARS reaches the recorder: what Folly plays");
    r.turn(0, -200);
    r.turn(1, 4);
    ok(r.ui->project().lineGain == 4 && r.val(1) == "+6.0 dB", "GAIN in 1.5 dB steps");
    ok(r.ui->recSettings().autoCapture == 1 && r.val(3) == "-30 dB",
       "THRESHOLD starts at a level, so a take begins with its sound");
    r.turn(3, -6);
    ok(r.ui->recSettings().thresholdDb == -36, "THRESHOLD in dB");
    r.turn(3, -100);
    ok(!r.ui->recSettings().autoCapture && r.val(3) == "BY HAND", "and BY HAND under the lowest");
    r.turn(3, 25);
    r.key(Key::Rec);
    ok(r.sv.recNow.state == REC_ARMED && r.sv.recAsked.autoCapture == 1 && r.sv.recAsked.thresholdDb == -36,
       "REC arms it with the threshold");
    r.key(Key::Rec);
    ok(r.sv.recNow.state == REC_IDLE, "REC again gives up the wait");
    r.key(Key::Rec);
    r.sv.recNow.state = REC_TAKING;
    r.sv.now += 100;
    r.ui->tick();
    ok(has(r.toast(), "RECORDING"), "it says when the sound came");
    r.key(Key::Rec);
    ok(r.sv.recNow.state == REC_DONE, "REC ends the take");
    r.sv.now += 100;
    r.ui->tick();
    ok(!has(r.toast(), "TAKE"), "and no message lies over the line that says what each key does now: " + r.toast());
    r.key(Key::Rec);
    ok(r.sv.recNow.state == REC_DONE && has(r.toast(), " AGAIN DROPS"),
       "REC on a finished take asks first: it may have stopped by itself");
    const int was = r.lane(7).sample();
    r.key(Key::Ok);
    ok(r.sv.recKeeps == 1 && r.lane(7).sample() == r.sv.recNext, "OK puts the take on the lane");
    r.key(Key::SongK);
    ok(r.lane(7).sample() == was, "and UNDO takes it off");
    r.home();
    r.tap(0);
    const Sound synth = r.pj->sounds[0];
    ok(synth.engine == core::unit::Prism, "lane 1 has a synth");
    for (const bool ok_ : {true, false}) {
        r.shiftKey(Key::Rec);
        r.key(Key::Rec);
        r.sv.recNow.state = REC_DONE;
        r.sv.now += 100;
        r.ui->tick();
        if (!ok_) {
            r.home();
            ok(r.pj->sounds[0].engine == core::unit::Prism && has(r.toast(), "KEPT IN REC"),
               "walking off keeps the take and leaves the lane alone: " + r.toast());
            break;
        }
        r.key(Key::Ok);
        ok(r.pj->sounds[0].engine == core::unit::Sampler && r.lane(0).sample() == r.sv.recNext &&
               has(r.toast(), "> LANE 1"),
           "three bars puts a take on a synth lane too, as the screen says: " + r.toast());
        r.key(Key::SongK);
        ok(!memcmp(&r.pj->sounds[0], &synth, sizeof synth), "one UNDO brings the synth back");
    }
    r.tap(7);
    r.shiftKey(Key::Rec);
    r.sv.recKeeps = 1;
    r.ui->turn(3, -100);
    r.key(Key::Rec);
    ok(r.sv.recNow.state == REC_TAKING, "BY HAND it starts at once");
    r.key(Key::Rec);
    r.key(Key::Clear);
    ok(!r.sv.recDrops && has(r.toast(), "AGAIN DROPS TAKE"), "CLEAR asks: " + r.toast());
    r.key(Key::Clear);
    ok(r.sv.recDrops == 1 && r.sv.recNow.state == REC_IDLE, "- drops a take");
    r.key(Key::Rec);
    r.key(Key::Rec);
    r.key(Key::Rec);
    r.key(Key::Rec);
    ok(r.sv.recDrops == 2 && r.sv.recNow.state == REC_TAKING, "REC on a finished take goes again");
    r.home();
    ok(r.sv.recKeeps == 2 && !r.sv.recListening, "walking off keeps what was recorded, and closes the input");
    r.sv.recRoom = false;
    r.shiftKey(Key::Rec);
    r.key(Key::Rec);
    ok(has(r.toast(), "NO ROOM FOR TAKES"), "with no memory it says so");
    r.home();
}

// A card's 2,500 samples in two moves
// FILES on SOUNDS
static void testFiles() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(8);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    r.sv.moreFiles = {"A/one.wav", "A/Two.wav", "A/more.txt", "b/deep/x.wav", "Sample/Mine/Own.wav", "zed.wav"};
    const Dig& d = r.ui->browse().dig();
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto at = [&] { return d.count() ? std::string(d.name(d.row())) : std::string("-"); };
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    ok(d.count() == 4 && at() == "A" && r.val(0) == "FILES" && r.val(1) == "THE CARD",
       "FILES is the last stop left: the card's root");
    r.key(Key::Right);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(at() == "zed.wav", "folders come first");
    r.turn(1, 1);
    pass(20);
    ok(has(r.toast(), "NOT A FOLDER") && r.sv.auditions.size() == 1, "a file is no folder, and is heard");
    r.turn(4, -9);
    pass(20);
    r.turn(1, 1);
    pass(20);
    ok(at() == "more.txt" && r.val(1) == "A" && d.kind(0) == FileKind::Folder, "FOLDER to the right opens it");
    const size_t heard = r.sv.auditions.size();
    r.key(Key::Ok);
    ok(has(r.toast(), "NOT A WAV") && r.sv.auditions.size() == heard, "what is no WAV does nothing");
    r.key(Key::Right);
    r.key(Key::Right);
    pass(10);
    ok(at() == "Two.wav" && r.sv.auditions.size() > heard, "a file rested on is heard");
    const int listed = r.lib->count;
    r.key(Key::Right);
    ok(has(r.toast(), "LAST"), "the end says so");
    const std::unique_ptr<Project> was(new Project(*r.pj));
    const UnitId engine = r.pj->sounds[2].engine;
    r.key(Key::Ok);
    char key[64];
    r.lib->keyOf(r.pj->sounds[2].params[0], key, sizeof key);
    ok(engine != core::unit::Sampler && r.pj->sounds[2].engine == core::unit::Sampler && !strcmp(key, "/A/Two.wav") &&
           r.lib->count == listed + 1 && at() == "Two.wav",
       "three bars puts it on a synth lane, and the page stays");
    pass(3);
    r.key(Key::SongK);
    ok(!memcmp((const void*)r.pj, (const void*)was.get(), sizeof(Project)), "one UNDO takes it all back");
    r.key(Key::Ok);
    pass(3);
    ok(r.lib->count == listed + 1, "a second time lists nothing");
    r.turn(1, -1);
    pass(20);
    ok(at() == "A" && r.val(1) == "THE CARD", "FOLDER to the left goes up, onto the folder it left");
    r.turn(1, -1);
    ok(has(r.toast(), "NO FOLDER ABOVE"), "the root is the top");
    r.turn(3, 1);
    pass(3);
    ok(at() == "b", "LETTER goes to the next one");
    r.key(Key::Ok);
    pass(20);
    ok(at() == "deep", "three bars opens a folder");
    r.home();
    pass(3);
    ok(d.state() == Dig::State::Shut, "gone from the page, the rows go");
    r.sv.pulled = true;
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    ok(d.state() == Dig::State::NoCard, "no card");
    r.key(Key::Ok);
    r.sv.pulled = false;
    ++r.sv.cardStarts;
    pass(3);
    ok(at() == "deep" && r.val(1) == "b", "the card is back: the same folder, the same row");
    r.sv.moreFiles = {"zed.wav"};
    ++r.sv.cardStarts;
    pass(3);
    ok(at() == "zed.wav" && r.val(1) == "THE CARD", "another card opens at its root");
    r.turn(0, 1);
    ok(r.ui->browseKits(), "KITS is the next stop");
}

// EXPORT's TO SHARE, and the song opened from FILES
static void testSongPack() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(32);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    r.sv.withKits();
    r.sv.moreFiles = {"A/kick.wav", "B/KICK.wav", "B/kick #2.wav", "Sample/C/snare.wav"};
    static Rig* card;
    card = &r;
    r.lib->onCard = [](const char* path) {
        for (const std::string& s : card->sv.moreFiles)
            if (!strcasecmp(s.c_str(), path + (*path == '/'))) return true;
        return false;
    };
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto there = [&](const char* path) {
        for (const std::string& s : r.sv.moreFiles)
            if (s == path) return true;
        return false;
    };
    const auto keyOf = [&](int lane) {
        char key[kSamplePathMax];
        r.lib->keyOf(r.pj->sounds[lane].params[0], key, sizeof key);
        return std::string(key);
    };
    int lane = 0;
    for (const char* file : {"A/kick.wav", "B/KICK.wav", "B/kick #2.wav", "Sample/C/snare.wav"}) {
        r.pj->sounds[lane].engine = core::unit::Sampler;
        r.pj->sounds[lane++].params[0] = (int16_t)r.lib->fileAt(file, true);
    }
    r.pj->sounds[4].engine = core::unit::Sampler;
    r.pj->sounds[4].params[0] = (int16_t)r.lib->addMissing("/A/lost.wav");
    strcpy(r.pj->name, "PAPER TRAM");
    const std::string shipped = r.lib->items[0].path ? r.lib->items[0].path : "@";
    r.pj->sounds[5].engine = core::unit::Sampler;
    r.pj->sounds[5].params[0] = 0;
    r.sv.copyPieces = 5;

    r.memory();
    r.turn(4, kFactoryProjects + kCardSlots);
    r.turn(6, 5);
    r.key(Key::Ok);
    ok(r.ui->exporting() && !r.sv.exportCalls, "a pack goes, and not to the exporter");
    pass(8);
    ok(r.ui->exportStatus().percent > 0 && r.ui->exporting(), "it says how far");
    r.key(Key::Stop);
    pass(3);
    ok(!r.ui->exporting() && has(r.toast(), "EXPORT STOPPED") && r.sv.moreFiles.size() == 4,
       "stopped: nothing of it stays: " + r.toast() + " " + std::to_string(r.sv.moreFiles.size()));

    r.key(Key::Ok);
    pass(60);
    ok(!r.ui->exporting() && r.toast() == "PACKED, 1 SAMPLE MISSING", "it ends, and says what it lacks: " + r.toast());
    ok(there("Sample/PAPER TRAM/kick.wav") && there("Sample/PAPER TRAM/KICK #2.wav") &&
           there("Sample/PAPER TRAM/kick #2 #1.wav") && there("Sample/PAPER TRAM/snare.wav") &&
           there("Sample/PAPER TRAM/PAPER TRAM.DBP"),
       "files of one name get numbers");
    ok(keyOf(0) == "/A/kick.wav" && keyOf(3) == "C/snare.wav",
       "the song in hand keeps its own: " + keyOf(0) + keyOf(3));

    // a second pack takes another folder
    r.pj->sounds[6].engine = core::unit::Sampler;
    r.pj->sounds[6].params[0] = (int16_t)r.lib->addMissing("/A/lost too.wav");
    r.key(Key::Ok);
    pass(60);
    ok(r.toast() == "PACKED, 2 SAMPLES MISSING", "two: " + r.toast());
    ok(there("Sample/PAPER TRAM 2/PAPER TRAM 2.DBP"), "never into one that is there");

    // a WAV that went from the card unseen is one more that is missing, and the rest goes
    const std::vector<std::string> all = r.sv.moreFiles;
    r.sv.moreFiles.erase(std::find(r.sv.moreFiles.begin(), r.sv.moreFiles.end(), "Sample/C/snare.wav"));
    r.key(Key::Ok);
    pass(60);
    ok(!r.ui->exporting() && r.toast() == "PACKED, 3 SAMPLES MISSING" &&
           there("Sample/PAPER TRAM 3/PAPER TRAM 3.DBP") && there("Sample/PAPER TRAM 3/kick.wav") &&
           !there("Sample/PAPER TRAM 3/snare.wav"),
       "it is counted, and the others are packed: " + r.toast());
    r.sv.moreFiles = all;

    // a kit that waits for its bar lands before the pack begins
    const size_t had = r.sv.moreFiles.size();
    ++r.tp.kit.posted;
    r.key(Key::Ok);
    pass(60);
    ok(r.ui->exporting() && r.sv.moreFiles.size() == had, "a kit on its way: the pack waits for it");
    r.tp.kit.landed = r.tp.kit.posted;
    pass(60);
    ok(!r.ui->exporting() && r.sv.moreFiles.size() > had, "and goes when it has landed: " + r.toast());
    r.sv.moreFiles = all;

    // on another song, opened from FILES
    r.pj->sounds[0].params[0] = 0;
    strcpy(r.pj->name, "OTHER");
    r.home();
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    const Dig& d = r.ui->browse().dig();
    const auto into = [&](const char* name) {
        for (int i = 0; i < 40; ++i) r.key(Key::Left);
        for (int i = 0; i < 40 && strcmp(d.name(d.row()), name); ++i) r.key(Key::Right);
        r.key(Key::Ok);
        pass(3);
    };
    into("Sample");
    into("PAPER TRAM");
    into("PAPER TRAM.DBP");
    ok(!strcmp(r.pj->name, "PAPER TRAM") && r.ui->loadedSlot() == kFileRow, "FILES opens it: " + r.toast());
    ok(keyOf(0) == "PAPER TRAM/kick.wav" && keyOf(1) == "PAPER TRAM/KICK #2.wav" &&
           keyOf(2) == "PAPER TRAM/kick #2 #1.wav" && keyOf(3) == "PAPER TRAM/snare.wav",
       "and it plays what lies beside it: " + keyOf(0) + " " + keyOf(1) + " " + keyOf(2) + " " + keyOf(3));
    ok(keyOf(4) == "/A/lost.wav", "a missing one keeps its name: " + keyOf(4));
    ok(keyOf(5) == shipped || shipped == "@", "FOLLY's own is only named: " + keyOf(5));
    r.memory();
    ok(r.ui->slot() >= kDemoRow, "PROJECTS opens on a tape that is there");
    r.undoes();
    ok(!strcmp(r.pj->name, "OTHER"), "UNDO has the song before");

    // a kit from the card is not in the pack: it says which
    r.pj->rowLen = 1;
    r.pj->row[0].kit = kSlotKitNamed;
    strcpy(r.pj->rowKits[0], "MY KIT");
    r.memory();
    r.turn(4, 99);
    r.turn(6, 5);
    r.key(Key::Ok);
    ok(!r.ui->exporting() && has(r.toast(), "IT USES KIT MY KIT"), "a song with a card kit: " + r.toast());
    setSampleLib(nullptr);
}

// FILES moves: C takes a file, P names it in another folder, and the old one stays while anything plays it
static void testFilesMove() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(16);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    r.sv.withKits();
    r.sv.moreFiles = {"A/one.wav", "A/two.wav", "B/zz.txt", "FOLLY/SAMPLES/x.wav", "top.wav"};
    static Rig* card;
    card = &r;
    r.lib->onCard = [](const char* path) {
        for (const std::string& s : card->sv.moreFiles)
            if (!strcasecmp(s.c_str(), path + (*path == '/'))) return true;
        return false;
    };
    const Dig& d = r.ui->browse().dig();
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto at = [&] { return d.count() ? std::string(d.name(d.row())) : std::string("-"); };
    const auto users = [&] {
        Str<32> s;
        d.users(s);
        return std::string(s.c_str());
    };
    const auto there = [&](const char* path) {
        for (const std::string& s : r.sv.moreFiles)
            if (s == path) return true;
        return false;
    };
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    r.marked(Key::Paste);
    ok(has(r.toast(), "NO FILE IN HAND"), "nothing in hand: " + r.toast());
    r.marked(Key::Copy);
    ok(has(r.toast(), "NOT A WAV"), "a folder can't be moved");
    r.key(Key::Ok);
    pass(3);
    r.key(Key::Right);
    pass(20);
    r.marked(Key::Copy);
    ok(at() == "two.wav" && has(r.toast(), "two.wav IN HAND") && !strcmp(d.inHand(), "A/two.wav"),
       "C and three bars takes it");
    r.turn(1, -1);
    pass(20);
    r.key(Key::Right);
    r.key(Key::Ok);
    pass(20);
    ok(at() == "zz.txt" && r.val(1) == "B", "in another folder");
    r.marked(Key::Paste);
    ok(d.naming() && r.val(1) == "1/4" && r.val(2) == "t" && r.val(3) == "ITS OWN" && r.val(6) == "MOVES IT",
       "P and three bars asks its name: " + r.val(1) + r.val(2));
    r.key(Key::Left);
    ok(!d.naming() && d.inHand()[0] && at() == "zz.txt", "a row key lets go of the name, not of the file");
    r.marked(Key::Paste);
    r.turn(3, 1);
    const std::string made = d.newName();
    r.turn(3, -1);
    ok(made.find(' ') != std::string::npos && !strcmp(d.newName(), "two"), "NAME makes one up, and goes back: " + made);
    r.turn(2, 1);
    r.turn(1, 9);
    r.turn(2, 1);
    ok(!strcmp(d.newName(), "uwoA"), std::string("CHARACTER types: ") + d.newName());
    r.sv.copyPieces = 30;
    r.key(Key::Ok);
    ok(!d.naming() && d.moving() == 0 && has(r.toast(), "MOVING IT") && !there("B/uwoA.wav"), "on its way");
    r.marked(Key::Copy);
    ok(has(r.toast(), "MOVING IT"), "one at a time");
    r.key(Key::Left);
    pass(40);
    ok(d.moving() < 0 && at() == ".." && has(r.toast(), "uwoA.wav MOVED") && there("B/uwoA.wav") &&
           !there("A/two.wav") && !d.inHand()[0] && users().empty(),
       "moved, the old one is gone, and the cursor stays where it was turned to: " + at() + " " + r.toast());
    r.key(Key::Right);
    ok(at() == "uwoA.wav", "(on it)");
    pass(20);

    r.sv.copyPieces = 3;

    // the song plays it: it takes the new place, UNDO too, and the old file stays
    r.key(Key::Ok);
    pass(3);
    const int sample = r.pj->sounds[2].params[0];
    r.marked(Key::Copy);
    r.marked(Key::Paste);
    r.key(Key::Ok);
    pass(10);
    ok(has(r.toast(), "NAME IS TAKEN HERE") && d.moving() < 0 && !strcmp(d.inHand(), "B/uwoA.wav"),
       "a taken name: " + r.toast());
    r.marked(Key::Paste);
    r.turn(2, 1);
    r.key(Key::Ok);
    pass(40);
    char key[64];
    r.lib->keyOf(r.pj->sounds[2].params[0], key, sizeof key);
    ok(there("B/uwoA.wav") && there("B/vwoA.wav") && r.pj->sounds[2].params[0] == sample && !strcmp(key, "/B/vwoA.wav"),
       std::string("the song has the new one: ") + key);
    ok(has(r.toast(), "OLD ONE KEPT") && at() == "vwoA.wav" && users() == "THIS SONG",
       "and says who keeps the old: " + users());
    const int old = r.lib->find("/B/uwoA.wav");
    ok(old >= 0 && old != sample && !r.lib->items[old].gone, "the old one is listed anew");

    // another song names it, and the page is left meanwhile
    r.sv.songUses.assign(3, app::SongUse());
    strcpy(r.sv.songUses[1].name, "PAPER TRAM");
    r.sv.songUses[1].uses = true;
    r.key(Key::Left);
    pass(3);
    ok(at() == "uwoA.wav" && users().empty(), "on another row nothing is said: " + at());
    r.marked(Key::Copy);
    r.turn(1, -1);
    pass(20);
    r.marked(Key::Paste);
    r.key(Key::Ok);
    r.home();
    pass(40);
    ok(d.moving() < 0 && there("uwoA.wav") && there("B/uwoA.wav"), "it goes on without the page");
    // the card is out half way: nothing is lost, and the file stays in hand
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(20);
    for (int i = 0; i < 9 && at() != "top.wav"; ++i) r.key(Key::Right);
    pass(20);
    r.marked(Key::Copy);
    r.marked(Key::Paste);
    r.turn(2, 1);
    r.key(Key::Ok);
    r.sv.pulled = true;
    pass(5);
    ok(d.moving() < 0 && there("top.wav") && !there("uop.wav") && !strcmp(d.inHand(), "top.wav"),
       "the card out: it stays");
    r.sv.pulled = false;
    ++r.sv.cardStarts;
    pass(5);
    for (int i = 0; i < 9; ++i) r.key(Key::Left);
    for (int i = 0; i < 9 && at() != "FOLLY"; ++i) r.key(Key::Right);
    r.key(Key::Ok);
    pass(20);
    r.marked(Key::Paste);
    ok(has(r.toast(), "FOLLY'S OWN FOLDER") && !d.naming(), "nothing goes into FOLLY: " + r.toast());
    setSampleLib(nullptr);
}

// What comes between a file and its new name: 0 it is put on a lane and saved, 1 DEMO, 2 a deleted file had the name, 3
// another card
static void testFilesMoveMeets(int what) {
    Rig r;
    static std::vector<std::string> room;
    room.clear();
    room.reserve(16);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    r.sv.withKits();
    r.sv.moreFiles = {"A/one.wav", "A/two.wav", "B/three.wav"};
    static Rig* card;
    card = &r;
    r.lib->onCard = [](const char* path) {
        for (const std::string& s : card->sv.moreFiles)
            if (!strcasecmp(s.c_str(), path + (*path == '/'))) return true;
        return false;
    };
    const Dig& d = r.ui->browse().dig();
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto there = [&](const char* path) {
        for (const std::string& s : r.sv.moreFiles)
            if (s == path) return true;
        return false;
    };
    const auto keyOf = [&](const Project& pj) {
        char k[96] = "";
        r.lib->keyOf(pj.sounds[2].params[0], k, sizeof k);
        return std::string(k);
    };
    const auto on = [&](const char* name) {
        for (int i = 0; i < 9; ++i) r.key(Key::Left);
        for (int i = 0; i < 9 && strcmp(d.name(d.row()), name); ++i) r.key(Key::Right);
        pass(20);
    };
    const auto rename = [&](int pieces) {   // to uwo.wav
        r.sv.copyPieces = pieces;
        r.marked(Key::Copy);
        r.marked(Key::Paste);
        r.turn(2, 1);
        r.key(Key::Ok);
    };
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    r.key(Key::Ok);
    pass(3);
    on("two.wav");
    static Project kept;
    if (what == 0) {
        r.sv.songUses.assign(3, app::SongUse());
        rename(200);
        pass(60);
        r.key(Key::Ok);
        pass(3);
        kept = *r.pj;
        const std::string was = keyOf(kept);
        r.sv.songUses[0].uses = true;
        makeDemo(*r.pj);
        r.ui->undoing().start();
        pass(300);
        ok(was == "/A/two.wav" && there("A/uwo.wav") && there("A/two.wav") && d.moving() < 0,
           "a song saved while it was copied keeps its file: " + was);
    } else if (what == 1) {
        strcpy(r.pj->name, "MY SONG");
        r.pj->bpm = 77;
        r.ui->undoing().start();
        rename(100000);
        r.home();
        pass(60);
        kept = *r.pj;
        ok(r.ui->startShow(), "(DEMO starts)");
        for (int i = 0; i < 3000 && !r.tp.playing; ++i) pass(1);
        r.sv.copyPieces = 1;
        pass(50);
        ok(r.tp.playing && !memcmp(&kept, &r.sv.draft(), sizeof kept), "the song that waits behind DEMO is whole");
        ok(there("A/two.wav"), "and nothing goes while it plays");
        r.key(Key::Play);
        pass(60);
        ok(!strcmp(r.pj->name, "MY SONG") && r.pj->bpm == 77 && there("A/uwo.wav") && !there("A/two.wav"),
           std::string("then the song is back, and the file has moved: ") + r.pj->name);
    } else if (what == 2) {
        r.key(Key::Ok);
        pass(3);
        on("one.wav");
        r.key(Key::Ok);
        pass(3);
        r.sv.sampleAt("A/uwo.wav", true);
        r.lib->items[r.lib->find("/A/uwo.wav")].gone = 1;
        on("two.wav");
        rename(3);
        pass(60);
        r.home();
        r.key(Key::SongK);
        pass(3);
        const std::string k = keyOf(*r.pj);
        ok(k.size() > 1 && there(k.c_str() + 1) && !r.lib->items[r.pj->sounds[2].params[0]].gone,
           "UNDO finds its file under a name a deleted one had: " + k);
    } else if (what == 4) {
        rename(1000);
        pass(5);
        r.memory();
        r.turn(4, kFactoryProjects + kCardSlots);
        r.turn(6, 5);
        r.key(Key::Ok);
        ok(d.moving() >= 0 && !r.ui->exporting() && has(r.toast(), "MOVING IT"),
           "no pack while a file is copied, as the card makes one copy at a time: " + r.toast());
    } else {
        r.sv.songUses.assign(300, app::SongUse());
        rename(3);
        pass(50);
        ok(there("A/uwo.wav") && d.moving() >= 0, "(copied, the songs are asked)");
        r.sv.moreFiles = {"A/two.wav"};
        ++r.sv.cardStarts;
        r.sv.songUses.assign(300, app::SongUse());
        pass(600);
        ok(there("A/two.wav") && d.moving() < 0, "another card keeps its own file of that name");
    }
    setSampleLib(nullptr);
}

// A sound on trial on SOUNDS: UNDO ends the trial and no more, and says what is back. One that was kept is UNDO's own.
static void testUndoOnTrial() {
    const auto pass = [](Rig& r) {
        r.sv.now += 300;
        r.ui->tick();
    };
    const auto song = [](const Rig& r) { return std::make_unique<Project>(*r.pj); };
    const auto same = [](const Project& a, const Rig& r) { return !memcmp(&a, r.pj, sizeof a); };
    const auto heard = [](const Rig& r) { return (int)(r.sv.previews.size() + r.sv.trials.size()); };
    constexpr int kLane = 0;
    for (const bool smp : {true, false}) {
        const std::string who = smp ? "a sampler lane: " : "a synth lane: ";
        Rig r;
        r.sv.lib = r.lib;
        if (smp) {
            r.pj->sounds[kLane].engine = core::unit::Sampler;
            r.pj->sounds[kLane].params[0] = 2;
        }
        r.tap(kLane);
        r.tp.playing = true;
        r.home();
        const auto start = song(r);
        r.turn(0, 6);
        pass(r);
        const auto turned = song(r);
        ok(turned->bpm != start->bpm, who + "(TEMPO is the last thing done)");
        const std::string back = std::string(smp ? r.lib->items[2].name
                                                 : soundName(start->sounds[kLane].engine, start->sounds[kLane].preset,
                                                             start->sounds[kLane].role)) +
            " > LANE 1";
        r.key(Key::PartK);
        pass(r);
        const bool down = r.ui->browseIdx() + 1 < r.ui->browseCount();
        const Key there = down ? Key::Right : Key::Left, home = down ? Key::Left : Key::Right;
        r.key(there);
        pass(r);
        ok(heard(r) == 1 && !r.sv.previewsOver && same(*turned, r), who + "it plays, and the song has its own");
        r.key(Key::SongK);
        const std::string said = r.toast();
        ok(said == back, who + "UNDO says what is back: " + said + ", not " + back);
        pass(r);
        ok(r.sv.previewsOver == 1 && same(*turned, r) && !has(r.toast(), "NOT KEPT"),
           who + "the trial is over, and the TEMPO stays: " + r.toast());
        r.key(Key::SongK);
        ok(same(*start, r) && has(r.toast(), "UNDONE: TEMPO"), who + "the next UNDO is the song's: " + r.toast());

        // before it is heard
        r.key(home);
        pass(r);
        r.key(Key::Right);
        r.key(Key::Left);
        const int before = heard(r);
        r.key(there);
        r.key(Key::SongK);
        pass(r);
        ok(heard(r) == before && same(*start, r) && has(r.toast(), "> LANE 1"),
           who + "ended before it is heard, it never is: " + r.toast());

        // kept: nothing is on trial, and UNDO takes the sound back
        r.key(home);
        pass(r);
        r.key(there);
        pass(r);
        r.key(Key::Ok);
        pass(r);
        ok(!same(*start, r), who + "kept: " + r.toast());
        r.key(home);
        pass(r);
        r.key(there);
        pass(r);
        r.key(Key::SongK);
        ok(same(*start, r) && has(r.toast(), "UNDONE"),
           who + "with the lane's own under the cursor UNDO takes the kept sound back: " + r.toast());
    }
    {   // VARY of the lane's own sound is a trial too
        Rig r;
        const auto start = song(r);
        r.tap(kLane);
        r.key(Key::PartK);
        r.ui->keyDown(Key::Spare);
        r.turn(7, 7);
        pass(r);
        r.ui->keyUp(Key::Spare);
        ok(r.ui->browse().varied(), "(varied)");
        r.key(Key::SongK);
        pass(r);
        ok(!r.ui->browse().varied() && r.sv.previewsOver && same(*start, r) && has(r.toast(), "> LANE 1"),
           "UNDO ends VARY's trial: " + r.toast());
    }
}

// FILES deletes a WAV: the saved songs' tapes are asked again. A path no song can hold is called that by every key.
static void testFilesTellTapes() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(8);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    r.sv.withKits();
    const std::string deep(200, 'D'), longest = deep + "/" + std::string(60, 'w') + ".wav";
    r.sv.moreFiles = {"one.wav", longest};
    const Dig& d = r.ui->browse().dig();
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto files = [&] {
        r.key(Key::PartK);
        for (int i = 0; i < 40; ++i) r.turn(0, -1);
        pass(20);
    };
    const auto tells = [&] {   // a rest on the tape
        r.home();
        r.sv.tells.clear();
        r.memory(2);
        pass(60);
        return r.sv.tells.size();
    };
    r.memory(2);
    r.saves();
    pass(100);
    tells();
    ok(!tells(), "a tape is asked once");
    files();
    r.key(Key::Right);
    pass(20);
    ok(d.name(d.row()) == std::string("one.wav"), std::string("(on the WAV) ") + d.name(d.row()));
    r.marked(Key::Clear);
    pass(40);
    r.marked(Key::Clear);
    ok(d.count() == 1, "(deleted) " + r.toast());
    ok(tells() > 0, "and again once a WAV is gone");
    files();
    r.key(Key::Left);
    r.key(Key::Ok);
    pass(20);
    r.key(Key::Right);
    pass(20);
    ok(d.kind(d.row()) == FileKind::Wav, std::string("(on the deep one) ") + d.name(d.row()));
    r.key(Key::Ok);
    ok(has(r.toast(), "PATH TOO LONG"), "three bars: " + r.toast());
    r.marked(Key::Copy);
    ok(has(r.toast(), "PATH TOO LONG"), "C and three bars: " + r.toast());
    r.marked(Key::Clear);
    ok(has(r.toast(), "PATH TOO LONG"), "the small ring and three bars: " + r.toast());
    setSampleLib(nullptr);
}

// ALL on SOUNDS' first knob says what lies left of it, and a shelf's word goes with the shelf
static void testShelfWords() {
    Rig r;
    const auto tag = [&](int i) { return std::string(r.cell(i).tag.c_str()); };
    r.key(Key::PartK);
    ok(r.val(0) == "ALL" && tag(0) == GLYPH_LEFT "FILES", "ALL names FILES: " + tag(0));
    r.turn(0, 1);
    ok(r.val(0) != "ALL" && tag(0) != GLYPH_LEFT "FILES", "and one engine's shelf doesn't: " + tag(0));
    r.turn(0, -2);
    ok(r.val(0) == "YOURS", "(YOURS)");
    Text why, todo;
    r.ui->browseEmpty(why, todo);
    ok(has(todo.c_str(), "SAVES A SOUND"), std::string("what goes to the card is saved: ") + todo.c_str());
    r.turn(0, -1);
    ok(r.val(0) == "ALTERNATES" && has(r.toast(), "NO ALTERNATES HERE"), "(ALTERNATES has none): " + r.toast());
    r.turn(0, -1);
    ok(r.val(0) == "KITS" && r.toast().empty(), "NO ALTERNATES HERE goes with them: " + r.toast());
    r.turn(0, -1);
    ok(r.val(0) == "FILES" && r.toast().empty(), "nor is it over FILES: " + r.toast());
}

// FILES deletes: it asks with who else plays the file, and UNDO has it back while the page is open
static void testFilesDelete() {
    Rig r;
    static std::vector<std::string> room;
    room.reserve(8);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 ? room.emplace_back((size_t)bytes, 0).data() : nullptr; };
    r.sv.lib = r.lib;
    setSampleLib(r.lib);
    r.sv.withKits();
    r.sv.moreFiles = {"A/one.wav", "A/two.wav", "A/zz.txt", "FOLLY/SAMPLES/x.wav", "top.wav"};
    const Dig& d = r.ui->browse().dig();
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto at = [&] { return d.count() ? std::string(d.name(d.row())) : std::string("-"); };
    const auto users = [&] {
        Str<32> s;
        d.users(s);
        return std::string(s.c_str());
    };
    const auto ring = [&] { r.marked(Key::Clear); };
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    ring();
    ok(has(r.toast(), "NOT A WAV") && users().empty(), "no folder is deleted");
    r.key(Key::Ok);
    pass(3);
    r.key(Key::Right);
    pass(20);
    ok(at() == "two.wav", "on a file: " + at());

    r.key(Key::Clear);
    pass(1);
    ok(has(r.toast(), "DELETES A FILE") && d.count() == 4, "the small ring alone says how: " + r.toast());
    // two saves and what was left of one song, and another song that does not read
    r.sv.songUses.assign(6, app::SongUse());
    for (int i = 0; i < 6; ++i) r.sv.songUses[(size_t)i].song = (uint8_t)(i / 2);
    for (const int i : {2, 3}) {
        strcpy(r.sv.songUses[(size_t)i].name, "PAPER TRAM");
        r.sv.songUses[(size_t)i].uses = true;
    }
    r.sv.songUses[4].unread = true;
    ring();
    ok(has(r.toast(), "LOOKING IN YOUR SONGS") && r.sv.dropped.empty(), "it looks first");
    ring();
    ok(d.count() == 4 && users() == "LOOKING IN YOUR SONGS", "a second press waits for the answer");
    r.sv.keeping = true;
    pass(30);
    ok(users() == "LOOKING IN YOUR SONGS", "nor while a song is on its way to the card: its file may name it");
    r.sv.keeping = false;
    pass(10);
    ok(users() == "USED BY PAPER TRAM" && has(r.toast(), "AGAIN DELETES IT"), "one song counts once: " + users());
    pass(150);
    ok(has(r.toast(), "AGAIN DELETES IT"), "the question stands for as long as a press answers it");
    r.key(Key::Left);
    ok(!has(r.toast(), "AGAIN DELETES IT"), "and goes with its file: " + r.toast());
    r.key(Key::Right);
    ring();
    pass(10);
    ok(has(r.toast(), "AGAIN DELETES IT"), "(asked anew)");
    Kit kit;
    kitOf(*r.pj, "DUSK", kit);
    kit.sounds[4].engine = core::unit::Sampler;
    kit.sounds[4].params[0] = (int16_t)r.sv.sampleAt("A/two.wav", true);
    int put = -1;
    r.sv.keepKit(kit, put);
    pass(300);
    r.key(Key::Left);
    r.key(Key::Right);
    ok(users().empty(), "another row, another question");
    ring();
    pass(10);
    ok(users() == "USED IN 2 PLACES", "a kit counts too: " + users());
    r.sv.songUses[2].uses = r.sv.songUses[3].uses = false;
    r.sv.kitBank.clear();
    r.key(Key::Left);
    r.key(Key::Right);
    ring();
    pass(10);
    ok(users() == "1 SONG CAN'T BE READ", "and what can't be known is said: " + users());
    pass(300);
    ring();
    ok(d.count() == 4 && has(r.toast(), "AGAIN DELETES IT"), "a late second press asks again");
    const int item = r.sv.sampleAt("A/two.wav", false);
    ring();
    ok(d.count() == 3 && at() == "zz.txt" && has(r.toast(), "two.wav DELETED") && r.lib->items[item].gone &&
           r.sv.dropped.empty(),
       "gone from the page, not from the card yet: " + r.toast());
    r.turn(1, -1);
    pass(20);
    r.turn(1, 1);
    pass(20);
    ok(d.count() == 3, "it stays out of its folder");
    r.key(Key::Ok);
    pass(3);
    const bool put1 = r.pj->sounds[2].engine == core::unit::Sampler;
    r.key(Key::SongK);
    pass(3);
    ok(put1 && r.pj->sounds[2].engine != core::unit::Sampler && d.count() == 3, "UNDO takes back what came after it");
    r.key(Key::SongK);
    pass(3);
    ok(d.count() == 4 && at() == "two.wav" && !r.lib->items[item].gone, "UNDO has it back: " + at());

    r.key(Key::Ok);
    pass(3);
    ring();
    ok(has(r.toast(), "THIS SONG PLAYS IT"), "not what the song plays");
    r.key(Key::SongK);
    pass(3);
    const auto gone = [&] {
        ring();
        pass(40);
        ring();
    };
    r.sv.songUses.clear();
    gone();
    ok(d.count() == 3, "deleted again");
    r.key(Key::SongK);   // back again, and a REDO once it is deleted
    pass(3);
    r.key(Key::Ok);
    pass(3);
    r.key(Key::SongK);
    pass(3);
    gone();
    const bool off = d.count() == 3;
    r.ui->keyDown(Key::Shift);
    r.key(Key::SongK);
    r.ui->keyUp(Key::Shift);
    pass(3);
    r.home();
    pass(3);
    ok(off && r.pj->sounds[2].engine == core::unit::Sampler && r.sv.dropped.empty() &&
           has(r.toast(), "THIS SONG PLAYS IT") && !r.lib->items[item].gone,
       "a REDO that plays it keeps it: " + r.toast());
    r.key(Key::SongK);
    pass(3);
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    r.key(Key::Left);
    pass(3);
    ok(at() == "two.wav", "on it again: " + at());
    ring();
    pass(10);
    ring();
    ok(d.count() == 4, "a press before the answer can have been read deletes nothing");
    pass(40);
    ring();
    r.sv.dropWaits = true;
    r.home();
    pass(3);
    ok(r.sv.dropped.empty(), "the card's check goes first");
    r.sv.dropWaits = false;
    pass(3);
    ok(r.sv.dropped.size() == 1 && r.sv.dropped[0] == "A/two.wav", "the page left, the card's file goes");
    r.key(Key::PartK);
    for (int i = 0; i < 40; ++i) r.turn(0, -1);
    pass(3);
    r.key(Key::Left);
    r.key(Key::Left);
    r.key(Key::Left);
    pass(3);
    ok(d.count() == 3 && at() != "one.wav", "on the way up: " + at());
    r.turn(4, -9);
    r.key(Key::Right);
    pass(3);
    ok(at() == "one.wav", "the other file: " + at());
    gone();
    r.sv.dropFails = true;
    r.home();
    pass(3);
    ok(r.sv.dropped.size() == 1 && !r.lib->items[r.sv.sampleAt("A/one.wav", false)].gone,
       "a card that refuses keeps the file, and it plays");
    setSampleLib(nullptr);
}

static void testSampleBrowser() {
    struct Card : Rig {
        std::deque<std::string> paths;
        explicit Card(int total = 2500, bool empty = true) {
            fillCard(*lib, paths, total, empty);
            sv.lib = lib;
            tap(7);
            soundKey(Key::Osc1);
        }
        int cat(const char* name) {
            for (int c = 0; c < lib->catCount; ++c)
                if (!strcmp(lib->cats[c], name)) return c;
            return -1;
        }
        int nth(const char* folder, int n) {
            const int c = cat(folder);
            for (int i = 0; i < lib->count; ++i)
                if (lib->items[i].cat == c && n-- == 0) return i;
            return -1;
        }
        const char* name(int i) { return lib->items[i].name; }
        int folderAt(int e) { return ui->mode() == Mode::Sound ? 1 : e; }
        std::string folderCell(int e) {
            e = folderAt(e);
            ui->keyDown(Key::Spare);
            const std::string v = val(e);
            ui->keyUp(Key::Spare);
            return v;
        }
        void later(uint32_t ms) {
            sv.now += ms;
            ui->tick();
        }
        void toFolder(int e, const char* folder) {
            e = folderAt(e);
            ui->keyDown(Key::Spare);
            ui->turn(e, -1);
            for (int i = 0; i < 64; ++i) ui->turn(e, -1);
            for (int i = 0; i < 64 && val(e) != folder; ++i) ui->turn(e, 1);
            ui->keyUp(Key::Spare);
            later(1000);
        }
    };

    {   // SOUNDS opens where it was left
        Card r;
        const int start = r.lane(7).sample();
        const std::string own = r.val(0);
        r.key(Key::PartK);
        const int was = r.ui->browseCat();
        r.turn(1, 1);
        r.turn(4, 2);
        r.later(1000);
        const int cat = r.ui->browseCat();
        ok(r.ui->mode() == Mode::Browse && cat != was, "(SOUNDS, and CATEGORY moved)");
        r.key(Key::Lane);
        r.soundKey(Key::Osc1);
        ok(r.val(0) == own && !r.cell(0).pend && r.lane(7).sample() == start,
           "after a look in SOUNDS with no load the sound page names the lane's sample: " + r.val(0));
        r.key(Key::PartK);
        ok(r.ui->browseCat() == cat, "and SOUNDS opens in the folder it was left in");
        r.key(Key::Lane);
        r.soundKey(Key::Osc1);
        r.toFolder(0, "SNARE");
        ok(r.cell(0).pend, "(the sound page's folder knob moved)");
        r.key(Key::PartK);
        ok(r.ui->browseCat() == cat, "the sound page's folder knob is not SOUNDS' place either");
    }
    {
        Card r;
        const int start = r.lane(7).sample(), kicks = r.lib->catSize(r.cat("KICK"));
        ok(r.lib->count == 2512 && kicks > 100, "a card-sized list");
        ok(r.label(0) == "KICK" && r.val(0) == "Kick 808" && r.cell(0).tag.size() > 0 &&
               has(r.cell(0).tag.c_str(), "1/"),
           "T1 starts in the folder of the lane's sample, at its place");
        r.ui->keyDown(Key::Spare);
        ok(r.label(0) == "TYPE" && r.label(1) == "FOLDER" && r.val(1) == "KICK",
           "with the knob key held the folder knob is beside TYPE");
        const int auds = (int)r.sv.auditions.size();
        r.ui->turn(1, 1);
        ok(r.val(1) == "SNARE" && r.lane(7).sample() == start, "the folder knob moves the folder: the lane plays on");
        ok(has(r.toast(), "SNARE") && has(r.toast(), "SAMPLES"), "and says where it is");
        ok((int)r.sv.auditions.size() == auds, "no sound while it moves");
        r.ui->keyUp(Key::Spare);
        ok(r.label(0) == "SNARE" && r.val(0) == "Snare Crack" && r.cell(0).pend,
           "without it: the sample that would be taken, marked as not picked");
        ok(r.lane(7).sample() == start, "still the lane's own sample");
        r.later(1000);
        ok((int)r.sv.auditions.size() == auds + 1 && r.sv.auditions.back() == r.lib->catFirst(r.cat("SNARE")),
           "heard once when the knob stops");
        ok(r.lane(7).sample() == start, "a preview, not a pick");
        r.ui->turn(0, 1);
        ok(r.lane(7).sample() == r.lib->catFirst(r.cat("SNARE")) && !r.cell(0).pend,
           "the first turn picks what the screen showed");
        r.later(1000);
        r.ui->turn(0, 1);
        r.later(1000);
        r.ui->turn(0, 1);
        ok(r.lane(7).sample() == r.nth("SNARE", 2) &&
               r.cell(0).tag == (std::string("3/") + std::to_string(r.lib->catSize(r.cat("SNARE")))).c_str(),
           "then a sample a turn, its place in the corner");
        ok(has(r.toast(), "3/") && has(r.toast(), r.name(r.lane(7).sample())),
           "folder, place and name, all of the name, in the toast");
        r.later(1000);
        ok(r.sv.auditions.back() == r.lane(7).sample(), "and it is heard");
    }

    {
        Card r;
        r.toFolder(0, "CLAP");
        ok(r.lane(7).sample() == 0, "(moved, nothing picked)");
        r.turn(0, -1);
        ok(r.lane(7).sample() == r.nth("CLAP", 0), "the first turn picks, also turned left");
        const int n = r.lib->catSize(r.cat("CLAP"));
        r.turn(0, n * 2);
        ok(r.lane(7).sample() == r.nth("CLAP", n - 1), "a sample knob stops at the end of its folder");
        ok(has(r.toast(), "LAST IN CLAP"), "and says how to go on");
        r.turn(0, -n * 2);
        ok(r.lane(7).sample() == r.nth("CLAP", 0) && has(r.toast(), "FIRST IN CLAP"), "the other end too");
        Card q;
        ok(q.lib->catNext(1, 1) == q.nth("KICK", 2), "the built-in kicks run on into the card's");
        ok(q.lib->catPlace(q.nth("KICK", 2)) == 2, "and count in the place");
    }

    {
        Card r;
        r.ui->keyDown(Key::Spare);
        std::vector<std::string> seen;
        for (int i = 0; i < 64; ++i) r.ui->turn(1, -1);
        ok(r.val(1) == "KICK", "the folder knob has no ALL");
        for (int i = 0; i < 64; ++i) {
            seen.push_back(r.val(1));
            r.ui->turn(1, 1);
        }
        r.ui->keyUp(Key::Spare);
        ok(std::find(seen.begin(), seen.end(), "EMPTY") == seen.end() &&
               std::find(seen.begin(), seen.end(), "ALL") == seen.end(),
           "and passes a folder with no samples");
        int places = 0;
        ok(r.lib->catsInUse(r.cat("KICK"), places) == r.lib->catCount - 2 && places == 0,
           "the count is of folders with samples");
        ok(std::find(seen.begin(), seen.end(), "TEXTURE") != seen.end(), "and reaches the last");
    }

    {
        Card r;
        r.toFolder(0, "TOM");
        r.house(1);
        ok(r.label(1) == "TOM" && r.lane(7).sample() == 0,
           "the folder stays when the screen changes: NOTES' knob is the same picker");
        r.soundKey(Key::Osc1);
        r.tap(8);
        ok(r.label(0) == "SNARE", "another lane starts in the folder of its own sample");
        r.tap(7);
        ok(r.label(0) == "TOM", "and back, the folder it was in");
        r.toFolder(0, "KICK");
        ok(r.label(0) == "KICK" && r.val(0) == "Kick 808" && !r.cell(0).pend,
           "back in its own folder the knob is on the lane's sample again");
        r.toFolder(0, "PAD");
        r.turn(0, 1);
        r.later(1000);
        r.turn(0, 5);
        const int pad = r.lane(7).sample();
        r.toFolder(0, "LEAD");
        r.turn(0, 1);
        r.toFolder(0, "PAD");
        ok(r.val(0) == r.name(pad), "a folder comes back at the sample last picked in it");
    }

    {
        Card r;
        r.toFolder(0, "BASS");
        r.turn(0, 1);
        r.turn(0, 7);
        ok(r.lane(7).sample() != 0, "(picked)");
        r.key(Key::SongK);
        ok(r.lane(7).sample() == 0 && has(r.toast(), "UNDONE: SAMPLE ON LANE 8"), "UNDO goes back to before the run");
        ok(r.label(0) == "KICK" && !r.cell(0).pend, "and the knob with it");
        r.key(Key::SongK);
        ok(has(r.toast(), "NOTHING TO UNDO"), "one level, as ever");
        r.toFolder(0, "BASS");
        r.key(Key::SongK);
        ok(has(r.toast(), "NOTHING TO UNDO"), "moving the folder knob is nothing to undo");
        r.turn(0, 1);
        r.tap(8);
        r.turn(0, 1);
        r.key(Key::SongK);
        ok(r.lane(8).sample() == 2, "a pick on another lane is its own undo");
        r.tap(7);
        r.key(Key::PartK);
        r.key(Key::Right);
        r.key(Key::Ok);
        const int picked = r.lane(7).sample();
        r.key(Key::SongK);
        ok(r.lane(7).sample() != picked && has(r.toast(), "UNDONE: SAMPLE ON LANE 8"), "FILE's OK undoes as before");
    }

    {
        Card r;
        r.ui->ps.cursor = 2;
        r.step(1);
        const int key = lockKey(PG_SMP, 0);
        auto st = r.lane(7).st[2];
        st.ov = 0;
        ok(r.label(0) == "STEP SAMPLE" && r.val(0) == "LANE" && r.cell(0).tag == "KICK",
           "a step with no lock: LANE, in the folder of the lane's sample");
        ok(r.ui->knobPlace(0) == 0.0f, "LANE is the knob's left stop");
        r.ui->turn(0, -1);
        ok(!st.hasLock((uint8_t)key) && r.val(0) == "LANE", "nothing to the left of it");
        r.toFolder(0, "HIHAT");
        ok(r.val(0) == "LANE" && !st.hasLock((uint8_t)key) && r.cell(0).tag == "HIHAT",
           "the folder knob locks nothing");
        r.turn(0, 1);
        ok(st.lockValue((uint8_t)key, -1) == r.nth("HIHAT", 0) && r.lane(7).sample() == 0,
           "the first turn locks the sample shown; the lane keeps its own");
        ok(r.label(0) == "STEP HIHAT" && r.val(0) == "Hihat_001", "the step's folder and sample on the cell");
        ok(r.sv.auditions.back() == r.nth("HIHAT", 0), "heard");
        r.turn(0, 3);
        ok(st.lockValue((uint8_t)key, -1) == r.nth("HIHAT", 3), "the sample knob stays in the folder");
        r.key(Key::SongK);
        ok(!st.hasLock((uint8_t)key) && has(r.toast(), "UNDONE: SAMPLE ON STEP 3"),
           "one undo for the run: the step has no lock again");
        r.turn(0, 1);
        ok(st.lockValue((uint8_t)key, -1) == r.nth("HIHAT", 3), "a turn takes the folder and the sample it was on");
        r.key(Key::SongK);
        ok(!st.hasLock((uint8_t)key), "(no lock again)");
        st.setLock((uint8_t)key, (int16_t)r.nth("HIHAT", 2));
        r.ui->undoing().start();
        r.turn(0, 2);
        r.key(Key::SongK);
        ok(st.lockValue((uint8_t)key, -1) == r.nth("HIHAT", 2), "a lock that was there comes back");
        r.turn(0, -1);
        r.turn(0, -1);
        r.turn(0, -1);
        ok(!st.hasLock((uint8_t)key) && has(r.toast(), "FOLLOWS LANE"), "past the folder's first the lock goes");
        r.key(Key::SongK);
        ok(st.lockValue((uint8_t)key, -1) == r.nth("HIHAT", 2), "and that is a turn of the knob: undo brings it back");
        st.setLock((uint8_t)key, (int16_t)r.nth("HIHAT", 4));
        r.ui->ps.cursor = 5;
        r.lane(7).st[5].ov = 0;
        ok(r.val(0) == "LANE" && r.cell(0).tag == "HIHAT",
           "the next step with no lock starts in the folder of the last pick");
        r.turn(0, 1);
        ok(r.lib->items[r.lane(7).st[5].lockValue((uint8_t)key, -1)].cat == r.cat("HIHAT"),
           "so the same folder is a turn away");
        r.lane(7).st[6].setLock((uint8_t)key, (int16_t)r.nth("BASS", 9));
        r.ui->ps.cursor = 6;
        r.lane(7).st[6].ov = 0;
        ok(r.label(0) == "STEP BASS" && r.val(0) == r.name(r.nth("BASS", 9)), "a step with its own lock starts there");
        r.ui->keyDown(Key::Spare);
        r.ui->turn(0, 1);
        r.ui->keyUp(Key::Spare);
        ok(r.cell(0).pend && r.lane(7).st[6].lockValue((uint8_t)key, -1) == r.nth("BASS", 9),
           "the folder knob leaves the lock as it is");
        r.ui->ps.cursor = 5;
        r.lane(7).st[5].ov = 0;
        ok(!r.cell(0).pend && has(r.label(0).c_str(), "HIHAT"), "and only that step is out of its folder");
        laneEd(*r.pj, 1, 7).st[6].setLock((uint8_t)key, (int16_t)r.nth("BASS", 9));
        r.ui->ps.cursor = 6;
        r.lane(7).st[6].ov = 0;
        ok(r.cell(0).pend, "(back on the step that moved)");
        r.tp.pat = 1;
        ++r.tp.patChanges;
        r.ui->tick();
        r.step(1);
        ok(!r.cell(0).pend && r.val(0) == r.name(r.nth("BASS", 9)), "the same step of another pattern has not moved");
        r.tp.pat = 0;
        ++r.tp.patChanges;
        r.ui->tick();
        r.sv.now += feel::kSpentMs;   // the Ground changed under a knob that turned a step: the hand rests first
        auto full = r.lane(7).st[7];
        for (int i = 0; i < 8; ++i) full.setLock(lockKey(PG_SAMP, i), 1);
        ok(full.nLocks == 8, "(a full step)");
        r.ui->ps.cursor = 7;
        r.step(1);
        full.ov = 0;
        r.turn(0, 1);
        ok(!full.hasLock((uint8_t)key) && has(r.toast(), "STEP LOCKS FULL"), "a full step says so: " + r.toast());
    }

    {   // also if the folder knob never moved
        Card r;
        r.step(1);
        r.lane(7).st[2].setLock(lockKey(PG_SMP, 0), (int16_t)r.nth("TOM", 3));
        r.pickStep(2);
        r.turn(0, 1);
        ok(r.lane(7).st[2].lockValue(lockKey(PG_SMP, 0), -1) == r.nth("TOM", 4), "(a turn inside the lock's folder)");
        r.pickStep(3);
        ok(r.val(0) == "LANE" && r.cell(0).tag == "TOM", "the next step with no lock starts there");
    }

    {
        Card r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto a = r.lane(7);
        a.mute = 0;
        a.eu = 0;
        a.n = 8;
        for (auto s : a.st) {
            s.ov = 0;
            s.clearLocks();
        }
        a.st[2].ov = 1;
        r.step(1);
        r.pickStep(2);
        r.toFolder(0, "CYMBAL");
        r.turn(0, 1);
        r.turn(0, 4);
        const int want = r.nth("CYMBAL", 4);
        const double dur = 44100.0 * 60 / r.pj->bpm / 4;
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run((int)(dur * 3.5 / 32));
        r.tp.playing = 0;
        bool played = false;
        for (auto& o : r.rec.ons)
            for (int i = 0; i < o.nLocks; ++i)
                played = played || (o.locks[i].key == lockKey(PG_SMP, 0) && o.locks[i].value == want);
        ok(played, "the note carries the sample lock picked in the folder");
        r.home();
        r.memory();
        r.shiftKey(Key::Ok);
        a.st[2].clearLocks();
        r.okLoad();
        ok(r.lane(7).st[2].lockValue(lockKey(PG_SMP, 0), -1) == want, "saved and loaded by its path, the same sample");
        r.step(1);
        ok(r.ui->mode() == Mode::Notes && r.ui->cursor() == 2 && r.label(0) == "STEP CYMBAL",
           "and the knob on it starts in its folder");
    }

    {
        Card r;

        ok(r.label(0) == "KICK" && r.val(0) == "Kick 808", "T1 on the SAMPLE page");
        r.toFolder(0, "SYNTH");
        ok(r.lane(7).sample() == 0, "the knob key + T1 is the folder knob here too");
        r.turn(0, 1);
        ok(r.lane(7).sample() == r.nth("SYNTH", 0), "T1 picks");
        r.home();
        r.house(0);
        r.lockStep(2, Key::Flt1);
        ok(r.ui->lockOpen() && r.ui->page() == PG_SMP, "(a lock is open)");
        const uint8_t key = lockKey(PG_SMP, 0);
        ok(r.val(0) == "LANE" && r.label(0) == "STEP SAMPLE", "on an open lock T1 is the step's sample");
        r.turn(0, 1);
        const int own = r.lane(7).st[2].lockValue(key, -1);
        ok(own == r.nth("SYNTH", 1) && r.lane(7).sample() == r.nth("SYNTH", 0),
           "T1 locks the sample after the lane's, the lane keeps its own");
        ok(r.cell(0).lock && r.cell(0).tag == "LOCK" && has(r.label(0), "SYNTH 2/"),
           "marked LOCK, with its folder and place");
        r.toFolder(0, "VOCAL");
        ok(r.lane(7).st[2].lockValue(key, -1) == own && r.cell(0).pend, "the folder knob does not touch the lock");
        r.turn(0, 1);
        ok(r.lane(7).st[2].lockValue(key, -1) == r.nth("VOCAL", 0) && r.lane(7).sample() == r.nth("SYNTH", 0),
           "the turn does");
    }

    {   // the web panel's knobs have stops
        Card r;
        auto knobTo = [&](int enc, float target) {   // as web_api.cpp wb_knob_to does
            float was = r.ui->knobPlace(enc);
            if (was < 0.0f || was == target) return;
            const int dir = target > was ? 1 : -1;
            for (int n = 0; n < 1024; ++n) {
                r.ui->turn(enc, dir);
                const float now = r.ui->knobPlace(enc);
                if (now < 0.0f || now == was || (dir > 0 ? now >= target : now <= target)) return;
                was = now;
            }
        };
        const int kicks = r.lib->catSize(r.cat("KICK"));
        ok(r.ui->knobPlace(0) == 0.0f, "the first sample of a folder: the bottom of the knob");
        r.lane(7).smpParam(PG_SMP, 0) = (int16_t)r.nth("KICK", kicks - 1);
        ok(r.ui->knobPlace(0) == 1.0f, "the last: the top");
        knobTo(0, 0.5f);
        const float mid = r.ui->knobPlace(0);
        ok(fabsf(mid - 0.5f) < 2.0f / kicks && r.lib->items[r.lane(7).sample()].cat == r.cat("KICK"),
           "a drag lands inside the folder, where it was put");
        ok(fabsf(r.cell(0).bar - mid) < 1e-6f, "and the bar on the screen says the same");
        r.ui->keyDown(Key::Spare);
        const float f0 = r.ui->knobPlace(1);
        ok(f0 == 0.0f, "with SHIFT the knob shows the folder: the first of them");
        knobTo(1, 1.0f);
        ok(r.ui->knobPlace(1) == 1.0f && r.val(1) == "TEXTURE", "a drag reaches the last");
        ok(r.lib->items[r.lane(7).sample()].cat == r.cat("KICK"), "and picks nothing");
        knobTo(1, 0.0f);
        ok(r.val(1) == "KICK", "and back");
        r.ui->keyUp(Key::Spare);
        r.later(1000);
        r.toFolder(0, "VINYL");
        ok(r.ui->knobPlace(0) == 0.0f, "a folder not picked in yet: its first sample");
        const int vin = r.lib->catSize(r.cat("VINYL"));
        knobTo(0, 0.5f);   // (the first detent takes the sample shown)
        knobTo(0, 0.5f);
        ok(fabsf(r.ui->knobPlace(0) - 0.5f) < 2.0f / vin && r.lib->items[r.lane(7).sample()].cat == r.cat("VINYL"),
           "and a drag from there picks in it");
        // LANE, then the folder
        r.noteKeys();
        r.step(1);
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        const float lane = r.ui->knobPlace(0);
        r.turn(0, 1);
        ok(lane == 0.0f && r.ui->knobPlace(0) > 0.0f, "a lock is to the right of LANE");
        r.turn(0, 1000);
        ok(r.ui->knobPlace(0) == 1.0f, "the folder's last is the stop");
    }

    {
        Card r;
        // as Card::keepRecording leaves it
        SampleItem& it = r.lib->items[r.lib->count];
        memset(&it, 0, sizeof(it));
        snprintf(it.name, sizeof it.name, "REC0001");
        it.path = "REC/REC0001.wav";
        it.cat = (uint8_t)r.lib->addCategory("REC");
        r.sv.recNext = r.lib->count++;
        r.sv.recOn = true;
        r.shiftKey(Key::Rec);
        r.key(Key::Rec);
        r.sv.recNow.state = REC_DONE;
        r.key(Key::Ok);
        ok(r.lane(7).sample() == r.sv.recNext, "(the take on the lane)");
        r.soundKey(Key::Osc1);
        ok(r.label(0) == "REC" && r.val(0) == "REC0001" && r.cell(0).tag == "1/1",
           "the lane's folder is REC, as the file's is");
        r.key(Key::SongK);
        ok(r.label(0) == "KICK", "undo takes it off");
        r.toFolder(0, "REC");
        ok(r.val(0) == "REC0001", "and the folder knob reaches REC");
        r.turn(0, 1);
        ok(r.lane(7).sample() == r.sv.recNext, "a take is picked as any sample");
    }

    {
        Card r;
        const int s = r.nth("FOLEY", 7);
        r.lane(7).smpParam(PG_SMP, 0) = (int16_t)s;
        r.key(Key::PartK);
        ok(r.ui->browseCat() == r.cat("FOLEY") && r.ui->browseItem(r.ui->browseIdx()) == s,
           "FILE opens in the folder of the lane's sample, on that sample");
        r.key(Key::Right);
        const int row = r.ui->browseIdx();
        ok(r.ui->browseItem(row) == s + 1 && r.sv.auditions.back() == s + 1, "UP and DOWN stay in it, and play");
        r.key(Key::PartK);
        r.key(Key::PartK);
        ok(r.ui->browseItem(r.ui->browseIdx()) == s, "again it opens on the lane's sample: nothing was loaded");
        for (int i = 0; i < 64; ++i) r.turn(1, 1);
        const int last = r.ui->browseCat();
        ok(r.ui->browseCount() > 0 && !strcmp(r.lib->cats[last], "TEXTURE"),
           "CATEGORY passes the folder with no samples");
        r.turn(1, -1);
        ok(!strcmp(r.lib->cats[r.ui->browseCat()], "VINYL"), "(one back)");
        r.key(Key::PartK);
        ok(r.label(0) == "FOLEY" && !r.cell(0).pend && r.lane(7).sample() == s,
           "the folder chosen in FILE is FILE's own: the sample knob names what the lane plays");
        r.key(Key::PartK);
        ok(r.ui->browseCat() == r.cat("VINYL"), "and FILE opens there again: it remembers");
        r.turn(4, 3);
        r.key(Key::Ok);
        ok(r.lane(7).sample() == r.nth("VINYL", 3), "OK loads it");
        r.key(Key::PartK);
        ok(r.label(0) == "VINYL" && !r.cell(0).pend && r.val(0) == r.name(r.nth("VINYL", 3)),
           "the knob goes on from there");
        r.turn(0, 1);
        ok(r.lane(7).sample() == r.nth("VINYL", 4), "one sample on");
        r.key(Key::PartK);
        r.turn(1, -40);
        ok(r.ui->browseCat() == 0 && r.ui->browseItem(r.ui->browseIdx()) == r.lane(7).sample(),
           "ALL stays the list's first, on the same sample");
    }

    {   // by the card's tags, or the folder's name
        Card r;
        r.key(Key::PartK);
        ok(r.label(0) == "ROLE" && r.val(0) == "ALL",
           "a sampler lane's BROWSE has ROLE where a synth lane has ENGINE: " + r.label(0) + " " + r.val(0));
        r.turn(1, -40);
        const int all = r.ui->browseCount();
        r.turn(0, 2);
        int snares = 0;
        for (int i = 0; i < r.lib->count; ++i) snares += r.lib->items[i].role == (uint8_t)Role::Snare;
        bool only = r.ui->browseCount() > 0;
        for (int k = 0; k < r.ui->browseCount(); ++k)
            only = only && r.lib->items[r.ui->browseItem(k)].role == (uint8_t)Role::Snare;
        ok(r.val(0) == "SNARE" && r.ui->browseCount() == snares && only &&
               snares == r.lib->catSize(r.cat("SNARE")) + r.lib->catSize(r.cat("CLAP")),
           "ROLE SNARE lists the Snare and Clap folders' samples, ALL folders: " + std::to_string(r.ui->browseCount()));
        r.turn(1, 1);
        ok(r.ui->browseCat() == r.cat("SNARE") && r.ui->browseCount() == r.lib->catSize(r.cat("SNARE")),
           "a folder narrows it again: " + std::string(r.lib->cats[r.ui->browseCat()]));
        r.turn(1, 1);
        ok(r.ui->browseCat() == r.cat("CLAP") && r.ui->browseCount() == r.lib->catSize(r.cat("CLAP")),
           "the next folder is the next with a snare in it: " + std::string(r.lib->cats[r.ui->browseCat()]));
        r.turn(0, -2);
        ok(r.val(0) == "ALL", "back to ALL");
        r.turn(1, -40);
        ok(r.ui->browseCount() == all, "every sample again");
        r.turn(0, -1);
        ok(r.val(0) == "YOURS" && r.ui->browse().yours(), "left of it your own sounds");
        r.turn(0, -1);
        ok(r.val(0) == "ALTERNATES" && r.ui->browseAlts() && r.ui->browseCount() == 0,
           "left of those the lane's ALTERNATES (none: this rig holds no kit's)");
        r.turn(0, -1);
        ok(r.val(0) == "KITS", "and KITS left of those");
    }

    {   // CATEGORY stands at ALL where its folder has no sound of the role
        Card r;
        r.key(Key::PartK);
        const int plays = r.lane(7).sample();
        int wrong = 0, left = 0;
        for (int c = 1; c < r.lib->catCount; ++c) {
            if (r.lib->catFirst(c) < 0) continue;
            r.turn(0, -40);
            r.turn(0, 4);
            r.turn(1, -40);
            while (r.ui->browseCat() < c) r.turn(1, 1);
            for (int d : {1, -1})
                for (int k = 0; k < soundRoleCount(); ++k) {
                    r.turn(0, d);
                    const int stop = d > 0 ? k + 1 : soundRoleCount() - 1 - k,
                              role = stop ? (int)soundRoleAt(stop - 1) : 0;
                    int here = 0, card = 0;
                    for (int i = 0; i < r.lib->count; ++i)
                        if (!role || r.lib->items[i].role == role) {
                            ++card;
                            here += r.lib->items[i].cat == c;
                        }
                    r.ui->settle();
                    wrong += r.ui->browseCount() != (here ? here : card) || r.ui->browseCat() != (here ? c : 0);
                    left += !here;
                }
        }
        ok(wrong == 0 && left > 0,
           "every folder and role, there and back: " + std::to_string(wrong) + " wrong, ALL took over " +
               std::to_string(left) + " times");
        ok(r.lane(7).sample() == plays, "and the lane plays what it played");
    }

    {   // each audition reads the card: a fast knob must not queue them up
        Card r;
        r.sv.auditions.clear();
        for (int i = 0; i < 100; ++i) {
            r.ui->turn(0, 1);
            r.sv.now += 10;
            r.ui->tick();
        }
        const int during = (int)r.sv.auditions.size();
        ok(during == 1, "a spin plays its first detent, and then waits: " + std::to_string(during));
        ok(r.lane(7).sample() == r.nth("KICK", 100), "while the lane has followed every detent");
        r.later(200);
        ok(r.sv.auditions.size() == 2 && r.sv.auditions.back() == r.lane(7).sample(), "and where it stops is heard");
        r.later(2000);
        ok(r.sv.auditions.size() == 2, "once");
        for (int i = 0; i < 5; ++i) {
            r.ui->turn(0, 1);
            r.later(200);
        }
        ok(r.sv.auditions.size() == 7, "slow turns are each heard");
        r.key(Key::PartK);
        r.sv.auditions.clear();
        for (int i = 0; i < 40; ++i) {
            r.key(Key::Left);
            r.sv.now += 10;
            r.ui->tick();
        }
        ok(r.sv.auditions.size() == 1, "FILE's list too");
        r.later(200);
        ok(r.sv.auditions.size() == 2, "and it plays where it stops");
    }

    {
        Card r;
        r.sv.auditionWhy = Toast::TooLongToPreview;
        r.turn(0, 1);
        ok(has(r.toast(), "TOO LONG TO PREVIEW") && r.lane(7).sample() == 1,
           "a sample that cannot be previewed says so, and is picked all the same");
        r.key(Key::PartK);
        r.later(200);
        r.key(Key::Right);
        ok(has(r.toast(), "TOO LONG TO PREVIEW"), "in FILE too");
    }

    {
        Rig r;
        r.tap(7);
        r.soundKey(Key::Osc1);
        ok(r.lib->catSize(0) == 12, "the built-in twelve: no card");
        r.ui->keyDown(Key::Spare);
        r.ui->turn(1, 1);
        r.ui->keyUp(Key::Spare);
        ok(r.label(0) == "SNARE", "the folders work on the built-in samples too");
        Rig e;
        e.lib->count = 0;
        e.tap(7);
        e.soundKey(Key::Osc1);
        ok(e.label(0) == "SAMPLE" && e.val(0) == "?", "no samples at all: nothing to show");
        e.ui->turn(0, 1);
        e.farTurn(4, 1);
        e.soundKey(Key::Osc1);
        e.ui->turn(0, 1);
        e.farTurn(0, 1);
        e.home();
        e.step(1);
        e.ui->turn(0, 1);
        e.farTurn(0, 1);
        ok(!e.lane(7).st[0].hasLock(lockKey(PG_SMP, 0)), "and the knobs do nothing");
        ok(e.ui->knobPlace(1) < 0.0f || e.ui->knobPlace(1) == 0.0f, "no place to show");
        e.home();
        e.key(Key::PartK);
        ok(e.ui->mode() == Mode::Browse && e.ui->browseCount() == 0, "FILE opens on an empty list");
        Rig one;
        one.lib->count = 1;
        one.tap(7);
        ok(one.ui->knobPlace(4) == 0.0f, "a folder of one sample has one place");
    }

    {
        SampleLib* lib = new SampleLib;
        std::vector<int> c;
        for (int i = 0; i < 56; ++i) {
            char n[12];
            snprintf(n, sizeof n, "F%d", i);
            c.push_back(lib->addCategory(n));
        }
        std::sort(c.begin(), c.end());
        ok(std::unique(c.begin(), c.end()) == c.end(), "fifty-six folders are fifty-six categories");
        delete lib;
    }
    {   // more folders than places: the takes keep theirs
        SampleLib* lib = new SampleLib;
        for (int i = 0; i < kMaxSampleCats + 12; ++i) {
            char n[12];
            snprintf(n, sizeof n, "F%d", i);
            lib->addCategory(n);
        }
        const int rec = lib->addCategory("REC");
        ok(rec == kMaxSampleCats - 1 && !strcmp(lib->cats[rec], "REC"), "REC has a place with every other one taken");
        ok(lib->addCategory("REC") == rec && lib->addCategory("LATE") == rec - 1 && !strcmp(lib->cats[rec - 1], "MORE"),
           "and a folder after it lands in MORE, not in REC");
        delete lib;
    }
}

static void testRecordFixes() {
    {
        Rig r;
        std::deque<std::string> paths;
        fillCard(*r.lib, paths, kMaxSamples - r.lib->count, false);
        ok(r.lib->count == kMaxSamples, "(a full list)");
        r.sv.recOn = true;
        r.tap(7);
        const int was = r.lane(7).sample();
        r.shiftKey(Key::Rec);
        ok(r.ui->mode() == Mode::Record, "the screen opens");
        r.key(Key::Rec);
        ok(r.sv.recNow.state == REC_IDLE, "REC does not start");
        ok(has(r.toast(), "SAMPLE LIST FULL"), "and says why");
        r.ui->turn(3, -100);
        r.key(Key::Rec);
        ok(r.sv.recNow.state == REC_IDLE && has(r.toast(), "SAMPLE LIST FULL"), "nor BY HAND");
        r.home();
        ok(r.sv.recKeeps == 0 && r.lane(7).sample() == was, "nothing was kept, nothing changed");
        r.lib->count = kMaxSamples - 1;
        r.shiftKey(Key::Rec);
        r.ui->turn(3, -100);
        r.key(Key::Rec);
        ok(r.sv.recNow.state == REC_TAKING, "one place left: a take can be made");
    }

    {
        Rig r;
        r.sv.recOn = true;
        r.tap(7);
        r.shiftKey(Key::Rec);
        const Ground before = r.pj->grounds[r.tp.pat];
        const Sound sb = r.pj->sounds[7];
        const std::string toastBefore = r.toast();
        r.key(Key::Mute);
        ok(memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)) == 0 &&
               memcmp(&sb, &r.pj->sounds[7], sizeof(Sound)) == 0,
           "the lane is as it was");
        ok(r.toast() == toastBefore, "and nothing is said: the key is not there");
        r.home();
        r.key(Key::Mute);
        ok(r.lane(7).mute != sb.mute, "off the REC screen MUTE works");
    }

    {   // a folder with other capitals
        SampleLib* lib = new SampleLib;
        lib->addCategory("REC");
        SampleItem& a = lib->items[lib->count++];
        memset(&a, 0, sizeof(a));
        snprintf(a.name, sizeof a.name, "REC0001");
        a.path = "Rec/REC0001.wav";
        SampleItem& b = lib->items[lib->count++];
        memset(&b, 0, sizeof(b));
        snprintf(b.name, sizeof b.name, "x");
        b.path = "Rec/REC0002.wav";
        lib->sortedEnd = lib->count;
        ok(lib->find("Rec/REC0001.wav") == 0, "the index's own key");
        ok(lib->find("REC/REC0001.wav") == 0, "the key a take was kept under, in a folder with other capitals");
        ok(lib->find("rec/rec0002.WAV") == 1, "any capitals: the card has none");
        ok(lib->find("REC/REC0003.wav") == -1, "and only that file");
        ok(lib->find("REC/REC000") == -1 && lib->find("REC/REC0001.wav.bak") == -1, "the whole key");
        delete lib;
    }
}

static constexpr int kTypes = 9;   // enough clicks to be at the end from anywhere

// Every engine, on a start that suits the lane, and the way back
static void testTypes() {
    const auto pass = [](Rig& r, int ms) {
        for (int t = 0; t < ms; t += 10) {
            r.sv.now += 10;
            r.ui->tick();
        }
    };
    const auto same = [](const Project& a, const Project& b) { return !memcmp(&a, &b, sizeof(Project)); };
    constexpr int kLane = 4;
    const auto open = [&](Rig& r) {
        r.memory();
        r.turn(4, kEmptyRow - r.ui->slot());
        r.okLoad();
        r.tap(kLane);
        Sound& so = r.pj->sounds[kLane];
        Sound own;
        enginePreset(own, core::unit::Fm, "BASS");
        so.engine = own.engine;
        memcpy(so.params, own.params, sizeof so.params);
        so.trim = -35;
        so.colour[engines::colour::FILTER] = -220;
        so.voices = 3;
        for (int g : {0, 0, 5})
            for (int i = 0; i < 4; ++i) {
                Ground& at = r.pj->grounds[g];
                setStepOn(at.steps[stepPos(kLane, i)], true);
                setLock(at, stepPos(kLane, i), (uint8_t)(i + 1), (int16_t)(100 + i));
            }
        setLock(r.pj->grounds[0], stepPos(kLane, 0), kLockColour, 300);
        setLock(r.pj->grounds[0], stepPos(kLane - 1, 0), 2, 300);
        markLocks(r.pj->grounds[0], kLane);
        r.key(Key::PartK);
        pass(r, 1000);
    };
    {
        bool all = true;
        int synths = 0;
        for (int i = 0; i < engines::count(); ++i) {
            bool on = false;
            for (int k = 0; k < presetEngineCount(); ++k) on |= presetEngineAt(k) == engines::at(i)->id;
            all &= on;
            ++synths;
        }
        ok(all && synths == presetEngineCount() && synths == kTypes, "TYPE has every engine there is");
        for (int k = 0; k < presetEngineCount(); ++k)
            for (int role = 0; role < kRoleCount; ++role) {
                int16_t v[cap::kSoundParams], trim = 0, loud = 0;
                ok(engineStart(presetEngineAt(k), (uint8_t)role, v, trim, loud) && trim < 60 &&
                       (loud > 0 || presetEngineAt(k) == core::unit::Live),
                   (std::string("a start for ") + engineName(presetEngineAt(k))).c_str());
                const UnitId e = presetEngineAt(k);
                ok(e != core::unit::Fm || v[engines::fm::CHORD] == engines::fm::kOff,
                   "FM starts on one note: the lane may play chords");
                ok(e != core::unit::Bow || role != (int)Role::Bass || !v[engines::bow::TUNE],
                   "a BOW bass starts at its ROOT");
            }
    }
    {
        Rig r;
        open(r);
        ok(r.val(3) == "FM", "TYPE names the engine: " + r.val(3));
        const Project before = *r.pj;
        const auto kept = [&](const char* at) {
            const Sound &a = before.sounds[kLane], &b = r.pj->sounds[kLane];
            bool colour = true;
            for (int i = 0; i < cap::kColourParams; ++i)
                colour &= i == engines::colour::LOUD || a.colour[i] == b.colour[i];
            ok(colour && !memcmp(a.movers, b.movers, sizeof a.movers) && !memcmp(&a.slots, &b.slots, sizeof a.slots) &&
                   !memcmp(before.grounds[0].steps, r.pj->grounds[0].steps, sizeof before.grounds[0].steps),
               std::string("notes, COLOUR, movers and effects stay on ") + at);
            int first = 0;
            ok(findLocks(r.pj->grounds[0], stepPos(kLane, 0), &first) == (b.engine == a.engine ? 2 : 1) &&
                   r.pj->grounds[0].locks[first + (b.engine == a.engine)].key == kLockColour &&
                   findLocks(r.pj->grounds[0], stepPos(kLane - 1, 0), &first) == 1,
               "a COLOUR lock stays, and another lane's");
        };
        r.ui->keyDown(Key::Spare);
        r.turn(3, -kTypes);
        pass(r, 400);
        ok(r.ui->isSamplerPart(kLane) && r.val(3) == "SAMPLER", "all the way left, the sampler: " + r.val(3));
        for (int k = 0; k < presetEngineCount(); ++k) {
            r.turn(3, 1);
            const UnitId to = presetEngineAt(k);
            ok(r.val(3) == engineName(to), "the name moves with the click: " + r.val(3));
            pass(r, 400);
            const Sound& so = r.pj->sounds[kLane];
            ok(so.engine == to, std::string("the lane is ") + engineName(to));
            kept(engineName(to));
            if (to == core::unit::Fm)
                ok(same(before, *r.pj) && has(r.toast(), "LANE 5 NOW FM"),
                   "on the way, its own engine is its own sound again, locks and all: " + r.toast());
            else
                ok(has(r.toast(), (std::string(engineName(to)) + ", 8 LOCKS LOST").c_str()),
                   "the locks that go are said: " + r.toast());
        }
        r.ui->keyUp(Key::Spare);
        r.tap(kLane);
        pass(r, 2000);
        r.farTurn(3, -1);
        pass(r, 2000);
        ok(r.pj->sounds[kLane].engine == presetEngineAt(kTypes - 2), "one back");
        r.key(Key::SongK);
        pass(r, 1000);
        ok(same(before, *r.pj), "one UNDO takes the whole choice back: " + r.toast());
        ok(r.val(3) == "FM", "and TYPE says so");
        r.farTurn(3, 1);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == core::unit::Modal, "TYPE goes on from there");
        r.key(Key::SongK);
        ok(same(before, *r.pj), "and back");
    }
    for (const int hears : {0, 3}) {
        Rig r;
        r.pj->hears = (uint8_t)hears;
        r.tap(kLane);
        makeSound(r.pj->sounds[kLane], core::unit::Drum, engines::paramsOf);
        r.key(Key::PartK);
        pass(r, 1000);
        r.farTurn(3, kTypes);
        pass(r, 400);
        const Sound& so = r.pj->sounds[kLane];
        ok(so.engine == core::unit::Live && so.params[engines::live::PLAYS] == engines::live::ALWAYS &&
               so.params[engines::live::WHEN] == engines::live::NOW,
           "LIVE by TYPE plays what comes in at once");
        ok(has(r.toast(), hears ? "LANE 5 NOW LIVE" : "LIVE HEARS LINE IN"),
           "and warns of the microphone, when it is LINE IN that it hears: " + r.toast());
    }
    {   // LIVE's BODY: what it hears, as REC has it
        Rig r;
        for (int l : {kLane, 1}) makeSound(r.pj->sounds[l], core::unit::Live, engines::paramsOf);
        r.pj->sounds[kLane].params[engines::live::PLAYS] = engines::live::ALWAYS;
        r.tap(kLane);
        r.key(Key::Flt2);
        pass(r, 400);
        ok(r.label(0) == "HEARS" && r.label(1) == "GAIN" && r.label(2) == "INPUT" && r.label(3) == "TUNE" &&
               r.label(4) == "ATTACK",
           "LIVE's BODY has HEARS, GAIN and INPUT over its envelope: " + r.label(0) + ", " + r.label(1));
        r.turn(0, 1);
        ok(r.val(0) == "LANE 1" && r.pj->hears == 1, "HEARS goes to a lane: " + r.val(0));
        r.turn(0, 1);
        ok(r.pj->hears == 3, "past one that plays what Folly hears itself: " + r.val(0));
        r.turn(0, 20);
        ok(r.pj->hears == cap::kLanes, "and stops at the last lane, with no FOLLY: " + r.val(0));
        r.turn(1, 4);
        r.turn(2, 1);
        ok(!r.pj->lineGain && !r.pj->lineSide && has(r.toast(), "LINE IN ONLY"),
           "GAIN and INPUT say why they do nothing for a lane: " + r.toast());
        r.turn(0, -20);
        pass(r, 400);
        ok(!r.pj->hears && has(r.toast(), "LIVE HEARS LINE IN"),
           "back to LINE IN on an open lane warns of the microphone: " + r.toast());
        r.turn(1, 4);
        r.turn(2, 1);
        const std::string input = r.val(2);
        ok(r.pj->lineGain == 4 && r.pj->lineSide == 1, "GAIN and INPUT turn again, and are the song's");
        const std::string more = r.val(1);
        r.sv.recOn = true;
        r.shiftKey(Key::Rec);
        ok(r.val(0) == "LINE IN" && r.val(1) == more && r.val(4) == input,
           "REC shows the same: " + r.val(0) + ", " + r.val(1) + ", " + r.val(4) + " for " + more + ", " + input);
        r.turn(0, 1);
        pass(r, 400);
        r.key(Key::PartK);
        r.key(Key::Flt2);
        r.turn(0, -20);
        r.turn(1, 1);
        ok(!r.pj->hears && r.pj->lineGain == 5, "a lane REC heard last doesn't keep GAIN shut on BODY");
    }
    {
        Rig r;
        open(r);
        Project was = *r.pj;
        r.key(Key::Osc1);
        pass(r, 100);
        ok(has(r.label(0), " IN"), "WORLD's first knob: " + r.label(0));
        r.turn(0, 1);
        pass(r, 400);
        ok(!same(was, *r.pj), "a World is in");
        was = *r.pj;
        r.key(Key::PartK);
        r.ui->keyDown(Key::Spare);
        r.turn(3, 1);
        pass(r, 400);
        r.ui->keyUp(Key::Spare);
        ok(r.pj->sounds[kLane].engine == core::unit::Modal, "and TYPE after it");
        r.key(Key::SongK);
        ok(same(was, *r.pj), "one UNDO takes TYPE back, and the World stays: " + r.toast());
    }
    {
        Rig r;
        open(r);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        const int steps[] = {1, 1, 1, 1, -1, -1, -1, -1, -1, -1};
        for (int d : steps) {
            r.turn(3, d);
            pass(r, 50);
            ok(same(before, *r.pj), "nothing changes while it turns");
        }
        r.turn(3, 1);
        r.turn(3, 1);
        pass(r, 400);
        ok(same(before, *r.pj), "past them and home: nothing has changed");
        r.key(Key::Left);
        ok(r.ui->mode() == Mode::Browse, "still on SOUNDS");
    }
    {
        Rig r;
        open(r);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        r.turn(3, 1);
        r.tap(kLane + 1);
        r.ui->keyUp(Key::Spare);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == core::unit::Modal &&
               !memcmp(&r.pj->sounds[kLane + 1], &before.sounds[kLane + 1], sizeof(Sound)),
           "it lands on the lane it was turned for");
        r.tap(kLane);
        r.farTurn(3, -1);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == core::unit::Fm, "a later choice starts anew");
        r.key(Key::SongK);
        r.key(Key::SongK);
        pass(r, 1000);
        ok(same(before, *r.pj), "and two UNDOs are where it began: " + r.toast());
    }
    {
        Rig r;
        open(r);
        r.pj->sounds[kLane].engine = core::kNoUnit;
        pass(r, 1000);
        ok(r.val(3) == "NONE", "no sound: " + r.val(3));
        r.farTurn(3, 2);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == core::unit::Prism, "TYPE gives it one");
        const int n = r.lib->count;
        r.lib->count = 0;
        r.farTurn(3, -1);
        pass(r, 100);
        ok(has(r.toast(), "NO SAMPLES"), "a sampler with nothing to play says so: " + r.toast());
        r.lib->count = n;
    }
    {   // as many voices as the CPU has for it
        Rig r;
        open(r);
        r.pj->sounds[kLane].engine = core::unit::Sampler;
        defaultSampler(r.pj->sounds[kLane].params);
        r.pj->sounds[kLane].voices = 8;
        for (Ground& g : r.pj->grounds) clearLaneEngineLocks(g, kLane);
        pass(r, 1000);
        r.ui->keyDown(Key::Spare);
        for (int k = 0; k < kTypes; ++k) {
            r.turn(3, 1);
            pass(r, 300);
            const Sound& so = r.pj->sounds[kLane];
            ok(so.voices == 1 || partCost(*r.pj, kLane) + fxCostOf(*r.pj) <= (float)kVoiceBudget,
               (std::string("it fits the CPU: ") + engineName(so.engine)).c_str());
            if (so.voices < lim::voicesMax(false))
                ok(has(r.toast(), "VOICES CUT"), "and the screen says it has fewer: " + r.toast());
        }
        r.turn(3, -kTypes);
        pass(r, 300);
        ok(r.pj->sounds[kLane].voices == 8, "the sampler has its eight again");
    }
    {   // the ROOT follows the engine's octave
        Rig r;
        open(r);
        r.pj->sounds[kLane].role = (uint8_t)Role::Bass;
        for (Ground& g : r.pj->grounds) g.lanes[kLane].root = (uint8_t)lim::kRoot.lo;
        pass(r, 1000);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        for (int k = 0; k < kTypes; ++k) {
            r.turn(3, 1);
            pass(r, 300);
        }
        for (int k = 0; k < kTypes; ++k) {
            r.turn(3, -1);
            pass(r, 300);
            if (r.pj->sounds[kLane].engine == core::unit::Fm) break;
        }
        ok(same(before, *r.pj), "ROOT at its lowest, the role and the voices come back as they were");
    }
}

// The first knob with the knob key held
static void testTypeOnExcite() {
    const auto pass = [](Rig& r, int ms) {
        for (int t = 0; t < ms; t += 10) {
            r.sv.now += 10;
            r.ui->tick();
        }
    };
    const auto same = [](const Project& a, const Project& b) { return !memcmp(&a, &b, sizeof(Project)); };
    constexpr int kLane = 4;
    const auto open = [&](Rig& r, UnitId engine) {
        r.memory();
        r.turn(4, kEmptyRow - r.ui->slot());
        r.okLoad();
        r.tap(kLane);
        makeSound(r.pj->sounds[kLane], engine, engines::paramsOf);
        r.key(Key::Flt1);
        pass(r, 1000);
    };
    const auto first = [](Rig& r) {
        return r.ui->mode() == Mode::Sound && r.ui->place() == Place::Excite && r.ui->face() == 0;
    };
    const auto hinted = [](Rig& r) { return has(r.cell(0).tag.c_str(), GLYPH_KNOB " TYPE"); };
    for (int k = 0; k < presetEngineCount(); ++k) {
        const UnitId from = presetEngineAt(k), to = presetEngineAt((k + 1) % presetEngineCount());
        Rig r;
        open(r, from);
        const int faces = r.ui->faces();
        for (int f = 0; f < faces; ++f) {
            const std::string at = std::string(engineName(from)) + " face " + std::to_string(f);
            ok(r.ui->place() == Place::Excite && r.ui->face() == f && hinted(r), at + " says the knob key has TYPE");
            const Project before = *r.pj;
            const std::string was = r.label(0);
            r.ui->keyDown(Key::Spare);
            pass(r, 50);
            ok(r.label(0) == "TYPE" && r.val(0) == engineName(from),
               at + ": TYPE, and its engine: " + r.label(0) + " " + r.val(0));
            r.turn(0, to == presetEngineAt(0) ? -k : 1);
            ok(r.val(0) == engineName(to) && same(before, *r.pj),
               at + ": the name moves with the click, the sound once the hand rests");
            pass(r, 400);
            ok(r.pj->sounds[kLane].engine == to && r.ui->place() == Place::Excite && has(r.toast(), engineName(to)),
               at + ": the lane has it, and the page stays on EXCITE: " + r.toast());
            ok(r.label(0) == "TYPE" && r.val(0) == engineName(to), at + ": still TYPE while the key is down");
            r.ui->keyUp(Key::Spare);
            pass(r, 400);
            ok(first(r) && r.label(0) != "TYPE" && hinted(r),
               at + ": let go, the new engine's first page and its own knob");
            r.key(Key::SongK);
            pass(r, 1000);
            ok(same(before, *r.pj), at + ": one UNDO: " + r.toast());
            r.key(Key::Flt1);
            r.key(Key::Flt1);
            pass(r, 100);
            for (int i = 0; i < f; ++i) r.key(Key::Right);
            if (r.ui->face() != f || r.ui->mode() != Mode::Sound) {
                r.home();
                r.key(Key::Flt1);
                while (r.ui->face() != f) r.key(Key::Right);
            }
            ok(r.label(0) == was, at + " again: " + r.label(0));
            if (f + 1 < faces) r.key(Key::Right);
            pass(r, 400);
        }
    }
    {
        Rig r;
        open(r, core::unit::Fm);
        r.key(Key::Spare);
        ok(has(r.toast(), "STAYS") && r.label(0) == "TYPE", "a tap on EXCITE: " + r.toast());
        const UnitId was = r.pj->sounds[kLane].engine;
        r.turn(0, 1);
        pass(r, 1000);
        ok(r.pj->sounds[kLane].engine != was && r.label(0) == "TYPE",
           "a turn lands the next engine, and TYPE is still there");
        r.key(Key::Spare);
        ok(r.label(0) != "TYPE" && hinted(r), "tapped again: the engine's own");
        r.home();
        r.key(Key::Flt2);
        pass(r, 100);
        r.key(Key::Spare);
        ok(has(r.toast(), "NOTHING BEHIND"), "and BODY says it has nothing: " + r.toast());
    }
    {
        Rig r;
        open(r, core::unit::Prism);
        r.tp.playing = 1;
        pass(r, 100);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        for (int i = 0; i < 3 * kTypes; ++i) {
            r.ui->turn(0, i < kTypes - 1 || i >= 2 * kTypes - 1 ? 1 : -1);
            pass(r, 40);
            ok(same(before, *r.pj), "nothing on the way starts");
        }
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == presetEngineAt(kTypes - 1), "the last one lands");
        r.ui->turn(0, -kTypes);
        pass(r, 400);
        r.ui->turn(0, 1);
        pass(r, 400);
        r.ui->turn(0, 1);
        pass(r, 400);
        r.ui->keyUp(Key::Spare);
        pass(r, 400);
        ok(!same(before, *r.pj), "(and on, slowly)");
        r.key(Key::SongK);
        pass(r, 400);
        ok(same(before, *r.pj), "one UNDO is the whole visit: " + r.toast());
    }
    {
        Rig r;
        open(r, core::unit::Fm);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        r.ui->handTurn(0, 1);
        r.ui->keyUp(Key::Spare);
        ok(r.pj->sounds[kLane].engine == core::unit::Modal, "let go: it lands at once");
        const Project now = *r.pj;
        r.ui->handTurn(0, 1);
        r.ui->handTurn(0, 1);
        ok(same(now, *r.pj), "what is left of the turn moves no knob of the new engine");
        pass(r, 1000);
        r.ui->handTurn(0, 1);
        const Project mine = *r.pj;
        ok(!same(now, mine), "the next turn does");
        r.ui->keyDown(Key::Spare);
        r.ui->handTurn(0, 1);
        pass(r, 400);
        ok(same(mine, *r.pj), "the key in the middle of a turn changes no engine");
        r.ui->keyUp(Key::Spare);
        pass(r, 1000);
        r.key(Key::SongK);
        r.key(Key::SongK);
        pass(r, 1000);
        ok(same(before, *r.pj), "two UNDOs: the knob, then TYPE: " + r.toast());
        r.ui->keyDown(Key::Spare);
        r.ui->handTurn(0, 1);
        r.ui->handTurn(1, 1);
        r.ui->keyUp(Key::Spare);
        const int16_t *a = r.pj->sounds[kLane].params, *b = now.sounds[kLane].params;
        int moved = 0;
        for (int i = 0; i < cap::kSoundParams; ++i) moved += a[i] != b[i];
        ok(r.pj->sounds[kLane].engine == core::unit::Modal && moved == 1,
           "another knob straight after it is the new engine's");
    }
    {
        for (int k = 0; k < presetEngineCount(); ++k)
            for (int way : {1, -1})
                for (bool held : {false, true}) {
                    Rig r;
                    open(r, presetEngineAt((k + 3) % presetEngineCount()));
                    const Project before = *r.pj;
                    const auto to = [&](int d) {
                        if (r.ui->ps.knobKey) {
                            r.turn(0, d);
                            pass(r, 400);
                        } else {
                            r.ui->keyDown(Key::Spare);
                            r.turn(0, d);
                            pass(r, 400);
                            r.ui->keyUp(Key::Spare);
                            pass(r, 400);
                        }
                    };
                    to(-kTypes);
                    to(k + 1);
                    const std::string at = engineName(presetEngineAt(k));
                    ok(r.pj->sounds[kLane].engine == presetEngineAt(k), "(on " + at + ")");
                    if (held) r.ui->keyDown(Key::Spare);
                    for (int i : {1, 2, 5}) {
                        r.turn(i, 2);
                        pass(r, 400);
                        r.turn(i, -1);
                        pass(r, 400);
                    }
                    const Project mine = *r.pj;
                    if (k + way >= presetEngineCount()) continue;
                    to(way);
                    ok(r.pj->sounds[kLane].engine != presetEngineAt(k), "(away from " + at + ")");
                    to(-way);
                    ok(!memcmp(&mine.sounds[kLane], &r.pj->sounds[kLane], sizeof(Sound)),
                       "a sound shaped after TYPE comes back from a look at the next engine: " + at);
                    for (int i = 0; i < 16 && !same(before, *r.pj); ++i) {
                        r.ui->keyUp(Key::Spare);
                        r.key(Key::SongK);
                        pass(r, 400);
                    }
                    ok(same(before, *r.pj), "and UNDO goes all the way home: " + at);
                }
    }
    {   // VARY: the lane's own sound, or the preset on trial, is tried and then kept
        Rig r;
        open(r, core::unit::Prism);
        const Project before = *r.pj;
        const auto varies = [&](int clicks) {
            r.ui->keyDown(Key::Spare);
            ok(r.label(7) == "VARY", "behind LENGTH: " + r.label(7));
            r.turn(7, clicks);
            pass(r, 300);
            r.ui->keyUp(Key::Spare);
        };
        r.key(Key::PartK);
        varies(7);
        ok(r.sv.tries && memcmp(&r.sv.tried, &before.sounds[kLane], sizeof(Sound)) && same(before, *r.pj),
           "it is heard, and the song is as it was");
        const Sound first = r.sv.tried;
        varies(-40);
        ok(same(before, *r.pj) && r.sv.previewsOver == 1, "at 0 the lane plays its own again");
        varies(7);
        ok(memcmp(&first, &r.sv.tried, sizeof first), "and the next turn goes another way");
        r.home();
        pass(r, 100);
        ok(same(before, *r.pj) && r.sv.previewsOver == 2 && has(r.toast(), "NOT KEPT"),
           "left without a word it is gone: " + r.toast());
        r.key(Key::PartK);
        varies(7);
        r.key(Key::Ok);
        pass(r, 100);
        ok(!memcmp(&r.sv.tried, &r.pj->sounds[kLane], sizeof(Sound)), "three bars keeps what was heard: " + r.toast());
        ok(r.sv.previewsOver == 3, "and the lane plays it itself");
        r.key(Key::SongK);
        pass(r, 100);
        ok(same(before, *r.pj), "one UNDO");
        r.home();
        r.key(Key::PartK);
        r.turn(4, 2);
        pass(r, 300);
        varies(7);
        ok(r.ui->trying() == kLane && r.sv.tried.preset == r.ui->browseItem(r.ui->browseIdx()),
           "with a preset on trial, that one varies");
        r.key(Key::Ok);
        pass(r, 100);
        ok(!memcmp(r.sv.tried.params, r.pj->sounds[kLane].params, sizeof first.params) &&
               r.pj->sounds[kLane].preset == r.sv.tried.preset,
           "and is kept as it was heard: " + r.toast());
        r.key(Key::SongK);
        pass(r, 100);
        ok(same(before, *r.pj), "one UNDO again");
    }
    {
        Rig r;
        open(r, core::unit::Prism);
        const Project before = *r.pj;
        r.key(Key::PartK);
        r.turn(4, 2);
        pass(r, 300);
        ok(r.ui->trying() == kLane, "(a sound on trial)");
        r.key(Key::Flt1);
        r.ui->keyDown(Key::Spare);
        r.turn(0, 1);
        pass(r, 400);
        r.ui->keyUp(Key::Spare);
        ok(r.ui->trying() < 0 && r.pj->sounds[kLane].engine == presetEngineAt(1) && first(r),
           "TYPE ends the trial, and lands");
        r.key(Key::SongK);
        pass(r, 400);
        ok(same(before, *r.pj), "UNDO: the lane's own sound, not the one on trial: " + r.toast());
        r.home();
        r.key(Key::PartK);
        r.turn(0, -40);
        r.turn(0, 1);
        pass(r, 300);
        ok(r.ui->browseKits(), "(KITS)");
        r.key(Key::Flt1);
        r.ui->keyDown(Key::Spare);
        ok(r.label(0) == "TYPE" && r.val(0) == "PRISM", "KITS on SOUNDS is no matter here: " + r.val(0));
        r.turn(0, 1);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == presetEngineAt(1), "it lands");
        r.key(Key::PartK);
        pass(r, 100);
        r.turn(3, 1);
        pass(r, 400);
        r.ui->keyUp(Key::Spare);
        ok(r.pj->sounds[kLane].engine != presetEngineAt(1), "SOUNDS' own goes on");
        r.key(Key::SongK);
        pass(r, 400);
        ok(r.pj->sounds[kLane].engine == presetEngineAt(1), "its UNDO is its own");
        r.key(Key::SongK);
        pass(r, 400);
        ok(same(before, *r.pj), "and EXCITE's");
    }
    {
        Rig r;
        open(r, core::unit::Prism);
        setStepOn(r.pj->grounds[r.tp.pat].steps[stepPos(kLane, 2)], true);
        const Project before = *r.pj;
        r.ui->keyDown(Key::Spare);
        r.ui->keyDown(Key::Amp);
        r.turn(0, 1);
        r.ui->keyUp(Key::Amp);
        pass(r, 400);
        ok(!memcmp(&before.sounds[kLane], &r.pj->sounds[kLane], sizeof(Sound)),
           "MOD and TYPE: nothing to move: " + r.toast());
        r.ui->keyDown(Key::Clear);
        r.turn(0, 1);
        r.ui->keyUp(Key::Clear);
        pass(r, 400);
        ok(!memcmp(&before.sounds[kLane], &r.pj->sounds[kLane], sizeof(Sound)),
           "the small ring and TYPE: it has no start: " + r.toast());
        r.ui->keyUp(Key::Spare);
        r.ui->ps.openLock(r.tp.pat, kLane, 2);
        pass(r, 100);
        ok(r.ui->mode() == Mode::Sound && r.ui->ps.lockOn && !hinted(r), "(a step's lock on EXCITE)");
        r.ui->keyDown(Key::Spare);
        pass(r, 50);
        ok(r.label(0) == "TYPE" && r.cell(0).dis, "a step has no engine of its own");
        r.turn(0, 1);
        pass(r, 400);
        r.ui->keyUp(Key::Spare);
        ok(r.pj->sounds[kLane].engine == core::unit::Prism && has(r.toast(), "NOT LOCKABLE"),
           "and the lane's stays: " + r.toast());
    }
}

static void testNames() {
    Rig r;
    r.key(Key::PartK);
    ok(r.val(3) == engineName(r.pj->sounds[r.ui->sel()].engine), "SOUNDS' TYPE names the lane's engine");
    r.turn(3, 1);
    ok(has(r.toast(), GLYPH_KNOB " + TURN CHANGES TYPE"), "(the other way)");
    r.home();
    r.tap(7);
    r.key(Key::PartK);
    r.turn(3, 1);
    ok(has(r.toast(), GLYPH_KNOB " + TURN CHANGES TYPE"), "the toast asks for the knob key");
    r.farTurn(3, 1);
    ok(has(r.toast(), "LANE 8 NOW PRISM") && !has(r.toast(), "CATHODE") && partEd(*r.pj, 7).type == PT_CATHODE,
       "and says so");
    r.key(Key::SongK);
    ok(has(r.toast(), "UNDONE: LANE 8 MADE PRISM"), "the undo too: " + r.toast());
    r.home();
    r.tap(1);
    r.ui->keyDown(Key::Shift);
    r.ui->turn(2, 1);
    r.ui->keyUp(Key::Shift);
    r.ui->keyDown(Key::Shift);
    r.ui->turn(2, -1);
    r.ui->keyUp(Key::Shift);
    ok(!has(r.toast(), "CATHODE") && has(r.toast(), "MADE PRISM"), "SOUND's toast: " + r.toast());
}

// So that a drag goes to the nearer value (web/src/web_api.cpp wb_knob_to)
static void testKnobStops() {
    Rig r;
    float stop = -1.0f;
    ok(r.ui->knobPlace(0, &stop) >= 0.0f && fabs(stop - 1.0f / 200.0f) < 1e-6f,
       "TEMPO has 200 steps between its stops");
    r.house(0);
    r.ui->knobPlace(5, &stop);
    r.home();
    ok(fabs(stop - 1.0f / (float)cap::kMaxSteps) < 1e-6f, "LENGTH, up to all a lane holds");
    r.key(Key::Sub);
    r.ui->knobPlace(1, &stop);
    r.home();
    ok(fabs(stop - 1.0f / 16.0f) < 1e-6f, "HITS, as many as the lane has steps");
    r.ui->knobPlace(5, &stop);
    ok(stop == 0.0f, "LEVEL: too fine to matter");
    r.tap(9);
    r.soundKey(Key::Osc2);
    ok(r.ui->mode() == Mode::Sound && r.ui->page() == PG_SLC, "the SLICE page");
    r.ui->knobPlace(0, &stop);
    ok(fabs(stop - 0.5f) < 1e-6f, "MODE is a list of three");
    r.ui->knobPlace(7, &stop);
    ok(fabs(stop - 0.25f) < 1e-6f, "GRID is a list of five");
    r.turn(0, 1);
    r.ui->tick();
    r.step(1);
    ok(r.ui->mode() == Mode::Notes && r.ui->stepSub(), "NOTES on a sliced lane");
    ok(r.ui->knobPlace(1, &stop) == 0.0f && stop > 0.0f, "STEP SLICE has a place: no lock, at the bottom");
    r.soundKey(Key::Osc1);
    ok(r.ui->page() == PG_SMP, "the SAMPLE page");
    r.ui->knobPlace(3, &stop);
    ok(fabs(stop - 0.5f) < 1e-6f, "PLAY is a list of three");
    r.mixPage(MixPages::Pump);
    r.ui->knobPlace(0, &stop);
    ok(fabs(stop - 1.0f / (float)(kLanes - 1)) < 1e-6f, "PUSHED BY is a list of the lanes: " + std::to_string(stop));
    r.ui->knobPlace(1, &stop);
    ok(stop == 0.0f, "and LENGTH is not");
    r.ui->knobPlace(-1, &stop);
    ok(stop == 0.0f, "no such knob, no stops");
    Rig t;
    t.step(1);
    t.ui->knobPlace(2, &stop);
    ok(stop == 1.0f, "VOICING is one of two");
}

// A step can lock its part's sends and amp knobs: held for the step, then let go.
static void testFxLocks() {
    {   // the sound locks still go with the note
        Rig r;
        auto a = laneEd(*r.pj, 0, 0);
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        a.mute = 0;
        a.eu = 0;
        a.n = 8;
        a.arp.mode = 0;
        for (auto s : a.st) {
            s.ov = 0;
            s.chord = 0;
        }
        a.st[0].ov = 1;
        a.st[1].ov = 1;
        a.st[2].ov = 1;
        a.st[0].setLock(lockKey(PG_FLT1, 1), 99);
        a.st[0].setLock(lockKey(PG_FXSEND, 0), 100);
        a.st[0].setLock(lockKey(PG_FXSEND, 1), 70);   // COLOUR's delay and reverb sends lock; amps and chorus do not
        a.st[1].setLock(lockKey(PG_FXSEND, 1), 40);
        const double dur = 44100.0 * 60 / r.pj->bpm / 4;
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run((int)(dur * 3.5 / 32));
        ok(!r.rec.ons.empty() && r.rec.ons[0].nLocks == 1 && r.rec.ons[0].locks[0].key == lockKey(PG_FLT1, 1),
           "the note carries only the sound lock");
        std::vector<Rec::Fx> sets, rels;
        for (auto& x : r.rec.fxs) (x.set ? sets : rels).push_back(x);
        ok(sets.size() == 2 && rels.size() == 2, "two locked steps: two sets, two releases");
        ok(sets[0].n == 2 && sets[0].part == a.part && sets[0].lane == 0 && sets[0].at == 0,
           "step 1: its two effects locks are set at the step's start");
        auto near1 = [](uint64_t x, double y) { return (double)x >= y - 1.0 && (double)x <= y + 1.0; };
        ok(rels[0].token == sets[0].token && near1(rels[0].at, dur * 1.12),
           "and let go as step 2 starts (swung 12%), by the same token");
        ok(sets[1].n == 1 && sets[1].token != sets[0].token && near1(sets[1].at, dur * 1.12),
           "step 2 sets its own at that moment");
        ok(rels[1].token == sets[1].token && near1(rels[1].at, dur * 2.0),
           "and lets go as step 3 starts, with its own token");
        ok(r.rec.fxs.size() == 4, "a step with no effects lock sends nothing (step 3)");
        r.tp.playing = 0;
        r.run(1);
        r.rec.fxs.clear();
        r.rec.releaseAll = 0;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.tp.playing = 1;
        r.run(2);
        r.tp.playing = 0;
        r.run(1);
        ok(r.rec.releaseAll >= 1, "STOP lets go of every effects lock");
        r.run((int)(dur * 2 / 32));
        bool lateRelease = false;
        for (auto& x : r.rec.fxs) lateRelease = lateRelease || !x.set;
        ok(!lateRelease, "and the step's own release is not delivered later");
        ok(r.seq->pending() == 0, "nothing is left in the queue");
    }

    {
        Rig r;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 8;
        for (auto s : a.st) {
            s.ov = 0;
            s.chord = 0;
            s.clearLocks();
        }
        a.st[0].ov = 1;
        a.st[0].chord = 10;
        a.st[0].strum = 40;
        a.st[0].setLock(lockKey(PG_FXSEND, 0), 90);
        a.st[2].ov = 1;
        a.st[2].chord = 1;
        a.arp.mode = 0;
        a.st[2].setLock(lockKey(PG_FXSEND, 1), 90);
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run((int)(44100.0 * 60 / 118 / 4 * 4 / 32));
        int sets = 0, rels = 0;
        for (auto& x : r.rec.fxs) (x.set ? sets : rels) += 1;
        ok(sets == 2 && rels == 2 && r.rec.ons.size() >= 8,
           "a 5-note strummed chord and a triad: two sets, two releases (" + std::to_string(sets) + "/" +
               std::to_string(rels) + ", " + std::to_string(r.rec.ons.size()) + " notes)");
        a.arp.mode = 1;
        a.arp.rate = 5;
        a.arp.oct = 2;
        r.tp.playing = 0;
        r.run(2000);
        r.rec.fxs.clear();
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.tp.playing = 1;
        r.run((int)(44100.0 * 60 / 118 / 4 * 1.5 / 32));
        sets = 0;
        for (auto& x : r.rec.fxs) sets += x.set;
        ok(sets == 1, "an arpeggio of eight notes over a step: still one set: " + std::to_string(sets));
    }
    {
        Rig r;
        r.pj->bpm = 120;
        r.pj->swing = 50;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        auto a = laneEd(*r.pj, 0, 0);
        a.mute = 0;
        a.eu = 0;
        a.n = 8;
        a.arp.mode = 0;
        for (auto s : a.st) {
            s.ov = 0;
            s.chord = 0;
            s.clearLocks();
        }
        for (int i = 0; i < 4; ++i) {
            a.st[i].ov = 1;
            a.st[i].setLock(lockKey(PG_FXSEND, 0), (int16_t)(20 + i));
        }
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        r.run((int)(44100.0 * 60 / 120 / 4 * 4.2 / 32));
        std::vector<Rec::Fx> sets, rels;
        for (auto& x : r.rec.fxs) (x.set ? sets : rels).push_back(x);
        ok(sets.size() == 4 && rels.size() >= 3, "four locked steps, their releases");
        bool exact = true;
        for (size_t k = 0; k + 1 < sets.size() && k < rels.size(); ++k) {
            const int64_t d = (int64_t)rels[k].at - (int64_t)sets[k + 1].at;
            exact = exact && d >= -1 && d <= 1 && rels[k].token == sets[k].token;
        }
        ok(exact, "at 50% swing each lock lets go as the next step starts (not later, not inside it)");
    }
    {   // a full queue: a set never goes in without its release
        Rig r;
        r.pj->bpm = 240;
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) {
                l.mute = 0;
                l.eu = 0;
                l.n = 16;
                l.arp.mode = 0;
            }
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true)
                for (int i = 0; i < 16; ++i) {
                    l.st[i].clearLocks();
                    l.st[i].ov = 1;
                    l.st[i].chord = 10;
                    l.st[i].gate = 127;
                    l.st[i].setLock(lockKey(PG_FXSEND, 1), 50);
                }
        r.tp.playing = 1;
        r.tp.gstep = -1;
        r.tp.pstep = 0;
        int peak = 0;
        for (int b = 0; b < 400; ++b) {
            r.run(1);
            peak = r.seq->pending() > peak ? r.seq->pending() : peak;
        }
        for (int l_i = 0; l_i < kLanes; ++l_i)
            if (auto l = laneEd(*r.pj, 0, l_i); true) l.mute = 1;
        for (int b = 0; b < 3000; ++b) r.run(1);
        ok(peak >= 150,
           "ten lanes of 5-note chords at full gate keep the queue busy: peak " + std::to_string(peak) + " of 256");
        ok(r.seq->pending() == 0 && r.rec.active() == 0,
           "and every lock was let go: " + std::to_string(r.rec.active()) + " held, " +
               std::to_string(r.seq->pending()) + " pending");
    }
    {
        Rig r;
        r.house(0);
        auto a = r.ln();
        a.eu = 0;
        a.n = 8;
        r.lockStep(2, Key::Mixer);
        ok(r.ui->lockOpen(), "a held step and MIX open its lock");
        r.mixPage(MixPages::SendA);
        ok(r.ui->lockOpen(), "MIX and its pages keep the lock open");
        r.turn(1, 6);
        ok(a.st[2].lockValue(fxk(FX_DELAY, 2), -1) == r.pj->fx.delay[2] + 6 && r.cell(1).lock,
           "a knob locks on the step; the project's own is not touched");
        const Sound was = r.pj->sounds[r.ui->part()];
        r.turn(7, 6);
        ok(r.cell(7).lock && !memcmp(&was, &r.pj->sounds[r.ui->part()], sizeof was),
           "the lane's send locks there too, and the sound keeps its own");
        r.mixPage(MixPages::Filter);
        r.turn(0, 30);
        ok(a.st[2].hasLock(fxk(FX_PUNCH, kPunchAmount)) &&
               r.pj->fx.punch[kPunchAmount] == fxDefault(FX_PUNCH, kPunchAmount),
           "PUNCH locks too");
        r.mixPage(MixPages::Comp);
        r.turn(0, -2);
        ok(a.st[2].lockValue(fxk(FX_COMP, 1), -1) == r.pj->fx.comp[1] - 2, "COMP THRESH locks on the step");
        r.key(Key::Mixer);
        ok(r.ui->mode() == Mode::Mixer && !r.ui->wholeMix() && r.ui->lockOpen(),
           "from everything's half to the lane's, and the lock stays");
        r.marked(Key::Clear);
        ok(a.st[2].nLocks == 0, "CLEAR clears the step's locks, effects included");
        r.key(Key::Sub);
        r.ui->tick();
        ok(r.ui->mode() == Mode::Step && !r.ui->lockOpen(), "STEP goes back to the step, the lock closed");
        r.mixPage(MixPages::Comp);
        r.turn(0, 3);
        ok(r.pj->fx.comp[1] == fxDefault(FX_COMP, 1) + 3 && !a.st[2].hasLock(fxk(FX_COMP, 1)),
           "and without one a knob there sets the project's own");
    }
    {
        Project* v = new Project;
        Project* out = new Project;
        Project* scratch = new Project;
        makeDefaultProject(*v);
        auto s = laneEd(*v, 0, 0).st[3];
        s.clearLocks();
        s.setLock(fxk(FX_PUNCH, kPunchAmount), 90);
        s.setLock(fxk(FX_AMP, 5), 33);
        ok(!s.setLock(fxk(FX_AMP, 0), 2), "MODEL has no lock key");
        s.setLock(lockKey(PG_FXSEND, 3), 5);
        s.setLock(fxk(FX_COMP, kFxDuckDepth), 40);   // DUCK DEPTH, a shared effect
        s.setLock(lockKey(PG_FXSEND, 1), 127);
        auto s2 = laneEd(*v, 0, 0).st[4];
        s2.clearLocks();
        s2.setLock(lockKey(PG_FXSEND, 0), 300);
        s2.setLock(fxk(FX_AMP, 7), 999);
        s2.setLock(fxk(FX_AMP, 2), -5);
        MemSink sink;
        writeProject(*v, sink);
        MemSource src(sink.bytes);
        ok(readProject(src, *scratch, *out), "a project with effects locks reads back");
        auto g = laneEd(*out, 0, 0).st[3];
        ok(g.lockValue(lockKey(PG_FXSEND, 1), -1) == 127, "the reverb send is kept");
        ok(g.lockValue(fxk(FX_PUNCH, kPunchAmount), -1) == 90 && g.lockValue(fxk(FX_AMP, 5), -1) == 33 &&
               g.lockValue(fxk(FX_COMP, kFxDuckDepth), -1) == 40 && !g.hasLock(lockKey(PG_FXSEND, 3)) && g.nLocks == 4,
           "PUNCH, an amp knob and DUCK DEPTH are kept by their ParamId; the spare send has none: " +
               std::to_string(g.nLocks));
        auto g2 = laneEd(*out, 0, 0).st[4];
        ok(g2.lockValue(lockKey(PG_FXSEND, 0), -1) == 127,
           "a value past the knob's range is held to it: " + std::to_string(g2.lockValue(lockKey(PG_FXSEND, 0), -1)));
        delete v;
        delete out;
        delete scratch;
    }
}

static void loadInBrowse(Rig& r, int id) {
    r.key(Key::PartK);
    int row = -1;
    for (int i = 0; i < r.ui->browseCount(); ++i)
        if (r.ui->browseItem(i) == id) row = i;
    while (r.ui->browseIdx() < row) r.key(Key::Right);
    r.key(Key::Ok);
}
// Read back the way a sequencer would
struct MidiNote {
    int track, ch, note, vel;
    uint32_t on, off;
};
struct MidiFile {
    int format = -1, tracks = -1, ppq = 0;
    uint32_t tempo = 0, lastTick = 0;
    std::vector<std::string> names;
    std::vector<MidiNote> notes;
    bool bad = false;
    std::string why;
    explicit MidiFile(const std::vector<uint8_t>& b) {
        size_t p = 0;
        const auto be = [&](int n) {
            uint32_t v = 0;
            while (n--) {
                if (p >= b.size()) {
                    fail("ran off the end");
                    return v;
                }
                v = (v << 8) | b[p++];
            }
            return v;
        };
        if (b.size() < 14 || memcmp(b.data(), "MThd", 4)) {
            fail("no MThd");
            return;
        }
        p = 4;
        if (be(4) != 6) fail("header length");
        format = (int)be(2);
        tracks = (int)be(2);
        ppq = (int)be(2);
        for (int t = 0; t < tracks && !bad; ++t) {
            if (p + 8 > b.size() || memcmp(&b[p], "MTrk", 4)) {
                fail("no MTrk");
                return;
            }
            p += 4;
            const uint32_t length = be(4);
            const size_t end = p + length;
            if (end > b.size()) {
                fail("track past the end");
                return;
            }
            uint32_t tick = 0;
            std::map<int, std::vector<size_t>> open;
            bool ended = false;
            std::string name;
            while (p < end && !bad) {
                uint32_t d = 0;
                uint8_t c;
                do {
                    c = b[p++];
                    d = (d << 7) | (c & 0x7F);
                } while ((c & 0x80) && p < end);
                tick += d;
                const uint8_t st = b[p++];
                if (st == 0xFF) {
                    const uint8_t kind = b[p++];
                    uint32_t n = 0;
                    do {
                        c = b[p++];
                        n = (n << 7) | (c & 0x7F);
                    } while (c & 0x80);
                    if (kind == 0x51) tempo = (uint32_t)((b[p] << 16) | (b[p + 1] << 8) | b[p + 2]);
                    if (kind == 0x03) name.assign((const char*)&b[p], n);
                    if (kind == 0x2F) ended = true;
                    p += n;
                } else if ((st & 0xF0) == 0x90 && b[p + 1]) {
                    open[(st & 15) * 128 + b[p]].push_back(notes.size());
                    notes.push_back({t, st & 15, b[p], b[p + 1], tick, 0});
                    p += 2;
                } else if ((st & 0xF0) == 0x80) {
                    auto& o = open[(st & 15) * 128 + b[p]];
                    if (o.empty()) {
                        fail("a note off with no note on");
                        return;
                    }
                    notes[o.front()].off = tick;
                    o.erase(o.begin());
                    p += 2;
                } else {
                    fail("an event that should not be here");
                    return;
                }
                if (tick > lastTick) lastTick = tick;
            }
            if (p != end || !ended) fail("a track that does not end where it says");
            for (auto& kv : open)
                if (!kv.second.empty()) fail("a note with no end");
            names.push_back(name);
        }
    }
    void fail(const char* w) {
        if (!bad) why = w;
        bad = true;
    }
};

static void testMidiExport() {
    Project* pj = new Project;
    Project* work = new Project;
    SampleLib* lib = new SampleLib;
    std::vector<int16_t> store(kFactoryFrames);
    buildFactorySamples(*lib, store.data(), store.size());
    const auto make = [&](int song, MemSink& out) {
        *work = *pj;
        return writeSongMidi(*work, song, lib, out);
    };

    // one lane, one bar, twice: every tick can be worked out by hand
    makeNewProject(*pj);
    pj->bpm = 120;
    pj->swing = 0;
    laneEd(*pj, 0, 0).root = 40;
    for (const int i : {0, 4, 8, 12}) laneEd(*pj, 0, 0).st[i].ov = 1;
    laneEd(*pj, 0, 0).st[8].note = 7;
    laneEd(*pj, 0, 0).st[8].vel = 64;
    pj->sounds[0].midiCh = 12;   // on a shared channel a lane is its trigger note
    pj->grounds[0].bars = 2;
    MemSink a;
    ok(make(0, a), "a Ground makes a file");
    MidiFile m(a.bytes);
    ok(!m.bad, "the file reads back: " + m.why);
    if (m.notes.size() < 8) return;
    ok(m.format == 1 && m.tracks == 2 && m.ppq == kMidiPpq, "type 1, the tempo track and one lane");
    ok(m.tempo == 500000, "120 BPM is 500,000 microseconds a beat: " + std::to_string(m.tempo));
    ok(m.notes.size() == 8, "four notes, twice: " + std::to_string(m.notes.size()));
    bool times = true;
    for (size_t i = 0; i < m.notes.size(); ++i) times = times && m.notes[i].on == i * kMidiPpq && m.notes[i].ch == 11;
    ok(times, "each on its beat, on the lane's MIDI channel");
    ok(m.notes[0].note == 40 && m.notes[2].note == 47 && m.notes[2].vel < m.notes[0].vel,
       "the root, a step's own note and its velocity");
    ok(m.notes[0].off > m.notes[0].on && m.notes[0].off < m.notes[1].on, "a note ends at its gate");
    {   // app::bpmOf: the same ticks, its own microseconds a beat
        pj->grounds[0].bpm = 90;
        MemSink o;
        ok(make(0, o), "a Ground with its own tempo makes a file");
        MidiFile f(o.bytes);
        ok(!f.bad && f.tempo == 666667, "its own 90 BPM is 666,667 microseconds a beat: " + std::to_string(f.tempo));
        bool same = f.notes.size() == m.notes.size();
        for (size_t i = 0; same && i < f.notes.size(); ++i)
            same = f.notes[i].on == m.notes[i].on && f.notes[i].off == m.notes[i].off;
        ok(same,
           "every note on the tick it had at the project's tempo (the loop's true length): " +
               std::to_string(f.notes.size()));
        ok(f.lastTick == m.lastTick, "the file ends on the same tick: " + std::to_string(f.lastTick));
        pj->grounds[0].bpm = kFollowBpm;
    }
    ok(m.names[1] == "Lane 1 Part A", "the track says what it is: " + m.names[1]);

    pj->swing = 50;
    MemSink sw;
    make(0, sw);
    pj->swing = 0;
    laneEd(*pj, 0, 1).st[0].ov = 1;
    laneEd(*pj, 0, 1).st[1].ov = 1;
    laneEd(*pj, 0, 0).st[0].chord = 2;
    laneEd(*pj, 0, 8).st[0].ov = 1;
    laneEd(*pj, 0, 8).st[0].note = 2;
    MemSink c;
    make(0, c);
    MidiFile mc(c.bytes);
    int at0 = 0;
    for (const MidiNote& n : mc.notes) at0 += n.track == 1 && n.on == 0;
    ok(!mc.bad && mc.tracks == 4 && at0 == 3, "a chord is its three notes, and each lane with notes has a track");
    bool drum = false;
    for (const MidiNote& n : mc.notes) drum = drum || (n.track == 3 && n.note == noteOut(*pj, 8, 2, true));
    ok(drum && mc.names[3].find("Lane 9") == 0 &&
           mc.names[3].find(lib->items[laneEd(*pj, 0, 8).sample()].name) != std::string::npos,
       "a sampler lane is what its MIDI out sends, named after its sample: " + mc.names[3]);
    MidiFile ms(sw.bytes);
    ok(!ms.bad && ms.notes[1].on == m.notes[1].on, "swing moves the off-beat sixteenths, not the beats");

    laneEd(*pj, 0, 0).st[4].prob = 50;
    MemSink p1, p2;
    make(0, p1);
    make(0, p2);
    ok(p1.bytes == p2.bytes, "the same project makes the same file");

    MemSink none;
    ok(!make(kGrounds, none) && none.bytes.empty(), "no such Ground makes no file");
    ok(!make(kRowSong, none) && none.bytes.empty(), "no row makes no file");
    {   // Ground 1 twice at 120, then Ground 2 once at 60
        Project* q = new Project;
        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        for (int g = 0; g < 2; ++g) {
            auto n = laneEd(*q, g, 0);
            n.root = 48;
            n.st[0].ov = 1;
            q->grounds[g].bars = 1;
        }
        q->grounds[1].bpm = 60;
        q->sounds[0].midiCh = 0;
        rowSlotInsert(*q, 0, 0);
        rowSlotInsert(*q, 1, 1);
        q->row[0].times = 2;
        q->rowLoop = 1;
        MemSink o;
        *work = *q;
        const bool made = writeSongMidi(*work, kRowSong, lib, o);
        MidiFile f(o.bytes);
        const uint32_t bar = 16 * kMidiPpq / 4;
        ok(made && !f.bad && f.notes.size() == 3 && f.notes[0].on == 0 && f.notes[1].on == bar &&
               f.notes[2].on == 2 * bar,
           "the row as MIDI: a note at the start of each of its three bars, the slow bar's on its own bar line: " +
               std::to_string(f.notes.size()));
        ok(f.lastTick == 3 * bar && f.tempo == 1000000,
           "three bars long, once through though it loops, and the tempo track ends on Ground 2's 60: " +
               std::to_string(f.tempo));
        delete q;
    }

    for (const int lanes : {1, 2}) {
        Project* q = new Project;
        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        for (int l = 0; l < lanes; ++l) {
            auto n = laneEd(*q, 0, l);
            n.root = 48;
            for (const int s : {0, 4, 8, 12}) {
                n.st[s].ov = 1;
                n.st[s].note = (int8_t)s;
            }
            q->sounds[l].midiCh = 0;
        }
        q->grounds[0].bars = 1;
        MemSink o;
        *work = *q;
        writeSongMidi(*work, 0, lib, o);
        MidiFile f(o.bytes);
        std::map<int, int> pitches;
        for (const MidiNote& n : f.notes) ++pitches[n.note];
        ok(!f.bad && pitches.size() == 4, "lanes with MIDI off keep their notes: " + std::to_string(pitches.size()));
        delete q;
    }
    {
        Project* q = new Project;
        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        auto n = laneEd(*q, 0, 0);
        n.arp.mode = 1;
        n.arp.rate = 5;
        n.arp.oct = 2;
        n.arp.gate = 5;
        n.st[0].ov = 1;
        q->grounds[0].bars = 1;
        MemSink o;
        *work = *q;
        writeSongMidi(*work, 0, lib, o);
        MidiFile f(o.bytes);
        int zero = 0;
        for (const MidiNote& e : f.notes) zero += e.off <= e.on;
        ok(!f.bad && !f.notes.empty() && zero == 0, "an arpeggio's short notes have a length");

        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        laneEd(*q, 0, 7).st[0].ov = 1;
        q->grounds[0].bars = 3;
        MemSink e2;
        *work = *q;
        writeSongMidi(*work, 0, lib, e2);
        MidiFile f2(e2.bytes);
        ok(!f2.bad && f2.lastTick == 3 * 16 * kMidiPpq / 4,
           "a Ground that ends in rests is its whole length: " + std::to_string(f2.lastTick));

        // an export works in the slicer's room (app/Workroom.h), so a search it falls into begins again
        const uint32_t rate = 44100, frames = 2 * rate;
        std::vector<int16_t> beat(frames);
        for (uint32_t i = 0; i < frames; ++i)
            beat[i] = (int16_t)(20000.0f * expf(-(float)(i % 11025) / 1500.0f) * sinf((float)i * 0.09f));
        SliceMap whole{}, parts{};
        const int want = detectSlices(beat.data(), frames, rate, 64, 0, whole);
        int more = 0, calls = 0;
        for (; !more && calls < 100; ++calls) {
            more = detectSlices(beat.data(), frames, rate, 64, 0, parts, frames / 8);
            if (calls != 4) continue;
            *work = *q;
            MemSink e3;
            writeSongMidi(*work, 0, lib, e3);
        }
        if (!more) more = detectSlices(beat.data(), frames, rate, 64, 0, parts);
        ok(want == 8 && more == want && !memcmp(&whole, &parts, sizeof whole),
           "a MIDI export in the middle of a search for slices changes nothing: " + std::to_string(more) + " of " +
               std::to_string(want));

        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        auto h = laneEd(*q, 0, 0);
        h.root = 48;
        for (int s = 0; s < 8; ++s) {
            h.st[s].ov = 1;
            h.st[s].gate = 64;
        }
        q->grounds[0].bars = 1;
        MemSink e3;
        *work = *q;
        writeSongMidi(*work, 0, lib, e3);
        MidiFile f3(e3.bytes);
        int over = 0;
        for (size_t i = 0; i + 1 < f3.notes.size(); ++i) over += f3.notes[i].off > f3.notes[i + 1].on;
        ok(!f3.bad && f3.notes.size() == 8 && over == 0,
           "a repeated note ends before it starts again: " + std::to_string(over));

        // lanes 8 to 10 start on one channel: a kick is its trigger note
        makeNewProject(*q);
        q->bpm = 120;
        q->swing = 0;
        q->sounds[7].role = (uint8_t)Role::Kick;
        q->sounds[8].role = (uint8_t)Role::Lead;
        for (const int l : {7, 8})
            for (const int s : {0, 4, 8}) {
                auto e = laneEd(*q, 0, l);
                q->grounds[0].lanes[l].pitch = (uint8_t)Follow::Free;
                e.root = 60;
                e.st[s].ov = 1;
                e.st[s].note = (int8_t)s;
            }
        q->grounds[0].bars = 1;
        MemSink e4;
        *work = *q;
        writeSongMidi(*work, 0, lib, e4);
        MidiFile f4(e4.bytes);
        std::set<int> kick, lead, lanes;
        for (const Sound& so : q->sounds) lanes.insert(so.midiCh - 1);
        for (const MidiNote& n : f4.notes)
            (n.ch == 9 ? kick : lead).insert(n.note),
                ok(n.ch == 9 || !lanes.count(n.ch), "a tune's channel is no other lane's: " + std::to_string(n.ch + 1));
        ok(q->sounds[8].midiCh == 10 && channelOut(*q, 8) == 9 &&
               std::any_of(f4.notes.begin(), f4.notes.end(), [](const MidiNote& n) { return n.ch == 8; }) &&
               kick == std::set<int>{36} && lead == std::set<int>{60, 64, 68},
           "a lead on the drums' channel keeps its notes in the file: " + std::to_string(lead.size()));

        delete q;
    }
    laneEd(*pj, 0, 0).mute = 1;
    MemSink mu;
    make(0, mu);
    MidiFile mm(mu.bytes);
    bool lane1 = false;
    for (const std::string& n : mm.names) lane1 = lane1 || n.find("Lane 1 ") == 0;
    ok(!lane1, "a muted lane is not in the file, as it is not in the song");

    struct Refuse : ByteSink {
        size_t left;
        explicit Refuse(size_t n) : left(n) {}
        bool write(const void*, size_t n) override {
            if (n > left) return false;
            left -= n;
            return true;
        }
    };
    {
        Refuse r(40);
        *work = *pj;
        ok(!writeSongMidi(*work, 0, lib, r), "a card that refuses is reported");
    }

    for (int i = 0; i < kFactoryProjects; ++i) {
        if (i - kFactoryProjects == kEmptyRow) continue;
        makeFactoryProject(i, *pj);
        MemSink f;
        const std::string name = factoryProjectName(i);
        ok(make(0, f), name + " makes a file");
        MidiFile mf(f.bytes);
        ok(!mf.bad, name + " reads back: " + mf.why);
        ok(mf.notes.size() > 10, name + ": notes: " + std::to_string(mf.notes.size()));
        const uint32_t ticks = (uint32_t)(pj->grounds[0].bars * cap::kStepsPerBar * kMidiPpq / 4);
        ok(mf.lastTick >= ticks - kMidiPpq && mf.lastTick <= ticks + 4 * kMidiPpq,
           name + " is the Ground's length: " + std::to_string(mf.lastTick) + " of " + std::to_string(ticks));
    }
    delete pj;
    delete work;
    delete lib;
}

// CATHODE is gone: its lanes load as any engine this build lacks, values and locks as the file has them;
// the CLOCK it kept on its first sound is the project's own, and stays.
static void testCathodeProject() {
    Rig r;
    makeDefaultProject(*r.pj);
    Ground& g = r.pj->grounds[0];
    for (int lane : {0, 2}) {
        Sound& s = r.pj->sounds[lane];
        s.engine = core::unit::Cathode;
        app::defaultSynthPages(audio::sounds::synthPages(*r.pj, lane));
        s.params[PG_FLT1 * kParamsPerPage + 1] = 64;
        s.voices = 3;
        s.midiCh = 9;
        s.colour[engines::colour::PAN] = -300;
    }
    g.nLocks = 0;
    ok(setLock(g, stepPos(0, 3), 25, 100) && setLock(g, stepPos(0, 3), (uint8_t)(kLockColour + 1), 50) &&
           setLock(g, stepPos(1, 2), 5, 300),
       "locks set");
    r.memory();
    r.shiftKey(Key::Ok);
    r.sv.now += 1000;
    r.key(Key::Ok);
    ok(has(r.toast(), "LOADED") && !has(r.toast(), "CONVERTED"),
       "a project with CATHODE lanes loads as any other: " + r.toast());
    for (int lane : {0, 2}) {
        const Sound& s = r.pj->sounds[lane];
        ok(s.engine == core::unit::Cathode && s.params[PG_FLT1 * kParamsPerPage + 1] == 64,
           "a CATHODE lane stays that engine's, with its values");
        ok(s.voices == 3 && s.midiCh == 9 && s.colour[engines::colour::PAN] == -300,
           "and its own voices, MIDI channel and place");
    }
    ok(lockValue(g, stepPos(0, 3), 25, -1) == 100 &&
           lockValue(g, stepPos(0, 3), (uint8_t)(kLockColour + 1), -1) == 50 &&
           lockValue(g, stepPos(1, 2), 5, -1) == 300,
       "every lock stays");
}

static void testGlobalAndMod() {
    Rig r;
    r.info();
    const Project song = *r.pj;
    ok(r.labels(0) == "CLOCK IN,KEYS PLAY,THRU,SENDS" && r.labels(4) == "PULSES IN,RATE IN,RATE OUT,PULSES OUT",
       "CABLES: MIDI over SYNC, " + r.labels(0) + "," + r.labels(4));
    ok(r.val(0) == "IGNORE" && r.val(1) == "LANE ON SCREEN" && r.val(3) == "ALL" && r.val(5) == "2 A BEAT" &&
           r.val(6) == "2 A BEAT" && r.val(7) == "WITH PLAY",
       "a new instrument leads, and sends all");
    r.turn(0, 5);
    r.turn(5, 30);
    ok(r.val(0) == "FOLLOW" && r.val(5) == "48 A BEAT" && r.tp.wires.rateIn() == 48,
       "a turn stops at the last choice: " + r.val(5));
    r.ui->keyDown(Key::Spare);
    ok(r.label(0) == "SONG CHANGE" && r.val(0) == "OFF" && r.label(1) == "CHORDS ON" && r.val(1) == "CH 16",
       "KNOBS held: " + r.label(0) + ", " + r.label(1));
    r.turn(1, -30);
    ok(r.val(1) == "OFF", "no channel sets the chord");
    r.ui->keyUp(Key::Spare);
    ok(!memcmp(&song, r.pj, sizeof(Project)), "none of it is the song's");
    {   // CABLES.TXT stores names and places: neither may move, a new one goes at the end
        const char* const kKept[] = {"CLOCK IN:IGNORE,FOLLOW",
                                     "PULSES IN:IGNORE,FOLLOW",
                                     "RATE IN:1 A BEAT,2 A BEAT,4 A BEAT,8 A BEAT,24 A BEAT,48 A BEAT",
                                     "SENDS:ALL,CLOCK+START,NOTES+CLOCK,NOTES,OFF",
                                     "RATE OUT:1 A BEAT,2 A BEAT,4 A BEAT,8 A BEAT,24 A BEAT,48 A BEAT",
                                     "PULSES OUT:WITH PLAY,ALWAYS,OFF",
                                     "KEYS PLAY:LANE ON SCREEN,BY CHANNEL",
                                     "THRU:OFF,ON",
                                     "SONG CHANGE:OFF,ON",
                                     "CHORDS ON:"};
        int i = 0;
        for (const char* kept : kKept) {
            std::string now = std::string(kWires[i].name) + ":";
            for (int c = 0; kWires[i].choices && c <= kWires[i].top; ++c)
                now += std::string(c ? "," : "") + kWires[i].choices[c];
            ok(!now.compare(0, strlen(kept), kept), "a kept setting means what it did: " + now);
            ++i;
        }
    }
    r.tp.playing = 1;
    r.ui->midiKnobs();
    ok(r.sv.cableWrites == 0, "nothing is written while it plays");
    r.tp.playing = 0;
    r.ui->midiKnobs();
    ok(r.sv.cableWrites == 0, "nor on every click");
    r.sv.now += 1000;
    r.ui->midiKnobs();
    r.ui->midiKnobs();
    ok(r.sv.cableWrites == 1 && has(r.sv.cables, "CLOCK IN 1\n") && has(r.sv.cables, "CHORDS ON 0\n"),
       "stopped it is, once: " + r.sv.cables);
    {
        Wires w;
        w.parse(r.sv.cables.c_str());
        ok(w == r.tp.wires, "and reads back the same");
        for (const char* bad : {"", "CLOCK IN", "CLOCK IN x", "CLOCK IN 9\nSENDS 77777777777777\nTEA 2", "CLOCK IN2"}) {
            w.set(Wire::Sends, 3);
            w.parse(bad);
            ok(w == Wires(), std::string("a line that is none changes nothing: ") + bad);
        }
        w.reset();
        w.parse(
            "\xEF\xBB\xBF"
            "CLOCK IN 1\r\nTHRU 1\r\n");
        ok(w.get(Wire::ClockIn) == 1 && w.get(Wire::Thru) == 1, "an editor's mark before it is no line");
        Rig u;
        u.sv.cables = r.sv.cables;
        u.ui->readControllers();
        ok(u.tp.wires == r.tp.wires, "the next start has it");
        u.ui->midiKnobs();
        ok(u.sv.cableWrites == 0, "and writes nothing");
    }
    r.home();
    leader(r.tp, 2);
    r.tp.clockExt = 2;
    r.key(Key::Play);
    ok(has(r.toast(), "WAITING FOR SYNC"), "PLAY says what it waits for: " + r.toast());
    {
        const auto waits = [&] {
            UiFrameState f;
            r.ui->tick();
            r.ui->frame(f);
            return std::string(f.tp.waitsFor ? f.tp.waitsFor : "");
        };
        r.sv.now += 60000;
        ok(waits() == "SYNC" && r.toast().empty(),
           "a minute later the transport still says what it waits for: " + waits());
        for (int s = 0; s < 8; ++s) {   // the slowest tempo there is
            r.tp.gstep = s;
            r.tp.shownStep = (int16_t)s;
            ok(waits().empty(), "the clock came: it plays");
            r.sv.now += 375;
        }
        ok(waits().empty(), "nor between two of the slowest steps");
        r.sv.now += 2000;
        ok(waits() == "SYNC", "the clock stands still: it waits again");
        r.tp.gstep = 8;
        r.tp.shownStep = 8;
        ok(waits().empty(), "and plays on");
        r.sv.now += 2000;
        ok(waits() == "SYNC", "it stands still once more");
        r.tp.gstep = 0;
        r.tp.playGen = r.tp.playGen + 1;   // Instrument::fromTheTop: a new run, the same step shown
        ok(waits().empty(), "and begins again on the step it stopped on");
        r.key(Key::Stop);
        ok(waits().empty(), "stopped, it waits for nobody");
    }
    {
        const int own = r.pj->bpm;
        const auto shown = [&] {
            UiFrameState f;
            r.ui->settle();
            r.ui->frame(f);
            return (int)f.tp.bpm;
        };
        ok(shown() == own, "following, none heard yet: the song's tempo");
        r.tp.extBpm = (uint16_t)(own + 24);
        ok(shown() == own + 24 && r.pj->bpm == own, "the tempo shown is the clock's, the song's stays");
        r.tp.extBpm = 0;
    }
    r.tp.clockExt = 0;
    leader(r.tp, 0);
    {
        r.tp.startsIgnored = r.tp.startsIgnored + 1;
        r.ui->tick();
        ok(has(r.toast(), "NO START: SEE CABLES"), "a START nobody follows: " + r.toast());
        r.tp.midiLoops = 1;
        r.ui->tick();
        ok(has(r.toast(), "OUT GOES INTO IN"), "a cable from OUT to IN: " + r.toast());
        midi::Control c;
        c.what = midi::Ctl::LoadSlot;
        c.index = 4;
        const int was = r.ui->loadedSlot();
        r.sv.saveSlot(4, *r.pj);
        r.ui->midiControl(c);
        ok(r.ui->loadedSlot() == was && has(r.toast(), "SONG CHANGE: SEE CABLES"), "a Program Change: " + r.toast());
    }
    r.tap(7);
    r.page(PG_SFLT);
    ok(r.label(3) == "ENV AMT+" && r.label(7) == "WHEEL",
       "a sampler's FILTER page has the two that act on its CUTOFF: " + r.label(3) + ", " + r.label(7));
    Sound& s = r.pj->sounds[7];
    const int16_t more = s.params[29], wheel = s.params[30];
    r.turn(3, 5);
    r.turn(7, 5);
    ok(s.params[29] == more + 5 && s.params[30] == wheel + 5 && r.val(3) != r.val(7),
       "each turns its own value: " + r.val(3) + ", " + r.val(7));
    for (Mover& m : s.movers) m = Mover{};
    const int16_t cut = s.params[engines::kSamplerCutoff];
    r.ui->keyDown(Key::Amp);
    r.ui->turn(0, 12);
    r.ui->keyUp(Key::Amp);
    ok(s.movers[0].source == moverWave(audio::Wave::Sine) && s.movers[0].target == 0 && s.movers[0].depth == 120 &&
           s.params[engines::kSamplerCutoff] == cut,
       "MOD held, a mover takes the sample's CUTOFF");
    ok(has(r.toast(), "SINE TO CUTOFF +12%"), "and it says so: " + r.toast());
}

// On every sound a turn right loses more, and the bar grows with it.
static void testGritTurnsOneWay() {
    struct Face {
        const char* who;
        UnitId engine;
        int page;
    };
    const Face faces[] = {{"PRISM", core::unit::Prism, enginePage("GRIT")},
                          {"COLOUR", core::unit::Drum, kFaceColour},
                          {"SAMPLER", core::unit::Sampler, PG_GRIT}};
    for (const Face& f : faces) {
        Rig r;
        makeSound(r.pj->sounds[r.ui->part()], f.engine, engines::paramsOf);
        if (f.engine == core::unit::Sampler)
            defaultLanePages(reinterpret_cast<int16_t(*)[kParamsPerPage]>(r.pj->sounds[r.ui->part()].params));
        r.page(f.page);
        int seen = 0;
        for (int i = 0; i < 8; ++i) {
            std::string name = r.label(i);
            if (name.rfind("GRIT ", 0) == 0) name.erase(0, 5);
            if (name != "BITS" && name != "RATE") continue;
            ++seen;
            const std::string who = std::string(f.who) + " " + name, rest = r.val(i);
            ok(r.cell(i).bar == 0.0f, who + " rests at the left: " + rest);
            r.turn(i, -3);
            ok(r.val(i) == rest, who + " has nothing to its left: " + r.val(i));
            float bar = 0.0f;
            bool grows = true;
            for (int k = 0; k < 400; ++k) {
                r.turn(i, 1);
                grows = grows && r.cell(i).bar >= bar;
                bar = r.cell(i).bar;
            }
            ok(grows && bar == 1.0f, who + "'s bar fills to the right");
            const std::string most = r.val(i);
            ok(most != rest && most != "OFF", who + " is at its dirtiest there: " + most);
            if (name == "BITS")
                ok(has(most, " bit") && atof(most.c_str()) <= 2.0, who + " counts the bits left: " + most);
            r.turn(i, -1);
            ok(r.cell(i).bar < 1.0f && atof(r.val(i).c_str()) != atof(most.c_str()), who + " comes back: " + r.val(i));
            for (int k = 0; k < 400; ++k) r.turn(i, -1);
            ok(r.val(i) == rest, who + " and is clean again: " + r.val(i));
        }
        ok(seen == 2, std::string(f.who) + " has both");
    }
}

static void testExportScreen() {
    Rig r;
    r.memory();
    r.turn(4, kFactoryProjects + kCardSlots);
    ok(r.ui->projSub() == 2 && r.val(4) == "EXPORT" && r.label(5) == "EXPORTS" && r.label(6) == "EXPORT",
       "MEMORY's last row is EXPORT: " + r.labels(4));
    ok(r.val(6) == "WAV", "a pattern to one WAV first: " + r.val(6));
    r.turn(6, 1);
    ok(r.val(6) == "STEMS", "then stems");
    r.turn(6, 1);
    ok(r.val(6) == "MIDI FILE", "then a MIDI file");
    r.turn(6, 5);
    ok(r.val(6) == "TO SHARE" && r.ui->exportKind() == EXPORT_PACK, "and a pack, and stops there");
    const int was = r.ui->exportSongIndex();
    r.turn(5, 1);
    ok(r.val(5) == "ALL OF IT" && r.ui->exportSongIndex() == was, "a pack is the whole song: " + r.val(5));
    r.turn(6, -1);
    r.turn(6, -2);
    r.turn(5, 2);
    ok(r.val(5) == "G3", "GROUND picks the Ground: " + r.val(5));
    r.turn(5, -2);
    r.sv.exportRefuses = true;
    r.key(Key::Ok);
    ok(has(r.toast(), "NOT EXPORTED") && !r.ui->exporting(), "a card that refuses says so: " + r.toast());
    r.sv.exportRefuses = false;
    r.tp.playing = 1;
    r.key(Key::Ok);
    ok(r.ui->exporting() && !r.tp.playing && r.sv.exportKind == EXPORT_WAV && r.sv.exportSong == 0,
       "OK stops what plays and starts it");
    const int part = r.ui->part(), bpm = r.pj->bpm, sel = r.ui->sel();
    r.key(Key::Play);
    r.key(Key::Lane);
    r.key(Key::Clear);
    r.tap(3);
    r.turn(0, 5);
    ok(r.ui->exporting() && r.ui->mode() == Mode::ProjectM && !r.tp.playing && r.ui->part() == part &&
           r.pj->bpm == bpm && r.ui->sel() == sel,
       "keys, knobs and layer keys do nothing meanwhile");
    r.sv.exportPercent = 50;
    r.ui->tick();
    ok(r.ui->exportStatus().percent == 50, "the progress comes from the work");
    r.key(Key::Stop);
    ok(r.sv.exportCancels == 1 && r.ui->exporting(), "STOP gives up");
    r.sv.exportResult = EXPORT_STOPPED;
    r.ui->tick();
    ok(!r.ui->exporting() && has(r.toast(), "EXPORT STOPPED"), "and says so: " + r.toast());
    r.key(Key::Ok);
    r.sv.exportResult = EXPORT_DONE;
    r.tp.songEnds = r.tp.songEnds + 3;
    r.ui->tick();
    r.ui->tick();
    ok(!r.ui->exporting() && has(r.toast(), "SONG SAVED") && std::string(r.ui->exportNote()).find("SONG SAVED") == 0,
       "a finished one says where, and its passes are not the end of a song: " + r.toast());
    r.key(Key::Ok);
    ok(!r.ui->exportNote()[0], "the next one starts clean");
    r.sv.exportResult = EXPORT_FAILED;
    r.tp.songEnds = r.tp.songEnds + 1;
    r.ui->tick();
    r.ui->tick();
    ok(!r.ui->exporting() && has(r.toast(), "EXPORT FAILED"), "and a failed one says so: " + r.toast());
    r.sv.exportResult = EXPORT_RUNNING;
    r.sv.exportMissing = 2;
    r.key(Key::Ok);
    r.sv.exportResult = EXPORT_DONE;
    r.ui->tick();
    ok(has(r.toast(), "SAVED, 2 WAVS MISSING"), "samples that did not load are told: " + r.toast());
    r.sv.exportMissing = 0;
    r.sv.exportResult = EXPORT_RUNNING;
    r.turn(6, 2);
    r.tp.playing = 1;
    r.key(Key::Ok);
    ok(r.ui->exporting() && r.tp.playing, "a MIDI file leaves what plays alone");
    r.sv.exportResult = EXPORT_DONE;
    r.ui->tick();
    r.tp.playing = 0;
    r.turn(6, -2);
    r.sv.exportResult = EXPORT_RUNNING;
    r.marked(Key::Clear);
    ok(r.ui->deleteAsked() == -1 && !r.sv.card[0].size(), "the small ring deletes nothing on EXPORT: " + r.toast());
}

static void testStressProject() {
    Rig r;
    Project* p = r.pj;
    makeStressProject(*p);
    ok(p->bpm == 140 && !strcmp(p->name, "STRESS"), "stress: 140 BPM");
    int synthLanes = 0, sampleLanes = 0, hits = 0, locked = 0;
    unsigned parts = 0;
    for (int l_i = 0; l_i < kLanes; ++l_i)
        if (auto l = laneEd(*p, 0, l_i); true) {
            const bool smp = isSampler(*p, l.part);
            (smp ? sampleLanes : synthLanes)++;
            if (!smp) {
                parts |= 1u << l.part;
                ok(partEd(*p, l.part).voices == 1, "stress: a synth part plays one voice");
            }
            for (int k = 0; k < l.n; ++k) {
                hits += trig(l, k, false);
                locked += l.st[k].nLocks > 0;
            }
        }
    ok(synthLanes == 6 && sampleLanes == 4 && __builtin_popcount(parts) == 6,
       "stress: six synth lanes on six parts, four sample lanes");
    ok(hits == 160 && locked == 80,
       "stress: every 16th on ten lanes, half the steps locked: " + std::to_string(hits) + " " +
           std::to_string(locked));
    bool sends = true;
    for (int part = 0; part < kSounds; ++part) sends = sends && sendOf(*p, part, 0) > 0 && sendOf(*p, part, 1) > 0;
    ok(sends, "stress: delay and reverb on every part");
    Project* q = new Project;
    int m = 0;
    ok(r.sv.saveSlot(0, *p) && r.sv.loadSlot(0, *q, m) && memcmp(p->grounds, q->grounds, sizeof p->grounds) == 0 &&
           memcmp(&p->fx, &q->fx, sizeof p->fx) == 0,
       "stress: survives the file check unchanged");
}

static void testFactoryProjects() {
    Project* p = new Project;
    Project* q = new Project;
    makeNewProject(*p);
    bool quiet = true;
    for (int gi = 0; gi < kGrounds; ++gi) quiet = quiet && !p->grounds[gi].nLocks;
    for (int gi = 0; gi < kGrounds; ++gi)
        for (int li = 0; li < kLanes; ++li) {
            auto l = laneEd(*p, gi, li);
            quiet = quiet && !l.eu && !l.k;
            for (auto st : l.st) quiet = quiet && !st.ov;
        }
    ok(quiet, "a new project plays nothing");
    makeDefaultProject(*q);
    ok(memcmp(p->sounds, q->sounds, sizeof p->sounds) == 0 && isSampler(*p, 7) &&
           laneEd(*p, 0, 7).sample() == laneEd(*q, 0, 7).sample(),
       "with the same sounds and lanes");

    for (int i = 0; i < kFactoryProjects; ++i) {
        Rig r;
        makeFactoryProject(i, *p);
        const std::string name = factoryProjectName(i);
        ok(name == p->name, "the project carries its name: " + name);
        ok(
            r.sv.saveSlot(0, *p) &&
                [&] {
                    int m = 0;
                    return r.sv.loadSlot(0, *q, m) && m == 0;
                }() &&
                memcmp(p->grounds, q->grounds, sizeof p->grounds) == 0 &&
                memcmp(p->sounds, q->sounds, sizeof p->sounds) == 0 && memcmp(&p->fx, &q->fx, sizeof p->fx) == 0,
            name + " survives the card unchanged");
        r.memory();
        r.turn(4, i - kFactoryProjects);
        r.okLoad();
        ok(std::string(r.pj->name) == name && r.ui->loadedSlot() == i - kFactoryProjects,
           name + " loads from the list");
    }

    {
        Rig r;
        makeNewProject(*r.pj);
        r.key(Key::Play);
        ok(r.tp.playing && has(r.toast(), "NOTHING TO PLAY") && has(r.toast(), "HAS STEPS"),
           "PLAY on nothing says what to do: " + r.toast());
        r.key(Key::Stop);
        r.sv.now += 2000;
        makeDefaultProject(*r.pj);
        r.key(Key::Play);
        ok(!has(r.toast(), "NOTHING TO PLAY"), "and only then");
    }
    {
        Rig r;
        makeNewProject(*r.pj);
        r.pj->sounds[3].engine = core::unit::Sampler;
        r.pj->sounds[3].params[lanePageIndex(PG_SLC) * kParamsPerPage + SLC_MODE] = SLICE_SYNC;
        ok(loopRuns(*r.pj, r.pj->grounds[0].lanes[3], 3) && !lanePlaysOn(*r.pj, r.pj->grounds[0], 3),
           "a loop runs, and its Ground is as empty as it was");
        r.key(Key::Play);
        ok(r.tp.playing && !has(r.toast(), "NOTHING TO PLAY"), "PLAY with only a loop is not silent: " + r.toast());
        r.key(Key::Stop);
        r.sv.now += 2000;
        r.pj->sounds[3].mute = 1;
        r.key(Key::Play);
        ok(has(r.toast(), "NOTHING TO PLAY"), "and muted, it is: " + r.toast());
    }

    Rig r;
    r.memory();
    r.farTurn(4, -1);
    ok(r.ui->slot() == kEmptyRow && r.val(4) == "EMPTY SONG",
       "the knob key + ROW: from slot 1 to the empty song in one: " + r.val(4));
    r.turn(4, -1);
    ok(r.ui->slot() == kDemoRow, "it is next to DEMO, however many Starters there are");
    r.turn(4, kNewRow + 3 - kDemoRow);
    r.farTurn(4, -1);
    ok(r.ui->slot() == kEmptyRow, "and one from any Starter");
    r.turn(4, -r.ui->slot());
    {
        Rig e;
        e.pj->grounds[2].bpm = 99;
        e.memory();
        e.turn(4, kEmptyRow - e.ui->slot());
        e.okLoad();
        bool none = std::string(e.pj->name) == "NEW SONG";
        for (const Ground& g : e.pj->grounds) none = none && groundEmpty(*e.pj, g);
        for (int l = 0; l < kLanes; ++l) {
            const LaneHead& h = e.pj->grounds[0].lanes[l];
            ok(isSoundRole(e.pj->sounds[l].role) && !e.pj->sounds[l].mute && h.len == cap::kStepsPerBar &&
                   heardFrom(h) == SRC_STEPS,
               "EMPTY SONG's lane " + std::to_string(l + 1) + " has a sound and sixteen steps");
        }
        ok((Role)e.pj->sounds[0].role == Role::Kick && (Role)e.pj->sounds[1].role == Role::Snare &&
               (Role)e.pj->sounds[2].role == Role::Hat,
           "the drums come first, where the guide taps them");
        ok(none && e.ui->rowLoaded(kEmptyRow) && !e.ui->unsaved(),
           "OK there gives a song with no notes in any Ground: " + e.toast());
        e.undoes();
        ok(e.pj->grounds[2].bpm == 99, "UNDO gives the last song back");
    }
    r.turn(4, -1);
    ok(r.ui->slot() == -1 && r.val(4) == "NEW " + std::to_string(cap::kStarters) && r.label(4) == "ROW",
       "ROW goes on past slot 1 to the new songs: " + r.val(4));
    r.turn(4, 1 - cap::kStarters);
    ok(r.ui->slot() == kNewRow && r.val(4) == "NEW 1", "the first of them");
    ok(r.label(5) == "PACK" && r.val(5) == kStarterPacks[0].name, "in the first pack: " + r.val(5));
    int held = 0;
    for (const StarterPack& p : kStarterPacks) held += p.count;
    ok(held == kStarterCount, "every Starter is in a pack");
    for (int p = 1; p < kStarterPackCount; ++p) {
        r.turn(5, 1);
        ok(r.ui->slot() == kNewRow + packFirst(p) && r.val(5) == kStarterPacks[p].name, "PACK: " + r.val(5));
    }
    {
        const int last = r.ui->slot();
        r.turn(5, 1);
        ok(r.ui->slot() == last, "the last pack is the end");
    }
    r.turn(4, -r.ui->slot());
    r.turn(5, 1);
    ok(r.ui->slot() == 0 && r.val(5) == "-", "your own songs are in none, and nothing is past them");
    r.turn(5, -1);
    ok(r.val(5) == kStarterPacks[kStarterPackCount - 1].name, "back from there: the last pack");
    r.turn(4, kEmptyRow - r.ui->slot());
    ok(r.val(5) == "-", "the empty song is in none");
    r.turn(5, 1);
    ok(r.ui->slot() == kNewRow, "the first pack is after it");
    {
        Rig e;
        makeFactoryProject(kNewRow - kDemoRow, *e.pj);
        e.ui->startedOn({(int16_t)(kNewRow + 5), false});
        ok(e.ui->loadedSlot() == kNewRow, "a Starter kept by a firmware with other rows is found by its name");
    }
    r.turn(4, kDemoRow - r.ui->slot());
    r.turn(5, 1);
    ok(r.ui->slot() == kNewRow, "from DEMO: the first");
    r.turn(4, -5);
    ok(r.ui->slot() == kDemoRow && r.val(4) == "DEMO", "and DEMO tops the list: " + r.val(4));
    r.key(Key::Left);
    ok(r.ui->slot() == kDemoRow, "so does the up key");
    r.pj->bpm = 77;
    r.okLoad();
    {
        std::unique_ptr<Project> set(new Project);
        makeDemo(*set);
        ok(r.pj->bpm == set->bpm && r.pj->bpm != 77 && std::string(r.pj->name) == "DEMO" &&
               has(r.toast(), "DEMO LOADED"),
           "OK loads it: " + r.toast());
    }
    r.undoes();
    ok(r.pj->bpm == 77 && r.ui->loadedSlot() == kNoSlot, "UNDO goes back to what was there");
    r.key(Key::Right);
    ok(r.ui->slot() == kEmptyRow, "the empty song comes next");
    r.key(Key::Right);
    ok(r.ui->slot() == kNewRow, "then the first Starter");
    r.okLoad();
    ok(std::string(r.pj->name) == "PORCH LIGHT" && r.pj->key == 2 && r.pj->bpm != 77 &&
           has(r.toast(), "PORCH LIGHT LOADED"),
       "OK deals it, in its own key: " + r.toast());
    ok(r.pj->hand[0] && r.ui->rowLoaded(kNewRow) && !r.ui->rowLoaded(kNewRow + 1),
       "with a hand of cards, and its row is the song loaded");
    const int bpm = r.pj->bpm;
    r.pj->bpm = 140;
    r.okLoad();
    ok(r.pj->bpm == bpm, "it can be changed, and loading it again gives the original");
    r.marked(Key::Clear);
    ok(has(r.toast(), "TURN ROW TO A SAVED SONG FIRST") && r.ui->deleteAsked() == -1,
       "and it cannot be deleted: " + r.toast());
    r.pj->bpm = 140;
    r.saves();
    ok(r.ui->slot() == 0 && has(r.toast(), "SAVED: ") && !has(r.toast(), "PORCH LIGHT"),
       "a save on its row goes to the first empty slot: " + r.toast());
    {
        SlotInfo si;
        ok(r.sv.slotInfo(0, si) && !nameOfFirmware(si.name) && si.bpm == 140 && r.ui->loadedSlot() == 0,
           "a changed copy goes to a slot under a name of its own");
    }
    toRow(*r.ui, kCardSlots - 1);
    ok(r.ui->slot() == kCardSlots - 1 && r.val(4) == "30 EMPTY", "thirty slots: " + r.val(4));
    r.sv.slotReads = 0;
    r.saves();
    ok(!r.sv.card[kCardSlots - 1].empty() && r.sv.slotReads <= 2,
       "a save reads its own slot again, not all thirty: " + std::to_string(r.sv.slotReads));
    r.sv.slotReads = 0;
    r.undoes();
    ok(r.sv.slotReads <= 2, "and so does its undo");
    delete p;
    delete q;
}

static void testDeleteSlot() {
    Rig r;
    r.memory(2);
    r.marked(Key::Clear);
    ok(has(r.toast(), "SLOT 3 IS EMPTY") && r.ui->deleteAsked() == -1,
       "an empty slot has nothing to delete: " + r.toast());
    const int bpm = r.pj->bpm;
    r.saves();
    const std::vector<uint8_t> saved = r.sv.card[2];
    laneEd(*r.pj, 0, 0).root = 31;

    r.marked(Key::Clear);
    ok(r.ui->deleteAsked() == 2 && has(r.toast(), "AGAIN DELETES ") && r.sv.card[2] == saved,
       "the first press only asks: " + r.toast());
    r.marked(Key::Clear);
    ok(r.sv.card[2] == saved && r.ui->deleteAsked() == 2, "a bounce of that press is not the second one");
    r.key(Key::Right);
    ok(r.ui->deleteAsked() == -1 && r.ui->slot() == 3, "moving on takes the question back");
    r.key(Key::Left);
    r.marked(Key::Clear);
    r.turn(0, 1);
    r.turn(0, -1);
    ok(r.ui->deleteAsked() == -1, "so does a knob");
    r.marked(Key::Clear);
    r.tap(0);
    ok(r.ui->deleteAsked() == -1, "and a layer key");
    r.marked(Key::Clear);
    r.ui->keyDown(Key::Shift);
    ok(r.ui->deleteAsked() == -1, "and SHIFT");
    r.ui->keyUp(Key::Shift);
    r.marked(Key::Clear);
    r.sv.now += 3799;
    r.ui->tick();
    ok(r.ui->deleteAsked() == 2, "it waits four seconds");
    r.sv.now += 1;
    r.ui->tick();
    ok(r.ui->deleteAsked() == -1, "and no longer");
    r.marked(Key::Clear);
    r.sv.now += 4000;
    r.ui->tick();
    r.marked(Key::Clear);
    ok(r.sv.card[2] == saved && r.ui->deleteAsked() == 2, "a press after that asks again");

    r.sv.now += 400;
    r.sv.deleteFails = true;
    r.marked(Key::Clear);
    ok(r.sv.card[2] == saved && has(r.toast(), "NOT DELETED") && r.ui->loadedSlot() == 2,
       "a card that refuses says so, and the project stays: " + r.toast());
    r.sv.deleteFails = false;
    r.marked(Key::Clear);
    r.sv.now += 4001;
    r.marked(Key::Clear);
    ok(r.sv.card[2] == saved && r.ui->deleteAsked() == 2, "four seconds count without a tick too");
    r.sv.now += 4001;
    r.ui->tick();

    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    ok(r.sv.card[2].empty() && r.val(4) == "3 EMPTY" && has(r.toast(), "SLOT 3 DELETED"),
       "the second press deletes: " + r.toast());
    ok(r.ui->loadedSlot() == kNoSlot && laneEd(*r.pj, 0, 0).root == 31 && r.pj->bpm == bpm,
       "what is in memory stays, and is no longer the loaded slot");
    r.undoes();
    {
        SlotInfo si;
        ok(r.sv.slotInfo(2, si) && si.bpm == bpm && r.ui->loadedSlot() == 2 &&
               has(r.toast(), "UNDONE: DELETE OF SLOT 3"),
           "UNDO writes it back: " + r.toast());
    }
    ok(laneEd(*r.pj, 0, 0).root == 31, "the undo leaves the project in memory alone");
    Project* back = new Project;
    {
        int missing = 0;
        ok(r.sv.loadSlot(2, *back, missing) && laneEd(*back, 0, 0).root != 31 && back->bpm == bpm,
           "the project written back is the deleted one");
    }

    r.key(Key::Right);
    r.saves();
    r.key(Key::Left);
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    ok(r.ui->loadedSlot() == 3, "deleting another slot leaves the loaded one");
    r.undoes();
    ok(r.ui->loadedSlot() == 3, "and so does its undo");

    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.sv.saveFails = true;
    r.undoes();
    ok(r.sv.card[2].empty() && has(r.toast(), "NOT UNDONE"), "an undo the card refuses says so: " + r.toast());
    r.sv.saveFails = false;
    r.undoes();
    ok(!r.sv.card[2].empty() && has(r.toast(), "UNDONE: DELETE"), "and can be tried again: " + r.toast());

    const std::vector<uint8_t> three = r.sv.card[2], four = r.sv.card[3];
    r.pj->bpm = 141;
    r.key(Key::Right);
    r.saves();
    r.key(Key::Left);
    r.pj->bpm = bpm;
    const std::vector<uint8_t> four2 = r.sv.card[3];
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.key(Key::Right);
    r.sv.deleteFails = true;
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.sv.deleteFails = false;
    ok(r.sv.card[3] == four2 && has(r.toast(), "NOT DELETED"), "a second delete is refused");
    r.undoes();
    {
        int missing = 0;
        ok(r.sv.loadSlot(2, *back, missing) && back->bpm == bpm && has(r.toast(), "DELETE OF SLOT 3"),
           "the undo still writes slot 3's own project back: " + r.toast());
    }

    r.key(Key::Left);
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    std::vector<uint8_t> bad = four2;
    bad[200] ^= 0xFF;
    r.sv.card[3] = bad;
    r.ui->refreshCard();
    r.key(Key::Right);
    r.okLoad();
    ok(has(r.toast(), "UNREADABLE"), "a slot that cannot be read says so");
    r.undoes();
    {
        int missing = 0;
        ok(r.sv.loadSlot(2, *back, missing) && back->bpm == bpm, "and the undo still has the deleted project");
    }

    r.key(Key::Left);
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.key(Key::Right);
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    ok(r.sv.card[3] == bad && has(r.toast(), "UNREADABLE: "), "it says there is no way back first: " + r.toast());
    r.sv.now += 400;
    r.marked(Key::Clear);
    ok(r.sv.card[3].empty() && has(r.toast(), "SLOT 4 DELETED"), "and goes on the next press: " + r.toast());
    r.undoes();
    {
        int missing = 0;
        ok(r.sv.loadSlot(2, *back, missing) && back->bpm == bpm, "the undo from before it still works");
    }

    r.saves();
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.saves();
    {
        const std::vector<uint8_t> there = r.sv.card[3];
        r.undoes();
        ok(!there.empty() && r.sv.card[3] == there, "the song saved to the slot since stays: " + r.toast());
    }

    r.key(Key::Left);
    r.sv.fellBack = true;
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.sv.fellBack = false;
    ok(has(r.toast(), "UNDO BRINGS OLDER SAVE"), "an undo that brings the save before says so first: " + r.toast());
    r.undoes();

    {
        memset(r.pj->name, 0, sizeof r.pj->name);
        strcpy(r.pj->name, "ABCDEFGHIJKLMNO");
        r.sv.saveSlot(2, *r.pj);
        r.ui->refreshCard();
    }
    r.sv.fellBack = true;
    r.marked(Key::Clear);
    r.sv.now += 400;
    r.marked(Key::Clear);
    r.sv.fellBack = false;
    r.sv.now += 5;
    r.marked(Key::Clear);
    ok(has(r.toast(), "UNDO BRINGS OLDER SAVE"), "a bounce of that press leaves the message");
    r.undoes();
    delete back;
    {   // the card has gone
        Rig c;
        c.memory();
        c.saves();
        c.sv.pulled = true;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        ok(!has(c.toast(), "SLOT 1 DELETED") && has(c.toast(), "NOT DELETED") && c.ui->loadedSlot() == 0,
           "a pulled card is not a delete: " + c.toast());
        c.sv.pulled = false;
        c.ui->refreshCard();
        ok(!c.sv.card[0].empty(), "and the project is there when it comes back");
    }
    {
        Project* b = new Project;
        Rig c;
        c.memory();
        c.pj->bpm = 100;
        c.saves();
        c.key(Key::Right);
        c.pj->bpm = 110;
        c.saves();
        c.key(Key::Left);
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.key(Key::Right);
        c.sv.card[1][200] ^= 0xFF;
        c.ui->refreshCard();
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.undoes();
        ok(c.sv.card[1].empty() && c.ui->loadedSlot() == kNoSlot, "the undo of slot 1 leaves no LOADED on slot 2");
        c.saves();
        c.undoes();
        ok(!c.sv.card[1].empty() && c.ui->loadedSlot() == 1, "a save to it stays, whatever UNDO does");
        c.key(Key::Left);
        c.pj->bpm = 120;
        c.saves();
        c.pj->bpm = 77;
        c.okLoad();
        ok(c.pj->bpm == 120, "loaded");
        c.sv.readFails = true;
        c.okLoad();
        c.sv.readFails = false;
        ok(has(c.toast(), "UNREADABLE") && c.pj->bpm == 120, "a read that fails leaves memory");
        c.undoes();
        ok(c.pj->bpm == 77, "and the load's undo");
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.marked(Key::Clear);
        c.sv.now += 400;
        c.sv.saveSlot(2, *c.pj);
        c.ui->refreshCard();
        c.pj->bpm = 133;
        c.key(Key::Right);
        c.key(Key::Right);
        c.sv.readFails = true;
        c.okLoad();
        c.sv.readFails = false;
        ok(has(c.toast(), "UNREADABLE"), "a slot that cannot be read says so");
        c.undoes();
        c.undoes();
        {
            int m = 0;
            ok(c.sv.loadSlot(0, *b, m) && b->bpm == 120, "and the deleted project's copy is still the deleted project");
        }
        delete b;
    }

    const Ground before = r.pj->grounds[0];
    r.key(Key::Clear);
    ok(memcmp(&before, &r.pj->grounds[0], sizeof before) == 0, "CLEAR on MEMORY leaves the lane");
    r.info();
    r.key(Key::Clear);
    ok(memcmp(&before, &r.pj->grounds[0], sizeof before) == 0 && r.ui->deleteAsked() == -1,
       "and on INFO deletes nothing");
}

// A lane's role is its sound's (app/Roles.h): a sample brings its own.
static void testLaneRole() {
    const auto role = [](Rig& r, int l) { return (Role)r.pj->sounds[l].role; };
    const auto rest = [](Rig& r) {
        for (int i = 0; i < 6; ++i) {
            r.sv.now += 60;
            r.ui->tick();
        }
    };
    const auto follows = [](Rig& r, int l) {
        return Harmony::followOf(r.pj->grounds[0].lanes[l], r.pj->sounds[l].role);
    };
    constexpr int kBass = 4;
    // samples: 1 SNARE, 2 and 3 no role, 4 BASS; lane 5 a sampler on the BASS
    const auto sampler = [&](Rig& r) {
        r.memory();
        r.turn(4, kEmptyRow - r.ui->slot());
        r.okLoad();
        for (int i = 0; i < r.lib->count; ++i) {
            r.lib->items[i].cat = r.lib->items[1].cat;
            r.lib->items[i].role = 0;
        }
        r.lib->items[1].role = (uint8_t)Role::Snare;
        r.lib->items[4].role = (uint8_t)Role::Bass;
        ok(role(r, kBass) == Role::Bass && follows(r, kBass) == Follow::Chord,
           "EMPTY SONG's lane 5 is a bass, on the chord");
        r.tap(kBass);
        r.key(Key::PartK);
        r.farTurn(3, -kTypes);   // TYPE
        ok(r.ui->isSamplerPart(kBass) && r.lane(kBass).sample() == 4 && role(r, kBass) == Role::Bass,
           "TYPE to SAMPLER: a bass still, on the card's bass");
        rest(r);
    };
    {
        Rig r;
        sampler(r);
        while (r.ui->browseItem(r.ui->browseIdx()) != 1) r.turn(4, -1);
        const Project before = *r.pj;
        r.key(Key::Ok);
        ok(r.lane(kBass).sample() == 1 && role(r, kBass) == Role::Snare && follows(r, kBass) == Follow::Free,
           "a snare put on makes the lane a snare: it plays as it is");
        r.undoes();
        ok(memcmp(&before, r.pj, sizeof before) == 0,
           "one UNDO takes back the sample, the role and every Ground's ROOT");
    }
    {
        Rig r;
        sampler(r);
        r.house(1);
        for (Ground& g : r.pj->grounds) g.lanes[kBass].root = 43;
        rest(r);
        const Project before = *r.pj;
        r.turn(1, -1);
        r.turn(1, -1);
        r.turn(1, -1);
        ok(r.lane(kBass).sample() == 1 && role(r, kBass) == Role::Bass, "while the knob turns the lane's role stays");
        r.turn(1, 1);
        r.turn(1, 1);
        r.turn(1, 1);
        rest(r);
        ok(memcmp(&before, r.pj, sizeof before) == 0, "past a snare and back: nothing has moved, ROOT neither");
    }
    {
        Rig r;
        sampler(r);
        r.house(1);
        const Project before = *r.pj;
        for (int i = 0; i < 3; ++i) r.turn(1, -1);
        rest(r);
        ok(role(r, kBass) == Role::Snare, "at rest on the snare, a snare");
        r.undoes();
        rest(r);
        ok(memcmp(&before, r.pj, sizeof before) == 0, "one UNDO takes back the turn, the role and every Ground's ROOT");
        r.ui->keyDown(Key::StepK);
        r.turn(1, -1);
        r.turn(1, -1);
        r.turn(1, -1);
        rest(r);
        ok(r.lane(kBass).sample() == 1 && role(r, kBass) == Role::Bass, "under TEMP the role waits");
        r.ui->keyUp(Key::StepK);
        rest(r);
        ok(r.lane(kBass).sample() == 4 && role(r, kBass) == Role::Bass, "let go: the bass is back, a bass");
    }
    {
        Rig r;
        sampler(r);
        r.house(1);
        r.turn(1, -1);
        rest(r);
        ok(r.lane(kBass).sample() == 3 && role(r, kBass) == Role::None && follows(r, kBass) == Follow::Free,
           "one with no role on a bass lane plays as recorded");
        r.pj->sounds[kBass].role = (uint8_t)Role::Bass;
        r.turn(1, -1);
        rest(r);
        ok(r.lane(kBass).sample() == 2 && role(r, kBass) == Role::Bass, "another with none keeps the role a hand gave");
        r.turn(1, -1);
        rest(r);
        r.turn(1, 1);
        rest(r);
        ok(r.lane(kBass).sample() == 2 && role(r, kBass) == Role::Snare,
           "on a drum lane one with no role leaves it a drum");
    }
    {
        Rig r;
        for (int i = 0; i < r.lib->count; ++i) r.lib->items[i].role = 0;
        r.pj->sounds[0].role = (uint8_t)Role::Lead;
        static_cast<Panel&>(*r.ui).switchEngine(0, core::unit::Sampler);
        ok(role(r, 0) == Role::None, "a lead lane made a sampler on a card with no lead has no role");
        r.pj->sounds[1].role = (uint8_t)Role::Snare;
        static_cast<Panel&>(*r.ui).switchEngine(1, core::unit::Sampler);
        ok(role(r, 1) == Role::Snare, "a drum lane stays its drum");
    }
    {   // LANE ROLE is the lane's own; ROLE narrows the list
        Rig r;
        sampler(r);
        const Project before = *r.pj;
        const int row = r.ui->browseIdx(), rows = r.ui->browseCount();
        ok(r.label(0) == "ROLE" && r.label(7) == "LANE ROLE" && r.val(7) == "BASS",
           "SOUNDS on a sampler lane shows the lane's role: " + r.labels(4) + " " + r.val(7));
        r.turn(7, 1);
        ok(role(r, kBass) == Role::Chord && r.val(7) == "CHORD" && r.lane(kBass).sample() == 4 &&
               r.ui->browseIdx() == row && r.ui->browseCount() == rows,
           "its knob changes it, not the sample or the list");
        r.undoes();
        ok(memcmp(&before, r.pj, sizeof before) == 0, "UNDO takes it back");
        r.turn(7, -30);
        ok(role(r, kBass) == Role::None && r.val(7) == "NONE" && follows(r, kBass) == Follow::Free, "down to NONE");
        r.turn(7, 30);
        ok(role(r, kBass) == Role::Pad && r.val(7) == "PAD" && follows(r, kBass) == Follow::Chord, "up to PAD");
        r.ui->keyDown(Key::StepK);
        r.turn(7, -1);
        r.ui->keyUp(Key::StepK);
        rest(r);
        ok(role(r, kBass) == Role::Lead, "a choice under TEMP stays, as a MODEL's does");
    }
    {
        Rig r;
        sampler(r);
        r.sv.recOn = true;
        r.shiftKey(Key::Rec);
        r.key(Key::Rec);
        r.sv.recNow.state = REC_TAKING;
        r.sv.now += 100;
        r.ui->tick();
        r.key(Key::Rec);
        r.lib->items[r.sv.recNext].role = 0;
        r.key(Key::Ok);
        ok(r.lane(kBass).sample() == r.sv.recNext && role(r, kBass) == Role::None,
           "a take put on a bass lane plays as recorded");
    }
    {
        DirPresets& dp = shippedPresets();
        presetsOpen(dp);
        Rig r;
        r.memory();
        r.turn(4, kEmptyRow - r.ui->slot());
        r.okLoad();
        constexpr int kLead = 7;
        ok(role(r, kLead) == Role::Lead, "EMPTY SONG's lane 8 is a lead");
        r.tap(kLead);
        r.soundKey(Key::Flt1);
        r.marked(Key::Add);
        ok(r.ui->mode() == Mode::Save && r.val(2) == "LEAD", "SAVE opens on the lane's role: " + r.val(2));
        const uint8_t root = r.pj->grounds[0].lanes[kLead].root;
        r.turn(2, 1);
        r.key(Key::Ok);
        ok(has(r.toast(), "SAVED") && role(r, kLead) == Role::Pad && follows(r, kLead) == Follow::Chord,
           "the ROLE saved is the lane's: " + r.toast());
        ok(r.pj->grounds[0].lanes[kLead].root == root, "and its octave stays where the ear set it");
    }
}

// Each of Folly's own samples, on a sampler lane and on GRAIN, kept and put on again
static void testYoursBuiltIn() {
    DirPresets& dp = shippedPresets();
    presetsOpen(dp);
    Rig r;
    int own = 0;
    while (own < r.lib->count && !r.lib->items[own].path) ++own;
    ok(own == 12, "Folly's own samples: " + std::to_string(own));
    setSampleLib(r.lib);
    std::vector<int> kept;
    for (const core::UnitId engine : {core::unit::Sampler, core::unit::Grain})
        for (int i = 0; i < own; ++i) {
            const int lane = engine == core::unit::Sampler ? 7 : 0;
            const std::string who =
                std::string(engine == core::unit::Sampler ? "a sampler's " : "GRAIN's ") + r.lib->items[i].name;
            makeSound(r.pj->sounds[lane], engine, engines::paramsOf);
            r.pj->sounds[lane].params[0] = (int16_t)i;
            r.home();
            r.tap(lane);
            r.soundKey(Key::Flt1);
            r.sv.now += 20;
            r.ui->tick();
            r.marked(Key::Add);
            for (int k = 0; k < 30; ++k) r.sv.now += 20, r.ui->tick();
            r.key(Key::Ok);
            const int id = r.pj->sounds[lane].preset;
            ok(has(r.toast(), "SAVED") && presetOwner(id) == PresetOwner::Player, who + " is kept: " + r.toast());
            bool unread = false;
            int16_t v[cap::kSoundParams] = {}, colour[cap::kColourParams] = {};
            ok(presetPlays(id, unread) == i && !unread && applyPresetSound(engine, v, colour, id) && v[0] == i,
               who + " comes back as itself, not as " + std::to_string(v[0]));
            kept.push_back(id);
        }
    for (const int id : kept) presetDrop(id);
    setSampleLib(nullptr);
    presetsOpen(dp);
}

// YOURS: what the player kept, a synth's or a sampler's sound, on any lane.
static void testYours() {
    DirPresets& dp = shippedPresets();
    presetsOpen(dp);
    Rig r;
    strcpy(r.pj->name, "TIN TRAM");
    const auto pass = [&](int n) {
        for (; n > 0; --n) {
            r.sv.now += 20;
            r.ui->tick();
        }
    };
    const auto yours = [&] {
        if (r.ui->mode() != Mode::Browse) r.key(Key::PartK);
        for (int i = 0; i < 40 && r.val(0) != "ALL"; ++i) r.turn(0, -1);
        while (r.val(0) != "YOURS") r.turn(0, r.val(0) == "ALL" ? -1 : 1);
        pass(20);
    };
    const auto on = [&] {
        const int id = r.ui->browseItem(r.ui->browseIdx());
        return id < 0 ? std::string() : std::string(presetName(id));
    };
    const auto kept = [&] {   // as a hand does it: the page opens, three bars keep it
        pass(1);
        r.marked(Key::Add);
        ok(r.ui->mode() == Mode::Save, "the page that keeps opens: " + r.toast());
        const std::string name = r.ui->saveName();
        pass(30);
        r.key(Key::Ok);
        ok(has(r.toast(), "SAVED"), "kept: " + r.toast());
        return name.substr(0, name.find_last_not_of(' ') + 1);
    };
    constexpr int kSmp = 7, kSynth = 0;
    const int before = presetCount();
    int had = 0;
    for (int k = 0; k < before; ++k) had += presetOwner(presetIdAt(k)) == PresetOwner::Player;
    // the lane's sample, trimmed
    r.tap(kSmp);
    ok(isSampler(*r.pj, r.ui->part()), "lane 8 plays a sample");
    Sound& so = r.pj->sounds[kSmp];
    so.params[1] = 20;
    so.params[2] = 90;
    so.params[lanePageIndex(PG_LOOP) * kParamsPerPage + 4] = -7;
    so.params[PG_GLOB * kParamsPerPage] = 88;
    so.colour[engines::colour::LOUD] = 31;
    r.ui->undoing().start();
    const Sound own = so;
    r.soundKey(Key::Flt1);
    const std::string clap = kept();
    ok(clap.compare(0, 4, "Tin ") == 0, "a lane's sample is called after the song: " + clap);
    ok(presetCount() == before + 1 && so.preset >= kPresetFirstSample, "one more sound, on the lane");
    // a sample on show, which no lane plays
    r.key(Key::PartK);
    r.key(Key::Right);
    r.key(Key::Right);
    pass(20);
    const int shown = r.ui->browseItem(r.ui->browseIdx());
    const std::string sample = r.lib->items[shown].name;
    ok(shown != r.lane(kSmp).sample(), "another sample is on show: " + sample);
    ok(kept() == sample, "it is kept by its own name");
    ok(!memcmp(so.params, own.params, sizeof own.params), "and the lane is as it was");
    // the shelf
    yours();
    ok(r.ui->browseCount() == had + 2 && on() == sample, "the newest first: " + on());
    r.key(Key::Right);
    pass(20);
    ok(on() == clap, "then the one before: " + on());
    // on a synth lane
    r.home();
    r.tap(kSynth);
    ok(!isSampler(*r.pj, r.ui->part()), "lane 1 plays a synth");
    const Sound synth = r.pj->sounds[kSynth];
    yours();
    r.key(Key::Right);
    r.sv.auditions.clear();
    pass(20);
    ok(on() == clap && r.sv.previews.empty() && r.sv.auditions.size() <= 1, "a sampler's sound is heard by itself");
    r.key(Key::Ok);
    pass(3);
    const Sound& got = r.pj->sounds[kSynth];
    ok(got.engine == core::unit::Sampler && got.params[0] == own.params[0] && got.params[1] == 20 &&
           got.params[2] == 90 && got.params[lanePageIndex(PG_LOOP) * kParamsPerPage + 4] == -7 &&
           got.params[PG_GLOB * kParamsPerPage] == 88 && got.colour[engines::colour::LOUD] == 31,
       "three bars: the lane has the sample, trimmed as it was: " + r.toast());
    ok(r.val(0) == "YOURS" && on() == clap, "and the shelf stays where it was");
    r.key(Key::SongK);
    ok(!memcmp(&r.pj->sounds[kSynth], &synth, sizeof synth), "one UNDO brings the synth back");
    // deleting
    pass(3);
    r.marked(Key::Clear);
    ok(has(r.toast(), "AGAIN") && presetCount() == before + 2, "it asks: " + r.toast());
    pass(3);
    r.marked(Key::Clear);
    ok(has(r.toast(), "DELETED") && presetCount() == before + 1 && on() != clap, "deleted: " + r.toast());
    ok(!r.lib->items[own.params[0]].gone, "its sample stays");
    r.key(Key::SongK);
    ok(has(r.toast(), "BACK") && presetCount() == before + 2 && on() == clap, "UNDO puts it back: " + r.toast());
    r.marked(Key::Clear);
    pass(3);
    r.marked(Key::Clear);
    r.key(Key::Ok);   // another one on the lane: UNDO is for that first
    pass(3);
    r.key(Key::SongK);
    ok(presetCount() == before + 1, "UNDO takes back what was done since: " + r.toast());
    // the card out and in again: nothing is left to put back, and UNDO goes on to what was done before
    r.marked(Key::Clear);
    pass(3);
    r.marked(Key::Clear);
    pass(3);
    ok(has(r.toast(), "DELETED"), "one more goes: " + r.toast());
    presetsOpen(dp);
    pass(60);
    const int left = presetCount();
    r.key(Key::SongK);
    ok(presetCount() == left && !has(r.toast(), "FAILED") && !has(r.toast(), "BACK"),
       "UNDO does not stick on it: " + r.toast());
    // a sound's own trim: the lane's LEVEL is the mix's and stays
    r.home();
    r.tap(kSynth);
    r.pj->sounds[kSynth].trim = -105;
    r.pj->sounds[kSynth].colour[engines::colour::LEVEL] = -40;
    r.soundKey(Key::Flt1);
    const std::string quiet = kept();
    r.pj->sounds[kSynth].trim = 30;
    yours();
    for (int i = 0; i < 9 && on() != quiet; ++i) r.key(Key::Right);
    pass(20);
    ok(on() == quiet, "(it is on the shelf) " + on() + ", not " + quiet);
    r.key(Key::Ok);
    pass(3);
    ok(r.pj->sounds[kSynth].trim == -105 && r.pj->sounds[kSynth].colour[engines::colour::LEVEL] == -40,
       "a kept sound is as loud as it was: " + std::to_string(r.pj->sounds[kSynth].trim));
    // a sample the card lacks: the lane names it, so a save keeps the name
    static char room[64];
    const auto wasRoom = r.lib->pathRoom;
    setSampleLib(r.lib);
    r.lib->pathRoom = [](int bytes) { return bytes > 0 && bytes <= (int)sizeof room ? room : nullptr; };
    PresetRecord lost;
    memset(&lost, 0, sizeof lost);
    lost.engine = core::unit::Sampler;
    lost.role = (uint8_t)Role::Snare;
    lost.voices = 1;
    strcpy(lost.name, "Lost");
    strcpy(lost.sample, "Snare/gone one.wav");
    defaultSampler(lost.v);
    int lostId = -1;
    ok(presetSave(lost, -1, lostId) == PresetSave::Ok, "a sound whose sample is not on the card");
    r.home();
    r.tap(kSmp);
    yours();
    ok(on() == "Lost", "it is on the shelf: " + on());
    r.key(Key::Ok);
    pass(3);
    const SampleItem& named = r.lib->items[r.lane(kSmp).sample()];
    ok(named.gone && named.path && !strcmp(named.path, "Snare/gone one.wav"),
       "the lane has the missing one, no other: " + std::string(named.name));
    r.lib->pathRoom = wasRoom;
    setSampleLib(nullptr);
    while (r.ui->browseCount()) {
        r.marked(Key::Clear);
        pass(3);
        r.marked(Key::Clear);
        pass(3);
    }
    const int none = presetCount();
    ok(none == before - had && on().empty(), "the shelf is empty");
    r.key(Key::Ok);
    r.marked(Key::Clear);
    ok(presetCount() == none, "and no key does harm there: " + r.toast());
}

static void testSavePreset() {
    namespace pr = engines::prism;
    DirPresets& dp = shippedPresets();
    presetsOpen(dp);
    const int count0 = presetCount();
    constexpr int kLib = 11;   // 0011 Chorus Arp, a PRISM preset of the library
    Rig r;
    strcpy(r.pj->name, "TIN TRAM");
    loadInBrowse(r, kLib);
    const int part = r.ui->part();
    ok(partEd(*r.pj, part).preset == kLib, "a library preset is on the part");
    ok(presetBright(kLib) > 0 && presetLength(kLib) > 0, "it has a place on the shelf");
    r.pj->sounds[part].params[pr::CUTOFF] = 333;
    r.soundKey(Key::Flt1);
    ok(r.ui->mode() == Mode::Sound, "on the FILTER page");
    r.marked(Key::Add);
    ok(r.ui->mode() == Mode::Save, "the dot held and three bars on a sound page opens SAVE PRESET");
    ok(std::string(r.ui->saveName(), 8) == "Tin Bass" && r.ui->saveCategory() == presetRole(kLib),
       std::string("the name is the song's first word and the role: '") + r.ui->saveName() + "'");
    const std::string role0 = r.val(2);
    ok(r.label(0) == "CURSOR" && r.label(1) == "CHARACTER" && r.val(1) == "T" && r.label(3) == "NAME" &&
           r.val(3) == "THE SONG'S" && r.val(5) == "NEW" && r.val(4) == "1000",
       "the knobs: cursor, character, category, name, id, mode: " + r.val(4));
    r.turn(2, 1);
    const std::string other = r.ui->saveName();
    ok(other.compare(0, 4, "Tin ") == 0 && other.compare(0, 8, "Tin Bass") != 0,
       "another ROLE, another name: " + other);
    r.turn(2, -1);
    r.turn(3, 1);
    ok(r.val(3) == "MADE UP" && std::string(r.ui->saveName(), 4) != "Tin ",
       std::string("NAME finds another word: ") + r.ui->saveName());
    r.turn(3, -1);
    ok(r.val(3) == "THE SONG'S" && std::string(r.ui->saveName(), 8) == "Tin Bass", "and turns back to the song's");
    r.turn(1, 1);
    ok(r.val(1) == "U", "knob 2 changes the character");
    r.key(Key::Right);
    r.turn(2, 1);
    ok(r.val(0) == "2/20" && r.val(2) != role0,
       "the arrow moves the cursor, knob 3 the role: " + r.val(0) + " " + r.val(2));
    r.turn(2, -1);
    const Project snap = *r.pj;
    r.key(Key::Clear);
    r.key(Key::Copy);
    r.key(Key::Add);
    r.tap(2);
    ok(memcmp(&snap, r.pj, sizeof(Project)) == 0 && r.ui->mode() == Mode::Save, "other keys do nothing in SAVE PRESET");
    const int writes0 = dp.fileWrites;
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Sound && has(r.toast(), "SAVED"), "OK saves and returns: " + r.toast());
    ok(dp.fileWrites == writes0 + 1 && presetCount() == count0 + 1 && presetExists(1000) &&
           std::string(presetName(1000)) == "Uin Bass",
       "one file, on the list at once: " + std::string(presetName(1000)));
    ok(partEd(*r.pj, part).preset == 1000 && r.ui->browseLoaded(part) == 1000, "the part now shows the new preset");
    ok(presetBright(1000) == presetBright(kLib) && presetLength(1000) == presetLength(kLib),
       "it sits on the shelf where the sound it was made from does");
    {
        int16_t v[cap::kSoundParams] = {};
        ok(presetLoad(1000) && presetValues(v, 1000), "the new preset loads");
        ok(memcmp(v, r.pj->sounds[part].params, sizeof v) == 0 && v[pr::CUTOFF] == 333,
           "every value comes back as it was saved");
    }
    {
        const int reads = dp.fileReads;
        const PresetOpen o = presetsOpen(dp);
        ok(!o.rebuilt && o.count == cardPresets() && dp.fileReads == reads && presetExists(1000),
           "the index already has it: the next start reads no preset file");
    }
    // replace it
    r.marked(Key::Add);
    ok(r.ui->mode() == Mode::Save && r.ui->saveSource() == 1000 && r.val(5) == "REPLACE",
       "the dot held and three bars again: the sound just saved, ready to be replaced");
    ok(r.val(3) == "ITS OWN" && r.val(4) == "1000" && std::string(r.ui->saveName(), 8) == "Uin Bass",
       "under its own name and id");
    r.turn(5, -1);
    ok(r.val(5) == "NEW" && r.val(4) == "1001" && std::string(r.ui->saveName(), 8) == "Tin Bass",
       std::string("SAVE AS NEW: the song's name again: ") + r.ui->saveName());
    r.turn(5, 1);
    r.pj->sounds[part].params[pr::CUTOFF] = 444;
    const int writes1 = dp.fileWrites;
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && dp.fileWrites == writes1 && has(r.toast(), " AGAIN REPLACES"),
       "a replace asks for OK again: " + r.toast());
    r.turn(1, 1);
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && dp.fileWrites == writes1, "an edit in between asks again");
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Sound && has(r.toast(), "SAVED") && dp.fileWrites == writes1 + 1 &&
           presetCount() == count0 + 1,
       "the second OK replaces it: " + r.toast());
    ok(std::string(presetName(1000)) == "Vin Bass", std::string("under its new name: ") + presetName(1000));
    {
        int16_t v[cap::kSoundParams] = {};
        ok(presetLoad(1000) && presetValues(v, 1000) && v[pr::CUTOFF] == 444,
           "and the file holds the new sound, not the cached old one");
        int files = 0;
        DIR* d = opendir(dp.dir.c_str());
        while (dirent* e = readdir(d)) files += strstr(e->d_name, "1000") != nullptr;
        closedir(d);
        ok(files == 1, "the file was rewritten, no second one: " + std::to_string(files));
    }
    // an OK right behind the the dot held and three bars that opened it (a bounce) does not save
    r.marked(Key::Add);
    const int writesB = dp.fileWrites;
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && dp.fileWrites == writesB, "an OK at once after opening does not save");
    r.key(Key::Lane);
    // cancel
    r.marked(Key::Add);
    const int writes2 = dp.fileWrites;
    r.key(Key::Lane);
    ok(r.ui->mode() == Mode::Sound && dp.fileWrites == writes2 && has(r.toast(), "NOT SAVED"),
       "L cancels: " + r.toast());
    // a name must start with a character
    r.marked(Key::Add);
    r.turn(1, -1);
    r.turn(1, -1);   // C -> B -> A... down to space
    for (int i = 0; i < 40 && r.val(1) != "SPACE"; ++i) r.turn(1, -1);
    ok(r.val(1) == "SPACE", "the character wraps down to SPACE");
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && has(r.toast(), "NAME NEEDS A LETTER") && dp.fileWrites == writes2,
       "a name starting with a space is refused: " + r.toast());
    r.key(Key::Lane);
    {
        r.soundKey(Key::Flt1);
        r.house(0);
        r.ui->layerDown(2);
        r.sv.now += 400;
        r.ui->tick();
        r.ui->layerUp(2);
        r.soundKey(Key::Flt1);
        if (r.ui->lockOpen()) {
            r.marked(Key::Add);
            ok(r.ui->mode() != Mode::Save && has(r.toast(), "CLOSE THE LOCK FIRST"),
               "a step lock that is open: " + r.toast());
        }
        r.home();
    }
    r.key(Key::PartK);
    while (r.ui->browseCat() > 0) r.turn(1, -1);   // ROLE: ALL
    for (int i = 0, row = -1; i < r.ui->browseCount() && row < 0; ++i)
        if (r.ui->browseItem(i) == kPresetBuiltinFirst + 9) {
            row = i;
            while (r.ui->browseIdx() < row) r.key(Key::Right);
        }
    r.key(Key::Ok);
    if (r.ui->mode() != Mode::Sound) r.soundKey(Key::Flt1);
    r.marked(Key::Add);
    ok(r.ui->mode() == Mode::Save && r.ui->saveSource() == -1 && r.cell(5).dis &&
           std::string(r.ui->saveName(), 4) == "Tin ",
       "a built-in preset: the mode is NEW only: '" + std::string(r.ui->saveName()) + "'");
    r.turn(5, 1);
    ok(r.val(5) == "NEW" && has(r.toast(), "NOTHING TO REPLACE"), "turning it says why");
    r.sv.now += 500;
    r.key(Key::Ok);
    ok(presetExists(1001), "the next new preset takes the next id: " + r.toast());
    strcpy(r.pj->name, "NEW SONG");
    r.marked(Key::Add);
    r.turn(5, -1);
    strcpy(r.pj->name, "OWL LAMP");   // a SAVE that waited gave it one meanwhile
    r.sv.now += 500;
    r.key(Key::Ok);
    ok(presetExists(1002) && !strcmp(r.pj->name, "OWL LAMP"),
       std::string("a song named while SAVE is open keeps that name: ") + r.pj->name);
    // a card that cannot be written; no card
    r.marked(Key::Add);
    r.turn(5, -1);
    r.sv.now += 500;
    dp.failWrites = true;
    const int n = presetCount();
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && has(r.toast(), "CARD WRITE FAILED") && presetCount() == n,
       "a write that fails says so and changes nothing: " + r.toast());
    dp.failWrites = false;
    presetsForget();
    r.key(Key::Ok);
    ok(r.ui->mode() == Mode::Save && has(r.toast(), "NO PRESET FOLDER"), "no card: " + r.toast());
    r.key(Key::Lane);
    presetsOpen(dp);
    {
        Rig b;
        loadInBrowse(b, 11);
        b.marked(Key::Add);
        b.sv.now += 500;
        b.turn(1, 1);
        b.key(Key::Ok);
        ok(b.ui->mode() == Mode::Browse &&
               b.ui->browseItem(b.ui->browseIdx()) == partEd(b.ui->project(), b.ui->part()).preset,
           "saved from BROWSE: the cursor is on the saved preset");
    }
    r.fx();
    r.home();
    r.tap(8);
    r.key(Key::PartK);
    r.marked(Key::Add);
    ok(r.ui->mode() == Mode::Save && has(r.toast(), "SAVE"), "a sampler lane: " + r.toast());
}

static void testPresetFx() {
    int rich = -1, plain = -1;
    FxSettings probe;
    for (int k = 0; k < presetCount(); ++k) {
        const int i = presetIdAt(k);
        if (presetEngine(i) != core::unit::Prism) continue;
        presetLoad(i);
        defaultFx(probe);
        applyPresetFx(probe, 0, i);
        if (rich < 0 && probe.send[0][0] > 0 && probe.send[0][1] > 0) rich = i;
        if (plain < 0 && probe.send[0][0] == 0 && probe.send[0][1] == 0 && probe.send[0][2] == 0 &&
            probe.amp[0][0] == 0)
            plain = i;
    }
    ok(rich >= 0 && plain >= 0, "the library has presets with and without effects");
    if (rich < 0 || plain < 0) return;
    presetLoad(rich);
    presetLoad(plain);
    FxSettings f;
    defaultFx(f);
    applyPresetFx(f, 1, rich);
    ok(f.send[1][0] > 0 && f.send[1][1] > 0 && f.send[0][0] == 0 && f.send[2][0] == 0,
       "a preset sets its part's sends and no other part's");
    {
        FxSettings g;
        defaultFx(g);
        ok(applyPresetFx(g, kSounds - 1, rich) && g.send[kSounds - 1][0] > 0 && g.send[2][0] == 0,
           "and the last part gets its preset's effects too");
    }
    ok(f.delay[1] != fxDefault(FX_DELAY, 1) || f.delay[2] != fxDefault(FX_DELAY, 2) ||
           f.reverb[1] != fxDefault(FX_REVERB, 1),
       "and the shared effects take its character");
    const int16_t rv[8] = {f.reverb[0], f.reverb[1], f.reverb[2], f.reverb[3],
                           f.reverb[4], f.reverb[5], f.reverb[6], f.reverb[7]};
    FxSettings g;
    defaultFx(g);
    g.send[2][1] = 40;
    g.reverb[1] = 3;
    applyPresetFx(g, 0, rich);
    ok(g.reverb[1] == 3 && g.send[0][1] > 0,
       "a shared effect another part sends to is not overwritten (the send is still set)");
    g.send[2][1] = 0;
    applyPresetFx(g, 0, rich);
    ok(g.reverb[1] != 3, "when no other part uses it, it takes the preset's");
    (void)rv;
    applyPresetFx(f, 1, plain);
    bool clear = true;
    for (int k = 0; k < kSendsUsed; ++k) clear = clear && f.send[1][k] == 0;
    ok(clear && f.amp[1][0] == 0, "a preset without effects leaves the part dry, its amp off");
    ok(f.send[1][3] == 0, "the spare send stays 0");

    Rig r;
    r.key(Key::PartK);
    int row = -1;
    for (int i = 0; i < r.ui->browseCount(); ++i)
        if (r.ui->browseItem(i) == rich) row = i;
    ok(row >= 0, "the preset is in the BROWSE list");
    while (r.ui->browseIdx() < row) r.key(Key::Down);
    const FxSettings before = r.pj->fx;
    const int part = r.ui->part();
    r.key(Key::Ok);
    ok(partEd(*r.pj, part).preset == rich && sendOf(*r.pj, part, 0) > 0 && sendOf(*r.pj, part, 1) > 0,
       "OK loads the preset and its sends");
    ok(r.sv.holds > 0 && r.sv.held == 0, "the sends and the amp change with the audio held, and let go");
    r.key(Key::SongK);
    ok(memcmp(&before, &r.pj->fx, sizeof(before)) == 0, "undo puts the effects back exactly");

    {
        int offDefaults = 0, offTotal = 0, ranges = 0;
        for (int k = 0; k < presetCount(); ++k) {
            const int i = presetIdAt(k);
            if (presetEngine(i) != core::unit::Prism) continue;
            presetLoad(i);
            FxSettings x;
            defaultFx(x);
            applyPresetFx(x, 0, i);
            FxSettings y = x;
            sanitizeFx(y);
            // sanitize clears the unused send columns: DELAY and REVERB are COLOUR's
            memcpy(y.send, x.send, sizeof x.send);
            ranges += memcmp(&x, &y, sizeof(x)) != 0;
            if (x.amp[0][0] == 0) {
                ++offTotal;
                bool same = true;
                for (int k = 0; k < kFxParams; ++k) same = same && x.amp[0][k] == fxDefault(FX_AMP, k);
                offDefaults += same;
            }
        }
        ok(ranges == 0,
           "every preset's effects are inside the knob ranges (sanitize leaves them as they are): " +
               std::to_string(ranges));
        ok(offTotal > 50 && offDefaults == offTotal,
           "a preset without an amp keeps the amp knobs at their defaults: " + std::to_string(offDefaults) + " of " +
               std::to_string(offTotal));
    }
    {
        Rig q;
        q.key(Key::PartK);
        int row2 = -1;
        for (int i = 0; i < q.ui->browseCount(); ++i)
            if (q.ui->browseItem(i) == rich) row2 = i;
        while (q.ui->browseIdx() < row2) q.key(Key::Down);
        const int part2 = q.ui->part();
        q.pj->fx.comp[0] = 1;   // on before the load, and not the preset's business
        setSend(*q.pj, (part2 + 1) % 3, 0, 33);
        const FxSettings pre = q.pj->fx;
        const int preSend[2] = {sendOf(*q.pj, part2, 0), sendOf(*q.pj, part2, 1)};
        q.key(Key::Ok);
        const FxSettings post = q.pj->fx;
        ok(post.comp[0] == 1 && sendOf(*q.pj, (part2 + 1) % 3, 0) == 33,
           "a load leaves the compressor and the other parts' sends alone");
        q.key(Key::SongK);
        ok(sendOf(*q.pj, part2, 0) == preSend[0] && sendOf(*q.pj, part2, 1) == preSend[1] &&
               q.pj->fx.amp[part2][0] == pre.amp[part2][0],
           "undo gives back the part's sends and amp");
        ok(memcmp(&q.pj->fx, &pre, sizeof(pre)) == 0, "and every shared effect");
        ok(q.pj->fx.comp[0] == 1 && sendOf(*q.pj, (part2 + 1) % 3, 0) == 33,
           "and the compressor and the other part's send");
    }
    {
        int amped = -1;
        const auto brings = [](int i) {   // 1 an amp, 0 none, -1 not one of the card's PRISM sounds
            if (presetEngine(i) != core::unit::Prism || !presetLoad(i)) return -1;
            FxSettings x;
            defaultFx(x);
            applyPresetFx(x, 0, i);
            return x.amp[0][0] ? 1 : 0;
        };
        for (int k = 0; k < presetCount() && amped < 0; ++k)
            if (brings(presetIdAt(k)) == 1) amped = presetIdAt(k);
        ok(amped >= 0, "(a preset with an amp)");
        Rig q;
        fx::lane::Settings& s = q.pj->sounds[0].slots;
        s.rec[0].effect = core::unit::LaneDelay;
        const fx::lane::Record mine = s.rec[0];
        const FxSettings fx0 = q.pj->fx;
        presetLoad(amped);
        ok(q.ui->debugLoadPreset(0, amped) && soundsAmp(s) == 1 && s.places()[0] == 1 &&
               q.pj->fx.amp[0][0] == fx0.amp[0][0],
           "a preset's amp goes first among the lane's effects");
        {   // the amp is an insert, and a file keeps it so
            Rig f;
            for (int i = 0; i < cap::kLaneFxRunning; ++i)
                f.pj->sounds[kLanes - 1 - i / cap::kLaneFx].slots.rec[i % cap::kLaneFx].effect = core::unit::LaneRoom;
            ok(!laneEffectFits(*f.pj, 0, 0) && laneEffectFits(*f.pj, kLanes - 1, 0),
               "the thirteenth has no room, and one that is there may be changed for another");
            presetLoad(amped);
            ok(f.ui->debugLoadPreset(0, amped) && !f.pj->sounds[0].slots.any() && f.pj->fx.amp[0][0] > 0 &&
                   laneEffects(*f.pj) == cap::kLaneFxRunning,
               "a preset's amp in a full song stays an insert");
            const std::unique_ptr<Project> opened(new Project(*f.pj));
            oldAmpsMove(*opened);
            sanitize(*opened, engines::paramsOf);
            bool same = opened->fx.amp[0][0] == f.pj->fx.amp[0][0];
            for (int l = 0; l < kLanes; ++l)
                same = same && !memcmp(&opened->sounds[l].slots, &f.pj->sounds[l].slots, sizeof(fx::lane::Settings));
            ok(same, "and is there when the song opens again, with every other lane's effects");
        }
        Rig n;
        const int lane = n.ui->part();
        fx::lane::Settings& t = n.pj->sounds[lane].slots;
        t = s;
        setLock(n.pj->grounds[3], stepPos(lane, 0), slotLockKey(1, 2), 900);
        Mover* const mv = n.pj->sounds[lane].movers;
        mv[2] = mv[3] = Mover{};
        mv[2].source = mv[3].source = moverWorld(0, 0);
        mv[2].depth = mv[3].depth = 500;
        mv[2].target = slotTarget(0, 0);
        mv[3].target = slotTarget(1, 1);
        const auto onRecord = [&](int r) {
            int c = 0;
            for (int i = 0; i < cap::kMovers; ++i)
                c += mv[i].source != MSRC_OFF && isSlotTarget(mv[i].target) && slotRecord(mv[i].target) == r;
            return c;
        };
        n.key(Key::PartK);
        int row = 0;
        while (row < n.ui->browseCount() && brings(n.ui->browseItem(row)) != 0) ++row;
        while (n.ui->browseIdx() < row) n.key(Key::Right);
        n.key(Key::Ok);
        ok(soundsAmp(t) < 0 && !memcmp(&t.rec[0], &mine, sizeof mine) && t.rec[1].effect == core::kNoUnit,
           "the next sound takes it out, and nothing else");
        ok(n.pj->grounds[3].nLocks == 0, "with the steps' locks on it, in every Ground");
        ok(onRecord(0) == 1 && onRecord(1) == 0, "and the mover on it; the one on the player's own effect stays");
        n.key(Key::SongK);
        ok(onRecord(1) == 1, "undo brings that mover back");
        ok(soundsAmp(t) == 1 && lockValue(n.pj->grounds[3], stepPos(lane, 0), slotLockKey(1, 2), -1) == 900,
           "undo brings both back");
    }
    {
        DirPresets& dp = shippedPresets();
        presetsOpen(dp);
        dp.failFiles = true;
        Rig q;
        q.key(Key::PartK);
        int row3 = -1;
        for (int i = 0; i < q.ui->browseCount(); ++i)
            if (q.ui->browseItem(i) == rich) row3 = i;
        while (q.ui->browseIdx() < row3) q.key(Key::Down);
        const Project before = *q.pj;
        q.key(Key::Ok);
        const char* tt = q.ui->toast();
        ok(tt && strstr(tt, "PRESET UNREADABLE"),
           std::string("an unreadable preset file says so: ") + (tt ? tt : "(no toast)"));
        ok(memcmp(&before.sounds[q.ui->part()], &q.pj->sounds[q.ui->part()], sizeof(Sound)) == 0 &&
               memcmp(&before.fx, &q.pj->fx, sizeof(FxSettings)) == 0 && q.ui->mode() == Mode::Browse,
           "and the part and the effects are as they were, BROWSE stays open");
        dp.failFiles = false;
        presetsOpen(dp);
        q.key(Key::Ok);
        ok(partEd(*q.pj, q.ui->part()).preset == rich, "the same preset loads once the card reads again");
    }
}

static std::vector<uint16_t> frameOf(Rig& r) {
    static uint8_t arena[64 * 1024];
    static uint16_t strip[gfx::kWidth * 20];
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    ok(!cv.overflowed(), "the frame fits the board's display list");
    std::vector<uint16_t> fb((size_t)gfx::kWidth * gfx::kHeight);
    for (int y = 0; y < gfx::kHeight; y += 20) {
        const int rows = gfx::kHeight - y < 20 ? gfx::kHeight - y : 20;
        cv.raster(strip, y, rows);
        memcpy(&fb[(size_t)y * gfx::kWidth], strip, sizeof(uint16_t) * gfx::kWidth * rows);
    }
    return fb;
}

// gfx/Moments.h: no row of the screen is much lighter than the one over it, or a line shows
static void testLightHasNoEdge() {
    static app::UiFrameState f;
    static uint8_t arena[8 * 1024];
    const auto sharpest = [](float climb, float swell, bool& whole) {
        f = app::UiFrameState{};
        f.moments.climb = climb;
        f.moments.swell = swell;
        gfx::Canvas cv(arena, sizeof(arena));
        cv.begin(0x101010);   // about HOME's black
        gfx::page::drawMoments(cv, f, false);
        static uint16_t strip[gfx::kWidth * 20];
        int most = 0, last = 2;   // of red, 0..31: the ground's own is 2
        whole = true;
        for (int y = 0; y < gfx::kHeight; y += 20) {
            cv.raster(strip, y, 20);
            for (int i = 0; i < 20; ++i) {
                const int red = strip[i * gfx::kWidth] >> 11;
                most = std::max(most, abs(red - last));
                last = red;
                whole = whole && red > 2;
            }
        }
        return most;
    };
    bool whole = false, foot = false;
    int fill = 0, peak = 0;
    for (int i = 0; i <= 100; ++i) {
        fill = std::max(fill, sharpest((float)i / 100.0f, 0.0f, whole));
        peak = std::max(peak, sharpest(0.0f, (float)i / 100.0f, foot));
    }
    ok(whole, "a full FILL lights the whole page, to the top");
    ok(!foot, "PEAK's beat only its foot");
    ok(fill <= 2 && peak <= 3, "and neither has an edge: " + std::to_string(fill) + ", " + std::to_string(peak));
}

// Frost melts when what TEMP moved is home.
static void testFrostIsTemps() {
    const auto frost = [](Rig& r) {
        static app::UiFrameState f;
        f = app::UiFrameState{};
        r.ui->frame(f);
        return f.moments.frost;
    };
    const auto wait = [](Rig& r, int ms) {
        bool drawn = false;
        for (; ms > 0; ms -= 33) {
            const uint32_t was = r.ui->revision();
            r.sv.now += 33;
            r.ui->tick();
            drawn = drawn || r.ui->revision() != was;
        }
        return drawn;
    };
    for (const Place p : {Place::Home, Place::Excite, Place::Fx}) {
        Rig r;
        r.pj->fx.reverb[1] = 127;   // DECAY's top stop
        r.key(viewOf(p).key);
        wait(r, 1000);
        ok(frost(r) == 0.0f, "REVERB on FREEZE brings no frost");
        r.ui->keyDown(Key::StepK);
        ok(wait(r, 500) && frost(r) > 0.1f, "TEMP held does, stopped too, on every page");
        const float was = frost(r);
        wait(r, 2000);
        ok(frost(r) > was, "and it goes on growing");
        r.ui->keyUp(Key::StepK);
        ok(wait(r, 1000) && frost(r) == 0.0f, "let go, it melts");
    }
    Rig r;
    r.key(viewOf(Place::Excite).key);
    r.tp.playing = 1;
    r.ui->keyDown(Key::StepK);
    r.ui->turn(0, 5);
    wait(r, 1000);
    r.ui->keyUp(Key::StepK);   // its line does not come: nobody runs the sequencer here
    const float was = frost(r);
    wait(r, 300);
    ok(app::tempPending(r.tp.temp) && frost(r) >= was, "it stays until TEMP's line has come");
    r.tp.temp.landed = r.tp.temp.posted;
    wait(r, 1000);
    ok(frost(r) == 0.0f, "and melts from there");
}

// gfx/Frost.h at its fullest
static void testFrostLeavesWords() {
    static uint8_t arena[48 * 1024];
    static uint16_t strip[2][gfx::kWidth * 20];
    const int kX = 12, kY = 100;
    const auto page = [&](gfx::Canvas& cv, float frost) {
        cv.begin(0x101010);
        cv.text(gfx::fonts::kDisplay600_16, kX, kY, "WORDS", 0xffffff);
        gfx::drawFrost(cv, frost, 0.0f, true, 1);   // the first knob has a capsule
    };
    gfx::Canvas bare(arena, sizeof arena / 2), iced(arena + sizeof arena / 2, sizeof arena / 2);
    page(bare, 0.0f);
    page(iced, 1.0f);
    ok(!iced.overflowed(), "all of the frost fits in half the board's display list");
    const int wide = gfx::Canvas::measure(gfx::fonts::kDisplay600_16, "WORDS");
    int words = 0, capsule = 0, ice = 0;
    for (int y = 0; y < gfx::kHeight; y += 20) {
        bare.raster(strip[0], y, 20);
        iced.raster(strip[1], y, 20);
        for (int i = 0; i < gfx::kWidth * 20; ++i) {
            if (strip[0][i] == strip[1][i]) continue;
            const int px = i % gfx::kWidth, py = y + i / gfx::kWidth, cx = gfx::page::capX(0);
            ++ice;
            words += px >= kX && px < kX + wide && py >= kY && py < kY + 16;
            capsule += px >= cx && px < cx + gfx::page::kCapW && py >= gfx::page::kCapTopY &&
                py < gfx::page::kCapTopY + gfx::page::kCapH;
        }
    }
    ok(ice > 5000 && !words && !capsule,
       "frost " + std::to_string(ice) + " px, on words " + std::to_string(words) + ", on a capsule " +
           std::to_string(capsule));
}

static void testStepKnobs() {
    Rig r;
    LaneHead& h = r.pj->grounds[r.tp.pat].lanes[0];
    setSource(h, SRC_STEPS);
    r.step();
    StepCore& s = stepAt(r.pj->grounds[r.tp.pat], 0, 0);
    setStepOn(s, false);
    ok(r.cell(0).idle && r.cell(5).idle, "an empty step's knobs rest");
    r.turn(0, -6);
    ok(stepOn(s) && s.micro == -6 && r.val(0) == "-25% EARLY",
       "NUDGE puts the note there and pulls it a quarter step early: " + r.val(0));
    r.key(Key::SongK);
    ok(!stepOn(s) && s.micro == 0, "one UNDO takes note and nudge back");
    r.turn(5, 1);
    ok(stepOn(s), "so does VELOCITY");
    r.turn(0, 99);
    ok(s.micro == lim::kMicro.hi && r.val(0) == "+46% LATE", "NUDGE stops short of the next line: " + r.val(0));
    r.turn(0, -11);
    ok(r.val(0) == "ON GRID", "and in the middle it is on the grid: " + r.val(0));
    r.turn(1, 2);
    ok(ratchet(s) == 3 && r.val(1) == "3 HITS" && energyLo(s) == EN_BREAK && energyHi(s) == EN_PEAK,
       "RATCHET, and the ENERGY window beside it stays: " + r.val(1));
    ok(r.val(2) == "ALL" && r.val(3) == "ALWAYS", "a new step plays at every Energy, always");
    const char* const up[] = {"GROUND UP", "LIFT UP", "PEAK", "PEAK"};
    for (const char* w : up) {
        r.turn(2, 1);
        ok(r.val(2) == w, std::string("ENERGY up: ") + w + ", " + r.val(2));
    }
    const char* const down[] = {"LIFT UP",     "GROUND UP", "ALL",       "TO LIFT", "LIFT",
                                "GROUND-LIFT", "GROUND",    "TO GROUND", "BREAK",   "BREAK"};
    for (const char* w : down) {
        r.turn(2, -1);
        ok(r.val(2) == w, std::string("ENERGY down: ") + w + ", " + r.val(2));
    }
    ok(ratchet(s) == 3 && energyLo(s) == EN_BREAK && energyHi(s) == EN_BREAK, "and the hits beside it stay");
    const char* const plays[] = {"FILL",   "NOT FILL", "FIRST",  "1 OF 2", "2 OF 2",
                                 "1 OF 3", "2 OF 3",   "3 OF 3", "1 OF 4"};
    for (const char* w : plays) {
        r.turn(3, 1);
        ok(r.val(3) == w, std::string("PLAYS: ") + w + ", " + r.val(3));
    }
    ok(s.cond == condAofB(1, 4), "1 OF 4 is A of B");
    for (int i = 0; i < 60; ++i) r.turn(3, 1);
    ok(s.cond == condAofB(8, 8) && r.val(3) == "8 OF 8", "and stops at 8 OF 8: " + r.val(3));
    for (int i = 0; i < 60; ++i) r.turn(3, -1);
    ok(s.cond == COND_ALWAYS, "every stop on the way back");
    h.arp.mode = 1;
    r.turn(1, 1);
    ok(ratchet(s) == 3 && r.cell(1).dis && has(r.toast(), "ARP SPLITS"),
       "an arpeggio splits the step itself: " + r.toast());
    h.arp.mode = 0;
    r.key(Key::Sub);
    ok(r.labels(0) == "PATTERN,HITS,ROTATE,FILL" && !r.cell(2).dis,
       "the page's key gives the knobs back to the lane: " + r.labels(0));
    r.turn(1, 1);
    ok(heardFrom(h) == SRC_EUCLID && !r.cell(2).dis, "HITS makes a rhythm, and ROTATE turns it round");
}

// HITS n plays n hits whatever the lane had; ROTATE takes the locks along.
static void testHitsOnWrittenSteps() {
    const auto plays = [](Ground& g, int lane) {
        int n = 0;
        for (int i = 0; i < g.lanes[lane].len; ++i) n += stepPlays(g, lane, i, false);
        return n;
    };
    for (int written : {1, 4, 8, 16}) {
        Rig r;
        r.key(Key::Sub);
        Ground& g = r.pj->grounds[r.tp.pat];
        LaneHead& h = g.lanes[0];
        setSource(h, SRC_STEPS);
        h.len = 16;
        h.euK = 4;
        h.euR = 5;
        for (int i = 0; i < cap::kMaxSteps; ++i) freshStep(stepAt(g, 0, i), h.gate);
        for (int i = 0; i < 16; i += 16 / written) {
            setStepNotch(*r.pj, g, 0, i, 3);
            setStepOn(stepAt(g, 0, i), true);
            stepAt(g, 0, i).cond = COND_FILL;
        }
        const Ground was = g;
        ok(r.val(1) == std::to_string(written), "HITS counts the written steps: " + r.val(1));
        const int dir = written == 16 ? -1 : 1;
        r.turn(1, dir);
        ok(plays(g, 0) == written + dir && r.val(1) == std::to_string(written + dir) && stepPlays(g, 0, 0, false),
           "one click from " + std::to_string(written) + " written: " + std::to_string(plays(g, 0)) + " play");
        ok(!memcmp(&was.steps, &g.steps, sizeof was.steps), "the written steps are as they were");
        ok(has(r.toast(), "NOT ALWAYS HEARD"), "and a hit on a step that plays now and then is said: " + r.toast());
        r.turn(0, -1);
        r.sv.now += 1000;
        r.ui->tick();
        ok(h.under == SRC_STEPS && plays(g, 0) == written && !memcmp(&was.steps, &g.steps, sizeof was.steps),
           "PATTERN back at STEPS plays them again");
        r.key(Key::SongK);
        r.key(Key::SongK);
        ok(!memcmp(&was, &g, sizeof(g)), "one UNDO brings the written steps back");
    }
    Rig r;
    r.key(Key::Sub);
    Ground& g = r.pj->grounds[r.tp.pat];
    LaneHead& h = g.lanes[1];
    r.laneOn(1);
    setSource(h, SRC_STEPS);
    h.len = 5;
    h.euR = 0;
    clearLaneLocks(g, 1);
    for (int i = 0; i < cap::kMaxSteps; ++i) freshStep(stepAt(g, 1, i), h.gate);
    ok(r.cell(2).dis, "ROTATE rests on an empty lane");
    for (int i : {0, 3, 7}) setStepOn(stepAt(g, 1, i), true);
    ok(setLock(g, stepPos(1, 0), kLockColour, 11) && setLock(g, stepPos(1, 3), kLockColour, 33) &&
           setLock(g, stepPos(1, 3), kLockColour + 1, 34) && setLock(g, stepPos(1, 7), kLockColour, 77) &&
           setLock(g, stepPos(0, 4), kLockColour, 1) && setLock(g, stepPos(2, 0), kLockColour, 2),
       "locks on the lane, past its length, and on its neighbours");
    const Ground was = g;
    r.turn(2, 1);
    r.turn(2, 1);
    ok(stepOn(stepAt(g, 1, 2)) && stepOn(stepAt(g, 1, 0)) && plays(g, 1) == 2 && stepOn(stepAt(g, 1, 7)) &&
           r.val(2) == "2",
       "ROTATE: the steps go two on, round the lane's length, and the one past it stays: " + r.val(2));
    ok(lockValue(g, stepPos(1, 2), kLockColour, 0) == 11 && lockValue(g, stepPos(1, 0), kLockColour, 0) == 33 &&
           lockValue(g, stepPos(1, 0), kLockColour + 1, 0) == 34 && lockValue(g, stepPos(1, 7), kLockColour, 0) == 77 &&
           lockValue(g, stepPos(0, 4), kLockColour, 0) == 1 && lockValue(g, stepPos(2, 0), kLockColour, 0) == 2,
       "with their locks");
    r.turn(2, -1);
    r.turn(2, -1);
    ok(!memcmp(&was, &g, sizeof(g)), "and back again, byte for byte");
    for (int i = 0; i < 5; ++i) r.turn(2, 1);
    ok(!memcmp(&was, &g, sizeof(g)), "so does once round");
}

static void testSoundsOnAndWords() {
    Rig r;
    Sound& s = r.pj->sounds[0];
    r.key(Key::PartK);
    r.turn(4, 1);
    r.key(Key::Ok);
    const int id = r.ui->browseLoaded(0);
    ok(id >= 0 && r.ui->browseOn(0, id), "a preset just loaded is ON");
    s.colour[engines::colour::LEVEL] -= 10;
    s.colour[engines::colour::REVERB] += 10;
    ok(r.ui->browseOn(0, id), "the mix's knobs leave it ON");
    s.params[1] += 1;
    ok(!r.ui->browseOn(0, id), "a value of its own changed: not ON");
    r.key(Key::PartK);
    r.key(Key::PartK);
    const int first = r.ui->browseItem(0);
    ok(r.ui->browseIdx() == 0 && first >= 0, "and SOUNDS opens on the role's first");
    s.params[1] -= 1;
    r.home();
    r.key(Key::PartK);
    ok(r.ui->browseItem(r.ui->browseIdx()) == id, "put back, it opens on it");
    r.home();

    Ground& g = r.pj->grounds[r.tp.pat];
    setSource(g.lanes[0], SRC_STEPS);
    setStepOn(stepAt(g, 0, 0), true);
    r.clears();
    ok(has(r.toast(), "LANE 1 EMPTIED"), "the small ring on written steps empties the lane, and says so: " + r.toast());
    g.lanes[0].pitch = (uint8_t)Follow::Key;
    r.noteKeys();
    r.tp.playing = 1;
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    ok(has(r.toast(), "NOT RECORDED: REC OFF") && !stepOn(stepAt(g, 0, 0)),
       "a note key while it plays writes nothing, and says what would: " + r.toast());
    r.key(Key::Add);
    r.ui->layerDown(2);
    r.ui->layerUp(2);
    ok(!has(r.toast(), "NOT RECORDED: REC OFF"), "once a run");
    r.tp.playing = 0;
}

// Every lane can scroll to it.
static void testOwnPhrase() {
    Rig r;
    r.key(Key::Sub);
    Ground& g = r.pj->grounds[r.tp.pat];
    LaneHead &a = g.lanes[0], &b = g.lanes[1];
    setSource(a, SRC_EUCLID);
    a.len = 12;
    a.euK = 5;
    a.euR = 0;
    setStepOn(stepAt(g, 0, 1), !stepOn(stepAt(g, 0, 1)));
    stepAt(g, 0, 1).micro = 4;
    stepAt(g, 0, 1).energy = packEnergy(EN_BREAK, EN_PEAK, 3);
    r.marked(Key::Add);
    const Phrase* ph = phraseAt(*r.pj, kOwnPhraseId0);
    ok(ph && ph->len == 12 && has(r.toast(), "MINE 1 KEPT") && heardFrom(a) == SRC_EUCLID,
       "kept, and the lane plays on: " + r.toast());
    int wrong = 0;
    for (int i = 0; ph && i < 12; ++i) wrong += stepOn(ph->steps[i]) != stepPlays(g, 0, i, false);
    ok(ph && !wrong && ph->steps[1].micro == 4 && ratchet(ph->steps[1]) == 3,
       "its hits are the rhythm's and the taps', nudge and ratchet with them: " + std::to_string(wrong));
    r.key(Key::SongK);
    ok(!phraseAt(*r.pj, kOwnPhraseId0), "one UNDO takes it out");
    r.marked(Key::Add);
    while (r.val(0) != "PHRASE") r.turn(0, 1);
    ok(a.phrase == kOwnPhraseId0 && r.val(2) == "MINE 1",
       "PATTERN turned to PHRASE: the lane plays its own: " + r.val(2));
    r.marked(Key::Add);
    ok(has(r.toast(), "LANE'S STEPS"), "a phrase lane has no steps of its own to keep: " + r.toast());
    r.laneOn(1);
    r.pj->sounds[1].role = r.pj->sounds[0].role;
    setSource(b, SRC_PHRASE);
    b.phrase = 0;
    const uint8_t kind = phraseAt(*r.pj, kOwnPhraseId0)->kind;
    ok(r.ui->takePhrase(1, r.ui->phrases().at(r.ui->phrases().next(-1, 1, kind))),
       "another lane on the bank's first of that kind");
    r.turn(2, -1);
    ok(b.phrase == kOwnPhraseId0 && b.len == 12, "one click back round the end, and it plays MINE 1 too");
    setSource(a, SRC_STEPS);
    setSource(b, SRC_STEPS);
    r.laneOn(0);
    for (int i = 1; i < cap::kOwnPhrases; ++i) r.marked(Key::Add);
    ok(has(r.toast(), "MINE 8 KEPT"), "eight: " + r.toast());
    for (int i = 0; i < r.ui->phrases().count(); ++i) r.ui->takePhrase(1, r.ui->phrases().at(i));
    int own = 0;
    for (int k = 0; k < cap::kOwnPhrases; ++k) own += findPhrase(*r.pj, (uint16_t)(kOwnPhraseId0 + k)) >= 0;
    ok(own == cap::kOwnPhrases, "the whole bank scrolled past, all eight still there");
    setSource(b, SRC_PHRASE);
    b.phrase = kOwnPhraseId0;
    r.marked(Key::Add);
    ok(has(r.toast(), "MINE 2 REPLACED"), "a ninth takes the first no lane plays, and says so: " + r.toast());
    for (int k = 0; k < cap::kOwnPhrases; ++k) {
        setSource(g.lanes[k + 1], SRC_PHRASE);
        g.lanes[k + 1].phrase = (uint16_t)(kOwnPhraseId0 + k);
    }
    r.marked(Key::Add);
    ok(has(r.toast(), "TABLE FULL"), "all eight played: a ninth is refused: " + r.toast());
    g.lanes[0].euK = 0;
    for (int i = 0; i < a.len; ++i) setStepOn(stepAt(g, 0, i), false);
    r.marked(Key::Add);
    ok(has(r.toast(), "IS EMPTY"), "nothing to keep: " + r.toast());
}

// The same seats whatever plays the lane, a World over it or not
static void testLaneKnobs() {
    Rig r;
    r.key(Key::Sub);
    LaneHead& h = r.pj->grounds[r.tp.pat].lanes[r.ui->sel()];
    h.over = 1;
    ok(h.under == SRC_EUCLID && r.val(0) == "EUCLID" && r.label(3) == "FILL",
       "a lane under a World: PATTERN is its own: " + r.val(0));
    h.over = 0;
    setSource(h, SRC_EUCLID);
    h.energy = ER_BOTH;
    ok(r.labels(0) == "PATTERN,HITS,ROTATE,FILL" && r.val(3) == "BOTH" && r.labels(4) == "RATE,LENGTH,LILT,LEAN",
       "Euclid: " + r.labels(0) + " / " + r.labels(4));
    r.turn(3, -1);
    ok(h.energy == ER_RATCHET && r.val(3) == "ROLL", "FILL: ROLL");
    setSource(h, SRC_PHRASE);
    ok(r.labels(0) == "PATTERN,KIND,PHRASE,FILL" && r.labels(4) == "RATE,LENGTH,LILT,LEAN",
       "a phrase: " + r.labels(0) + " / " + r.labels(4));
    r.turn(3, -1);
    ok(h.energy == ER_ACCENT, "FILL turns on a phrase lane");
    r.ui->keyDown(Key::Shift);
    ok(r.label(3) == "FILL", "nine dots changes no knob");
    r.ui->keyUp(Key::Shift);
    r.sv.now += 1000;
    r.ui->tick();
    r.ui->keyDown(Key::Spare);
    ok(r.label(3) == "ROTATE", "and is ROTATE while the knob key is held");
    const int turned = h.rotate;
    r.ui->handTurn(3, 1);
    ok(h.rotate == turned + 1, "a click is a step, not a big one");
    r.ui->keyUp(Key::Spare);
    const int fill = h.energy;
    r.ui->handTurn(3, 1);
    ok(h.energy == fill, "what is left of that turn is not FILL's");
    r.sv.now += 400;
    r.key(Key::Osc2);
    ok(r.ui->mode() == Mode::Notes && r.labels(0) == "PITCH,ROOT,BASE,STRAY" &&
           r.labels(4) == "ARP,ARP RATE,ARP OCT,SLIDE",
       "NOTES: " + r.labels(0) + " / " + r.labels(4));
    {   // in the seat an arpeggio's GATE has
        const int16_t& all = r.pj->sounds[r.ui->sel()].colour[engines::colour::SLIDE];
        const int locks = r.pj->grounds[r.tp.pat].nLocks;
        r.turn(7, 5);
        ok(all > 0 && r.pj->grounds[r.tp.pat].nLocks == locks,
           "NOTES' SLIDE is the lane's, and locks no step: " + r.val(7));
        r.turn(4, 1);
        ok(r.label(7) == "ARP GATE", "ARP on: its GATE");
        r.turn(4, -1);
        r.turn(7, -100);
        ok(!all && r.label(7) == "SLIDE", "and OFF again");
    }
}

// A step stores its pitch, PITCH is a lens: a turn rewrites no note, so it turns back. NOTE goes by semitones on OWN
// NOTES, the scale's notes on IN KEY, degrees on FOLLOWS KEY, where BASE is the lens's and never the position's.
static void testPitchLens() {
    static_assert((int)Follow::Free == 0 && (int)Follow::Key == 1 && (int)Follow::Chord == 2 &&
                      (int)Follow::Auto == 3 && (int)Follow::InKey == 4 && (int)Follow::ToChord == 5,
                  "a song file stores these numbers: a new stop is a new number, and none moves");
    Rig r;
    int li = 0;
    while (li < kLanes && r.pj->sounds[li].engine == core::unit::Sampler) ++li;
    ok(li < kLanes, "a synth lane");
    r.ui->keyDown(Key::Shift);
    r.tap(li);
    r.ui->keyUp(Key::Shift);
    Project& pj = *r.pj;
    Ground& g = pj.grounds[r.tp.pat];
    LaneHead& h = g.lanes[li];
    setSource(h, SRC_STEPS);
    h.base = 0;
    h.root = 60;
    h.pitch = (uint8_t)Follow::Key;
    pj.key = 0;
    pj.scale = kScaleMajor;
    const auto notch = [&](int i) { return stepNotch(pj, g, li, stepAt(g, li, i)); };
    const auto sounds = [&](int i) { return stepSounds(pj, g, li, i, stepAt(g, li, i), nullptr); };
    for (int i = 0; i < h.len; ++i) {
        setStepOn(stepAt(g, li, i), false);
        setStepNotch(pj, g, li, i, 0);
    }
    setStepNotch(pj, g, li, 0, 2);
    setStepOn(stepAt(g, li, 0), true);
    ok(notch(0) == 2 && sounds(0) == 64, "degree III of C major over C4 is E4: " + std::to_string(sounds(0)));
    r.key(Key::Osc2);
    ok(r.label(0) == "PITCH" && r.val(0) == "FOLLOWS KEY", "PITCH: " + r.val(0));
    static Ground was;
    was = g;
    r.turn(0, -9);
    static const struct {
        const char* name;
        Follow f;
    } kStops[] = {{"OWN NOTES", Follow::Free},  {"IN KEY", Follow::InKey},        {"TO CHORD", Follow::ToChord},
                  {"FOLLOWS KEY", Follow::Key}, {"FOLLOWS CHORD", Follow::Chord}, {"AUTO", Follow::Auto}};
    for (const auto& stop : kStops) {
        ok(r.val(0) == stop.name && h.pitch == (uint8_t)stop.f,
           std::string("PITCH's stops in order: ") + stop.name + ", not " + r.val(0));
        ok(!memcmp(g.steps, was.steps, sizeof g.steps), std::string(stop.name) + ": the turn wrote no step");
        if (stop.f != Follow::Chord && stop.f != Follow::ToChord && stop.f != Follow::Auto)
            ok(sounds(0) == 64, std::string(stop.name) + ": the E is an E still (" + std::to_string(sounds(0)) + ")");
        // gfx/Screen.cpp drawCell: a value wider than the capsule less 14 takes the narrower face, cut at less 10; a
        // tag that does not fit is not drawn
        ok(gfx::Canvas::measure(gfx::page::F::kMono600_18, stop.name, gfx::page::kLsVal) <= gfx::page::kCapW - 14,
           std::string(stop.name) + " fits the knob's value");
        r.turn(0, 1);
    }
    ok(h.pitch == (uint8_t)Follow::Auto, "and stops at AUTO");
    static const struct {
        Role role;
        const char* tag;
    } kAuto[] = {{Role::Lead, "KEY"}, {Role::Bass, "CHORD"}, {Role::Kick, "IN KEY"}, {Role::None, "IN KEY"}};
    for (const auto& a : kAuto) {
        pj.sounds[li].role = (uint8_t)a.role;
        const std::string tag = r.cell(0).tag.c_str();
        ok(tag == a.tag, std::string("AUTO on a ") + roleDesc((uint8_t)a.role).name + " says what it comes to: " + tag);
        constexpr int kTagPad = 12, kTagGap = 10;   // (gfx/Screen.cpp)
        ok(gfx::Canvas::measure(gfx::page::F::kDisplay600_16, "PITCH", gfx::page::kLs04) + kTagGap +
                   gfx::Canvas::measure(gfx::page::F::kDisplay600_16, a.tag, gfx::page::kLs04) <=
               gfx::page::kCapW - 2 * kTagPad,
           std::string("... and ") + a.tag + " fits beside PITCH");
    }
    {   // with SCALE off there is no scale to fit a note to
        const uint8_t scaleWas = pj.scale;
        const auto tagOf = [&] { return std::string(r.cell(0).tag.c_str()); };
        pj.scale = 0;
        ok(r.val(0) == "AUTO" && tagOf() == "OWN" && !r.cell(0).idle,
           "AUTO that comes to IN KEY, SCALE off, says OWN: " + tagOf());
        h.pitch = (uint8_t)Follow::InKey;
        ok(r.val(0) == "IN KEY, SCALE OFF" && r.cell(0).idle, "IN KEY, SCALE off, says so and is dimmed: " + r.val(0));
        ok(sounds(0) == 64, "... and plays the note as written (" + std::to_string(sounds(0)) + ")");
        // the narrower face
        ok(gfx::Canvas::measure(gfx::page::F::kDisplay600_16, "IN KEY, SCALE OFF", 0) <= gfx::page::kCapW - 10,
           "... and the words fit the knob's value");
        for (const Follow f : {Follow::Free, Follow::ToChord, Follow::Key, Follow::Chord}) {
            h.pitch = (uint8_t)f;
            ok(!r.cell(0).idle && r.val(0).find("SCALE") == std::string::npos,
               "SCALE off dims no other PITCH: " + r.val(0));
        }
        pj.scale = scaleWas;
        h.pitch = (uint8_t)Follow::InKey;
        ok(r.val(0) == "IN KEY" && !r.cell(0).idle, "IN KEY with a scale is plain: " + r.val(0));
        h.pitch = (uint8_t)Follow::Auto;
    }
    r.turn(0, -2);
    ok(h.pitch == (uint8_t)Follow::Key && !memcmp(g.steps, was.steps, sizeof g.steps) && notch(0) == 2,
       "turned back to FOLLOWS KEY, the lane is as it was");
    r.step(0);
    r.ui->ps.cursor = 0;
    ok(r.label(4) == "NOTE", "a held step's NOTE knob");
    r.turn(4, 1);
    ok(notch(0) == 3 && sounds(0) == 65,
       "FOLLOWS KEY: a click is a degree, III to IV (" + std::to_string(sounds(0)) + ")");
    h.base = 2;
    ok(notch(0) == 3 && sounds(0) == 69,
       "BASE moves what the lane plays, and is no part of the step's position (" + std::to_string(notch(0)) + ", " +
           std::to_string(sounds(0)) + ")");
    r.turn(4, -1);
    ok(notch(0) == 2 && sounds(0) == 67, "... nor of what NOTE turns");
    h.base = 0;
    h.pitch = (uint8_t)Follow::Free;
    setStepNotch(pj, g, li, 0, 0);
    r.turn(4, 1);
    ok(notch(0) == 1 && sounds(0) == 61,
       "OWN NOTES: a click is a semitone, and C#4 is played as it is written (" + std::to_string(sounds(0)) + ")");
    h.pitch = (uint8_t)Follow::InKey;
    ok(notch(0) == 1 && sounds(0) == 60,
       "IN KEY: the same C# is played on the scale's nearest note (" + std::to_string(sounds(0)) + ")");
    setStepNotch(pj, g, li, 0, 0);
    r.turn(4, 1);
    ok(notch(0) == 2 && sounds(0) == 62,
       "IN KEY: a click is the scale's next note, C to D (" + std::to_string(notch(0)) + ")");
    r.turn(4, 2);
    ok(notch(0) == 5 && sounds(0) == 65, "... then E and F (" + std::to_string(notch(0)) + ")");
}

static void testLaneRate() {
    for (const int src : {SRC_STEPS, SRC_EUCLID}) {
        Rig r;
        r.key(Key::Sub);
        const int li = r.ui->sel();
        LaneHead& h = r.pj->grounds[r.tp.pat].lanes[li];
        setSource(h, (uint8_t)src);
        const LaneHead was = h;
        ok(r.val(4) == "NORMAL", "as written: " + r.val(4));
        r.turn(4, 1);
        ok(r.val(4) == "HALF" && ownRate(h) == PR_HALF && phraseRate(h) == PR_NORMAL, "a click: HALF");
        r.turn(4, 1);
        ok(r.val(4) == "DOUBLE" && ownRate(h) == PR_DOUBLE, "another: DOUBLE");
        r.turn(4, 1);
        ok(r.val(4) == "DOUBLE", "where it ends");
        r.key(Key::SongK);
        ok(!memcmp(&h, &was, sizeof h), "one UNDO has the lane as it was");
    }
    Rig r;
    r.key(Key::Sub);
    LaneHead& h = r.pj->grounds[r.tp.pat].lanes[r.ui->sel()];
    setSource(h, SRC_STEPS);
    h.len = 16;
    r.turn(4, 1);
    setSource(h, SRC_PHRASE);
    ok(phraseRate(h) == PR_NORMAL && ownRate(h) == PR_NORMAL, "a phrase on the lane keeps its own RATE");
    setSource(h, SRC_STEPS);
    ok(ownRate(h) == PR_HALF, "and the steps have theirs again after it");
}

// A World's picture rests within two seconds of STOP and is then drawn no more (worlds::FaceIn::rest)
static void testWorldRests() {
    Rig r;
    makeDemo(*r.pj);
    r.ui->layerDown(3);
    r.ui->layerUp(3);
    r.key(Key::Osc1);
    const auto drawn = [&](int ms) {
        int n = 0;
        for (int t = 0; t < ms; t += 20) {
            const uint32_t was = r.ui->revision();
            r.sv.now += 20;
            r.ui->tick();
            n += r.ui->revision() != was;
        }
        return n;
    };
    const int full = r.ui->rest();
    ok(full > worlds::kRestTicks, "never played, the scene is at rest");
    drawn(3000);
    ok(drawn(500) == 0, "... and stands still");
    r.tp.playing = true;
    drawn(100);
    ok(r.ui->rest() == 0, "while it plays, no rest");
    r.tp.playing = false;
    drawn(500);
    const int part = r.ui->rest();
    ok(part > 0 && part < full, "half a second after STOP it is on its way");
    ok(drawn(1400) >= 60, "... drawn all along");
    drawn(400);
    ok(r.ui->rest() == full, "after two seconds it is at rest");
    ok(drawn(5000) == 0, "... and the page asks for no more pictures");
    r.tp.playing = true;
    drawn(20);
    ok(r.ui->rest() == 0, "PLAY: no rest again");
    // the picture in which the motion has just ended is the last one drawn
    r.tp.playing = false;
    drawn(3000);
    r.key(Key::Flt2);
    ok(r.ui->mode() == Mode::Sound && r.ui->face() == 0, "BODY's scene");
    drawn(5000);
    for (const bool held : {false, true}) {   // held: a note that sounds for longer than the page waits for
        r.tp.hitAtMs[r.ui->sel()] = r.sv.now;
        r.sv.active[r.ui->sel()] = 1;
        drawn(held ? 6000 : 300);
        r.sv.active[r.ui->sel()] = 0;
        uint32_t was = 0;
        bool ran = false, last = false;
        for (int t = 0; t < 8000; t += 20) {
            const bool before = r.ui->moves().running;
            was = r.ui->revision();
            r.sv.now += 20;
            r.ui->tick();
            ran = ran || before;
            if (before && !r.ui->moves().running) last = r.ui->revision() != was;
        }
        ok(ran && last, held ? "a long note over, the scene is drawn until it lies still" : "and after a short one");
        ok(drawn(1000) == 0, "... and no more");
    }
}

static void testWorldPage() {
    Rig r;
    // Ground 1: Fireflies in slot A, Sandpile in B; lane 4 taps A on channel 1, lane 5 taps B on GRAIN
    makeDemo(*r.pj);
    r.sv.seq = r.seq;
    r.ui->layerDown(3);
    r.ui->layerUp(3);
    r.key(Key::Osc1);
    ok(r.ui->mode() == Mode::World && r.ui->faces() == 1 && r.ui->worldPage().slot() == 0,
       "WORLD opens on the World lane 4 is in, one face");
    ok(r.label(0) == "LANE 4 IN" && r.val(0) == "FIREFLIES" && r.label(1) == "PART" && r.label(2) == "STEPS" &&
           r.label(3) == "RANGE",
       "the top row is the lane's: " + r.label(0) + " .. " + r.label(3));
    ok(r.label(4) == "RATE" && r.label(7) == "COUNT",
       "the bottom row is the World's own four: " + r.label(4) + " .. " + r.label(7));
    ok(r.val(1) == "FLY 2", "PART is named by the world: " + r.val(1));
    Ground& g = r.pj->grounds[r.tp.pat];
    const std::string rate0 = r.val(4);
    r.turn(4, 1);
    ok(rate0 == "1/4" && r.val(4) == "1/4T", "the World's first knob, a detent a setting, by its name: " + r.val(4));
    r.key(Key::Spare);
    ok(r.label(0) == "LANE 4 IN" && r.label(1) == "PRESET" && r.label(2) == "SEED" && r.label(3) == "HEARS",
       "three bars, what the World runs by: " + r.label(0) + " .. " + r.label(3));
    ok(r.label(4) == "CYCLE" && r.label(5) == "MISCHIEF" && r.label(6) == "QUANTIZE" && r.label(7) == "GRID",
       "and CYCLE, MISCHIEF, QUANTIZE, GRID");
    r.turn(4, 2);
    ok(g.worlds[0].cycle == 2 && r.val(4) == "2 BARS", "CYCLE in bars: " + r.val(4));
    r.turn(4, -9);
    ok(g.worlds[0].cycle == 0 && r.val(4) == "OFF", "down to OFF");
    r.turn(6, 200);
    ok(g.worlds[0].quantize == 100, "QUANTIZE stops at 100");
    ok(r.val(7) == "1/16", "GRID: " + r.val(7));
    r.turn(7, -1);
    ok(g.worlds[0].grid == QG_8T && r.val(7) == "1/8T", "GRID goes coarse to fine: " + r.val(7));
    for (int i = 0; i < 9; ++i) r.turn(7, 1);
    ok(g.worlds[0].grid == QG_32 && r.val(7) == "1/32", "and stops at 1/32");
    r.key(Key::Spare);
    ok(r.label(4) == "RATE", "three bars again: the World's own");
    r.turn(1, 1);
    ok(g.lanes[3].channel == 2 && r.val(1) == "FLY 3", "PART moves the lane to the world's next channel");
    // playing, the slot the sequencer runs; stopped, the world as its setup starts it
    worlds::SlotView v;
    int slot = -1;
    uint8_t ch = 0;
    ok(r.ui->worldView(v, slot, ch) && slot == 0 && ch == 2, "the copy is slot A's, with the lane's channel");
    r.key(Key::Play);
    for (int b = 0; b < 400; ++b) r.seq->process(128, r.sv.now);
    ok(r.ui->worldView(v, slot, ch) && v.desc && v.desc->id == core::unit::Fireflies, "playing: the slot's own world");
    r.tp.energy = EN_PEAK;
    const uint8_t loud = r.ui->worldEnergy();
    r.tp.energy = EN_BREAK;
    ok(loud == EN_PEAK && r.ui->worldEnergy() == EN_BREAK,
       "the page knows the Energy playing: what it holds back is drawn as a ghost");
    const auto asks = [&r] {
        r.ui->tick();
        const uint32_t rev = r.ui->revision();
        r.ui->tick();
        return r.ui->revision() != rev;
    };
    ok(asks(), "playing, WORLD is drawn at the display's pace, not once a step");
    r.key(Key::Sub);
    ok(r.ui->mode() == Mode::Step && asks(), "STEP too: its light crosses the room");
    r.key(Key::Flt2);
    ok(r.ui->mode() == Mode::Sound && r.ui->face() == 0, "BODY's first page is a scene");
    r.tp.hitAtMs[r.ui->sel()] = r.sv.now;
    ok(asks(), "drawn at the display's pace while the lane's hit plays out");
    r.sv.now += 5000;
    ok(!asks(), "and not once the hit is over");
    r.sv.active[r.ui->sel()] = 1;
    ok(asks(), "but a note that is held goes on");
    r.sv.active[r.ui->sel()] = 0;
    r.key(Key::Osc1);
    r.key(Key::Right);
    ok(r.ui->worldPage().slot() == 1 && r.label(4) == "POUR" && r.val(0) == "FIREFLIES",
       "the arrows show the Ground's other World (Sandpile); the lane is where it was");
    r.key(Key::Left);
    ok(r.ui->worldPage().slot() == 0, "and back");
    r.key(Key::Stop);
    r.sv.now += 5000;
    r.ui->tick();
    ok(!asks(), "stopped, WORLD asks for no frame");
    r.key(Key::Flt2);
    r.sv.now += 5000;
    r.ui->tick();
    ok(!asks(), "nor does a scene");
    r.tp.hitAtMs[r.ui->sel()] = r.sv.now;
    ok(asks(), "but a sound played by hand plays out in it");
    r.sv.now += 5000;
    r.ui->tick();
    ok(!asks(), "and then it rests");
    r.key(Key::Osc1);
    r.ui->layerDown(4);
    r.ui->layerUp(4);
    ok(r.ui->worldPage().slot() == 1 && r.val(1) == "GRAIN",
       "another lane selected: the page follows its World (lane 5 is Sandpile's GRAIN)");
    makeDefaultProject(*r.pj);
    ok(r.label(0) == "LANE 5 IN" && r.val(0) == "NO WORLD" && r.cell(1).dis,
       "no World on the Ground: the first knob brings one");
    r.turn(0, 1);
    r.rests();
    ok(r.label(4) == "RATE" && heardFrom(r.pj->grounds[r.tp.pat].lanes[r.ui->sel()]) == SRC_WORLD,
       "the lane is in it, with its own knobs");
    r.key(Key::SongK);
    ok(heardFrom(r.pj->grounds[r.tp.pat].lanes[r.ui->sel()]) != SRC_WORLD, "UNDO takes it out");
}

static void testPickedWorldPlays() {
    for (int w = 1; w <= worlds::places(); ++w) {
        Rig r;
        HitRing ring;
        r.seq->setHitRing(&ring);
        r.sv.seq = r.seq;
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.key(Key::Osc1);
        for (int i = 0; i < w; ++i) r.turn(0, 1);
        r.rests();
        const LaneHead& l = r.pj->grounds[r.tp.pat].lanes[2];
        const char* name = worlds::atPlace(w)->name;
        if (worlds::atPlace(w)->ride) {
            ok(heardFrom(l) != SRC_WORLD, std::string(name) + " gives an order and no hits: the lane keeps its own");
            continue;
        }
        ok(heardFrom(l) == SRC_WORLD && r.pj->grounds[r.tp.pat].worlds[l.world].type == worlds::atPlace(w)->id,
           std::string("the lane plays ") + name);
        constexpr int kBar = 760;   // blocks at 118 BPM and 48 kHz
        r.key(Key::Play);
        if (worlds::atPlace(w)->names) {   // it plays what a lane found: a bar with four sounds, then on its own
            const uint8_t hear = r.pj->grounds[r.tp.pat].worlds[l.world].hear;
            ok(hear < kLanes, std::string(name) + " hears a lane at once");
            r.seq->listening(1u << hear, 1);
            for (int b = 0; b < kBar; ++b) {
                if (b % (kBar / 4) == 50) r.seq->found((double)r.seq->sampleClock(), 100, 1 + b / (kBar / 4), 1);
                r.seq->process(128, r.sv.now);
            }
        }
        const int before = ring.count(2);
        for (int b = 0; b < 2 * kBar; ++b) r.seq->process(128, r.sv.now);
        ok(ring.count(2) > before, std::string(name) + " sounds on the lane it was given to");
        r.key(Key::Stop);
        for (int i = 0; i < w + 1 && heardFrom(l) == SRC_WORLD; ++i) r.key(Key::SongK);
        ok(heardFrom(l) != SRC_WORLD, std::string("UNDO takes ") + name + " off the lane");
    }
}

static void testFrameSnapshot() {
    Rig r;
    r.home();
    r.tp.playing = 1;
    r.tp.shownStep = 5;
    r.tp.nextPat = 2;
    r.tp.fill = 1;
    r.sv.level = 3;
    r.ui->settle();
    UiFrameState f;
    r.ui->frame(f);
    ok(f.tp.playing == 1 && f.tp.shownStep == 5 && f.tp.nextPat == 2 && f.tp.fill == 1 && f.tp.pat == r.tp.pat,
       "the frame copies the transport");
    ok(f.degradeLevel == 3, "the frame has the degrade level");
    Cell c[8];
    r.ui->cells(c);
    bool same = true;
    for (int i = 0; i < 8; ++i)
        same = same && std::string(f.cells[i].value.c_str()) == c[i].value.c_str() &&
            std::string(f.cells[i].label.c_str()) == c[i].label.c_str();
    ok(same, "the frame's cells are Ui::cells()");
    r.tp.shownStep = 6;
    ok(f.tp.shownStep == 5, "a step the sequencer moves after the copy does not reach the frame");
    // the interrupt may move the step between Ui::tick() and the picture: the new step is then at its start
    r.ui->tick();
    r.sv.now += 90;
    {
        UiFrameState late;
        r.ui->frame(late);
        ok(late.tp.stepPart > 128, "a step grows older");
    }
    r.tp.shownStep = 7;
    {
        UiFrameState moved;
        r.ui->frame(moved);
        ok(moved.tp.shownStep == 7 && moved.tp.stepPart == 0,
           "a step that came after the tick is new: its part " + std::to_string(moved.tp.stepPart));
    }
    r.ui->tick();
    r.sv.now += 30;
    {
        UiFrameState on;
        r.ui->frame(on);
        ok(on.tp.stepPart > 0 && on.tp.stepPart < 128, "and goes on from there");
    }
    r.tp.playing = 0;
    r.tp.nextPat = -1;
    r.tp.fill = 0;
}

// What waits for the bar line, what a hold moved and what UNDO took back
static void testFrameShowsGestures() {
    const auto frame = [](Rig& r) {
        UiFrameState f;
        r.ui->settle();
        r.ui->frame(f);
        return f;
    };
    {
        Rig r;
        r.home();
        ok(!frame(r).wait.any(), "stopped, nothing waits, and the footer has no NEXT");
        r.pj->hand[0] = cardId("D01");
        r.key(Key::Play);
        r.seq->process(4800, 0);
        r.ui->keyDown(Key::Mute);
        r.ui->layerDown(2);
        r.ui->layerUp(2);
        r.ui->keyUp(Key::Mute);
        ok(frame(r).wait.mutes == 1u << 2, "a mute asked for while playing waits, on its lane");
        ok(frame(r).wait.any() && frame(r).wait.atBar() && frame(r).wait.beats == 4 && !frame(r).wait.groundBars,
           "NEXT has it, four beats from the bar line");
        r.tp.shownStep = 13;
        ok(frame(r).wait.beats == 1, "and one in the last beat");
        r.tp.nextPat = 1;
        ok(frame(r).wait.ground == 1 &&
               frame(r).wait.groundBars == (r.pj->grounds[r.tp.pat].bars > 1 ? r.pj->grounds[r.tp.pat].bars : 0),
           "a Ground queued in bar 1 waits for every bar of the one playing");
        r.tp.shownStep = (int16_t)((r.pj->grounds[r.tp.pat].bars - 1) * cap::kStepsPerBar);
        ok(!frame(r).wait.groundBars && frame(r).wait.atBar(), "and in its last bar for the bar line");
        r.tp.nextPat = -1;
        r.tp.shownStep = 0;
        r.ui->keyDown(Key::Glob);
        r.ui->layerDown(0);
        r.ui->layerUp(0);
        r.ui->keyUp(Key::Glob);
        const int slot = (int)deckCard(cardId("D01"))->slot;
        ok(frame(r).wait.card[slot] == cardId("D01"), "a card played waits, in its place on the table");
        for (int i = 0; i < 400 && r.tp.gstep < cap::kStepsPerBar; ++i) r.seq->process(480, 0);
        r.seq->process(480, 0);
        const UiFrameState f = frame(r);
        ok(!f.wait.any() && r.pj->sounds[2].mute && r.tp.cards.idAt((CardSlot)slot) == cardId("D01"),
           "the bar line lands them, and nothing waits");
        r.ui->keyDown(Key::Glob);
        r.ui->layerDown(0);
        r.ui->layerUp(0);
        r.ui->keyUp(Key::Glob);
        ok(frame(r).wait.lifts == 1u << slot, "its key again: it waits to lift");
        landingsGone(r.tp);
        ok(!frame(r).wait.any(), "another song in memory drops it, and its mark");
        r.ui->keyDown(Key::Glob);
        r.ui->layerDown(0);
        r.ui->layerUp(0);
        r.ui->keyUp(Key::Glob);
        ok(frame(r).wait.any(), "asked for again");
        r.key(Key::Stop);
        ok(!frame(r).wait.any(), "STOP: nothing waits any more");
    }
    {
        Rig r;
        r.home();
        const float home = r.cell(7).bar;
        r.ui->keyDown(Key::StepK);
        for (int i = 0; i < 9; ++i) r.turn(7, -3);
        ok(fabsf(frame(r).home[7] - home) < 1e-6f && r.cell(7).bar < home,
           "TEMP held: the turned knob keeps a mark where it was");
        ok(frame(r).home[5] < 0, "... and the others have none");
        r.ui->keyUp(Key::StepK);
        r.ui->settle();
        ok(frame(r).home[7] < 0 && fabsf(r.cell(7).bar - home) < 1e-6f, "let go: it is home, and the mark is gone");
        const UiFrameState still = frame(r);
        ok(!still.cells[2].pend && std::string(still.cells[2].value.c_str()) == "GROUND",
           "ENERGY shows the rest level");
        r.ui->keyDown(Key::Fill);
        const UiFrameState f = frame(r);
        ok(f.cells[2].pend && std::string(f.cells[2].value.c_str()) == "PEAK",
           "FILL held: ENERGY shows where it has lifted to");
        r.ui->keyUp(Key::Fill);
        ok(!frame(r).cells[2].pend, "... and rest again after");
    }
    {
        Rig r;
        r.home();
        r.tap(0);
        r.turn(7, -9);
        r.sv.now += 3000;
        r.ui->tick();
        r.tap(4);
        r.key(Key::SongK);
        ok(r.ui->flashLeftMs(0) > 0 && r.ui->flashLeftMs(4) == 0,
           "UNDO lights the lane it changed, not the one selected");
        ok(r.toast().find("LANE 1") != std::string::npos, "... and names it");
    }
}

// Three bars never takes the player to another page; L held + a lane key goes to that Ground from any page while one
// plays.
static void testThreeBarsAndGrounds() {
    Rig r;
    for (const Key page : {Key::Lane, Key::Mixer, Key::Amp}) {
        r.home();
        r.tap(3);
        if (page != Key::Lane) r.key(page);
        const Place at = r.ui->place();
        r.key(Key::Ok);
        ok(r.ui->place() == at && r.ui->sel() == 3 && r.toast() == "NOTHING TO PICK HERE",
           "three bars stays on the page: " + r.toast());
    }
    r.key(Key::Flt1);
    r.key(Key::Ok);
    ok(r.toast() == "NOTHING TO PICK HERE", "on the sound itself there is nothing to pick: " + r.toast());
    r.marked(Key::Add);
    ok(r.ui->mode() == Mode::Save, "the dot held and three bars on a sound page saves the sound");
    r.key(Key::Lane);
    r.home();
    r.marked(Key::Add);
    ok(has(r.toast(), "NOTHING TO KEEP"), "on HOME nothing is marked: " + r.toast());
    r.step();
    const bool was = stepOn(r.lane(3).st[r.ui->cursor()].c);
    r.shiftKey(Key::Ok);
    ok(stepOn(r.lane(3).st[r.ui->cursor()].c) == was, "on STEP it changes no step");

    const auto ground = [&](int lane) {
        r.ui->keyDown(Key::Lane);
        r.ui->layerDown(lane);
        r.ui->layerUp(lane);
        r.ui->keyUp(Key::Lane);
    };
    r.mix();
    r.key(Key::Play);
    ground(4);
    ok(r.tp.nextPat == 4 && r.ui->mode() == Mode::Mixer && r.pj->rowLen == 0,
       "playing, L + lane 5 goes to Ground 5 next, from MIX, and writes no song");
    ground(r.tp.pat);
    ok(r.tp.nextPat == -1, "... the Ground playing: it stays");
    r.key(Key::Stop);
    r.key(Key::Play);
    r.tp.songPlaying = 1;
    ground(4);
    ok(r.tp.nextPat == -1 && r.toast() == "STOP FIRST", "the song playing: it says stop first");
    r.tp.songPlaying = 0;
    r.key(Key::Stop);
}

static void testMixHold() {
    Rig r;
    r.mix();
    const auto level = [&](int l) { return (int)r.pj->sounds[l].colour[engines::colour::LEVEL]; };
    r.pj->sounds[1].colour[engines::colour::LEVEL] = -100;
    r.pj->sounds[4].colour[engines::colour::LEVEL] = -200;
    r.ui->settle();
    const int other = level(2), master = r.pj->master;
    r.ui->layerDown(1);
    r.ui->layerDown(4);
    const auto knob = [&] {
        UiFrameState f;
        r.ui->settle();
        r.ui->frame(f);
        return std::string(f.cells[7].label.c_str());
    };
    ok(has(knob(), " +1"), "the knob says one more lane turns with it: " + knob());
    r.turn(7, -4);
    ok(level(1) == -120 && level(4) == -220 && level(2) == other,
       "two keys held: both levels move by the same, no other");
    for (const auto& [knob, colour] :
         {std::pair{2, engines::colour::LOW}, {3, engines::colour::HIGH}, {4, engines::colour::COMP}}) {
        r.sv.now += 1000;
        const std::vector<int16_t> was(r.pj->sounds[1].colour, r.pj->sounds[1].colour + cap::kColourParams);
        r.turn(knob, 3);
        int moved = 0;
        for (int i = 0; i < cap::kColourParams; ++i) moved += r.pj->sounds[1].colour[i] != was[i];
        ok(moved == 1 && r.pj->sounds[1].colour[colour] > 0 &&
               r.pj->sounds[1].colour[colour] == r.pj->sounds[4].colour[colour] && !r.pj->sounds[2].colour[colour],
           "and their tone and COMP too, and nothing else");
        for (const int l : {1, 4}) r.pj->sounds[l].colour[colour] = 0;
        r.ui->settle();
    }
    r.sv.now += 400;
    const auto corner = [&](int l) { return (int)r.pj->sounds[l].colour[engines::colour::HIGH_FREQ]; };
    const int c1 = corner(1), c2 = corner(2), c4 = corner(4);
    r.farTurn(3, -2);
    ok(corner(1) != c1 && corner(4) != c4 && corner(2) == c2 && r.pj->master == master,
       "the knobs behind turn them together too, and never the whole mix");
    r.sv.now += 400;
    r.ui->layerUp(1);
    r.turn(7, -1);
    ok(level(1) == -120 && level(4) == -225, "one key let go: its lane stays");
    r.ui->layerUp(4);
    r.key(Key::SongK);
    r.key(Key::SongK);
    r.key(Key::SongK);
    ok(level(1) == -100 && level(4) == -200, "UNDO: the held turn goes back on both lanes at once");
    r.ui->layerDown(1);
    r.ui->layerDown(4);
    r.home();
    r.mix();
    ok(!has(knob(), " +"), "leaving MIX lets the lanes go");
}

static void testPartClosesLock() {
    Rig r;
    r.home();
    r.tap(0);
    r.house(0);
    r.lockStep(2, Key::Flt1);
    ok(r.ui->lockOpen() && r.ui->lockLane() == 0, "step 3 held and EXCITE: its lock on lane 1");
    r.key(Key::Down);
    ok(r.ui->part() == r.lane(r.ui->sel()).part && r.ui->sel() == 1, "DOWN selects the next lane, and its sound");
    ok(!r.ui->lockOpen(), "another lane closes the lock");
    r.soundKey(Key::Flt1);
    const int before = r.lane(0).st[2].nLocks;
    r.turn(0, 3);
    ok(r.lane(0).st[2].nLocks == before, "a turn after it writes no lock into the old lane's step");
    ok(!r.cell(0).lock, "the cell is the part's own value, not a lock");
}

// Kicks accent and never roll; the stress scene keeps every lane rolling, its worst case.
static void testKickHoldsTheFloor() {
    static Project pj;
    makeDefaultProject(pj);
    ok(pj.grounds[0].lanes[7].energy == ER_ACCENT && pj.grounds[0].lanes[8].energy == ER_BOTH,
       "the boot kit's kick accents, its snare rolls too");
    ok(makeDemo(pj), "every engine preset the demo set names exists");
    ok(pj.grounds[0].lanes[0].energy == ER_ACCENT && pj.grounds[3].lanes[0].energy == ER_ACCENT,
       "the demo set's kick accents on every Ground");
    ok(pj.grounds[0].lanes[1].energy == ER_BOTH, "the demo set's clap rolls");
    makeStressProject(pj);
    bool all = true;
    for (const LaneHead& h : pj.grounds[0].lanes) all = all && h.energy == ER_BOTH;
    ok(all, "the stress scene rolls every lane");
}

static void testPasteHoldsAudio() {
    Rig r;
    r.home();
    r.key(Key::Copy);
    r.ui->keyDown(Key::Shift);
    r.ui->layerDown(1);
    r.ui->layerUp(1);
    r.ui->keyUp(Key::Shift);
    int h = r.sv.holds;
    r.key(Key::Paste);
    ok(r.sv.holds == h + 1 && r.sv.held == 0, "a pasted lane is copied under the audio hold, and let go");
    h = r.sv.holds;
    r.key(Key::SongK);
    ok(r.sv.holds == h + 1 && r.sv.held == 0, "its undo restores the lane under the hold");
    r.shiftKey(Key::Copy);
    r.key(Key::Right);
    r.key(Key::Right);
    h = r.sv.holds;
    r.shiftKey(Key::Paste);
    ok(r.sv.holds == h + 1 && r.sv.held == 0, "a pasted pattern is copied under the audio hold");
    h = r.sv.holds;
    r.key(Key::SongK);
    ok(r.sv.holds == h + 2 && r.sv.held == 0,
       "its undo goes back to the Ground before, and empties the one it left in a hold of its own");
    {
        const AudioHold a(r.sv);
        {
            const AudioHold b(r.sv);
            ok(r.sv.held == 2, "a hold inside a hold");
        }
        ok(r.sv.held == 1, "the inner release leaves the outer hold on");
    }
    ok(r.sv.held == 0, "the outer release lets go");
}

static void testBrowseEngines() {
    Rig r;
    r.home();
    r.tap(0);
    Sound& so = r.pj->sounds[0];
    const Sound before = so;
    ok(before.engine == core::unit::Prism, "lane 1 starts as a PRISM");
    r.key(Key::PartK);
    ok(r.ui->mode() == Mode::Browse && r.label(0) == "ENGINE" && r.val(0) == "ALL" && r.label(1) == "ROLE",
       "BROWSE opens on every engine: " + r.val(0) + " " + std::to_string(r.ui->browseCount()));
    while (r.ui->browseCat() > 0) r.turn(1, -1);
    ok(r.val(1) == "ALL" && r.ui->browseCount() == presetCount(), "ENGINE ALL, ROLE ALL: every preset");
    {   // by ear, whatever the list's order
        ok(r.label(6) == "BRIGHT" && r.label(7) == "LENGTH", "the last two knobs: " + r.label(6) + ", " + r.label(7));
        r.turn(6, -200);
        const int dark = r.ui->browseItem(r.ui->browseIdx());
        int steps = 0;
        for (int was = -1; was != r.ui->browseIdx() && steps < 200; ++steps) {
            was = r.ui->browseIdx();
            r.turn(6, 1);
        }
        const int bright = r.ui->browseItem(r.ui->browseIdx());
        ok(steps > 3 && presetBright(bright) > presetBright(dark),
           std::to_string(steps - 1) + " clicks from " + presetName(dark) + " to " + presetName(bright));
        const size_t heard = r.sv.previews.size();
        r.turn(7, r.ui->browseIdx() ? -1 : 1);
        r.sv.now += 1000;
        r.ui->tick();
        ok(r.sv.previews.size() == heard + 1 && r.sv.previews.back().preset == r.ui->browseItem(r.ui->browseIdx()),
           "stop, and the lane plays it");
        ok(memcmp(&before, &so, sizeof so) == 0, "nothing is changed before OK");
        r.turn(0, -1);
        ok(r.label(6) != "BRIGHT", "YOURS has no such knobs");
        r.turn(0, 1);
    }
    while (r.val(0) != "DRUM") r.turn(0, 1);
    ok(r.ui->browseCount() == 4, "ENGINE DRUM: its four");
    r.turn(1, 1);
    ok(r.val(1) == "KICK" && r.ui->browseCount() == 1 && r.ui->browseItem(0) == kPresetBuiltinFirst,
       "ROLE KICK: the one kick");
    r.key(Key::Ok);
    bool values = true;
    for (int i = 0; i < engines::drum::kDesc.nParams; ++i)
        values = values && so.params[i] == engines::drum::kPresets[0].v[i];
    ok(so.engine == core::unit::Drum && so.preset == kPresetBuiltinFirst && values &&
           so.colour[engines::colour::LEVEL] == before.colour[engines::colour::LEVEL] && has(r.toast(), "KICK > LANE"),
       "OK: the lane is a DRUM playing KICK, its LEVEL kept: " + r.toast());
    r.key(Key::SongK);
    ok(so.engine == core::unit::Prism && memcmp(so.params, before.params, sizeof(so.params)) == 0 &&
           so.preset == before.preset,
       "one undo: the PRISM sound as it was");
    r.key(Key::PartK);
    r.key(Key::PartK);
    ok(r.val(0) == "ALL", "and BROWSE opens on every engine again");
    r.key(Key::PartK);
}

static void testRootFollowsKey() {
    Rig r;
    r.house(1);
    int li = 0;
    while (li < kLanes && r.pj->sounds[li].engine == core::unit::Sampler) ++li;
    r.ui->keyDown(Key::Shift);
    r.tap(li);
    r.ui->keyUp(Key::Shift);
    LaneHead& h = r.pj->grounds[r.tp.pat].lanes[li];
    r.pj->key = 9;
    h.root = 52;   // E3: the lane's key note is the A under it
    h.pitch = (uint8_t)Follow::Free;
    ok(r.val(1) == "E3", "a FREE lane: ROOT is its note: " + r.val(1));
    r.turn(1, 1);
    ok(h.root == 53, "and a click is a semitone");
    h.root = 52;
    for (const Follow f : {Follow::Key, Follow::Chord}) {
        h.pitch = (uint8_t)f;
        ok(r.val(1) == "A2", "a lane that follows: the note it counts from: " + r.val(1));
        r.turn(1, 1);
        ok(h.root == 64 && r.val(1) == "A3", "a click is an octave: " + r.val(1));
        r.turn(1, -1);
        ok(h.root == 52, "and back");
    }
    r.turn(4, 40);
    ok(h.root <= lim::kRoot.hi && h.root % 12 == 52 % 12,
       "at its end it keeps the note it has for FREE: " + std::to_string(h.root));
}

// Whatever ROOT the last sound left and whatever octave its own TUNE is in
static void testSoundLandsInItsRegister() {
    Rig r;
    r.home();
    const auto load = [&](int row) {   // as BROWSE does it: the row, then the three bars
        if (r.ui->mode() != Mode::Browse) r.key(Key::PartK);
        while (r.ui->browseCat() > 0) r.turn(1, -1);
        while (r.val(0) != "ALL") r.turn(0, -1);
        int to = 0;
        while (r.ui->browseItem(to) != kPresetBuiltinFirst + row) ++to;
        while (r.ui->browseIdx() != to) r.key(r.ui->browseIdx() < to ? Key::Right : Key::Left);
        r.key(Key::Ok);
    };
    const auto heard = [&](int lane, int ground) {
        return r.pj->grounds[ground].lanes[lane].root +
            tunedBy(r.pj->sounds[lane].engine, r.pj->sounds[lane].params, engines::paramsOf);
    };
    constexpr int kLane = 5, kFmBass = 10, kFmPluck = 11, kStringBass = 19, kStringPluck = 18;
    r.tap(kLane);
    LaneHead& h = r.pj->grounds[0].lanes[kLane];
    const int root = h.root, gate = h.gate;
    ok(root > 70, "lane 6 of a new song has a high ROOT: " + std::to_string(root));
    load(kFmBass);
    ok(!strcmp(presetName(r.pj->sounds[kLane].preset), "BASS") &&
           heard(kLane, 0) == roleDesc((uint8_t)Role::Bass).home && heard(kLane, 9) == heard(kLane, 0),
       "a bass loaded there sounds where a bass plays, in every Ground: " + std::to_string(heard(kLane, 0)));
    ok(h.gate == roleDesc((uint8_t)Role::Bass).gate, "a note typed there now lasts as a bass note does");
    r.key(Key::SongK);
    ok(h.root == root && h.gate == gate && r.pj->grounds[9].lanes[kLane].root != 0, "one undo: ROOT as it was");
    load(kFmBass);
    h.root = (uint8_t)(h.root + 5);
    const int mine = heard(kLane, 0);
    load(kStringBass);
    const Sound& so = r.pj->sounds[kLane];
    ok(so.engine == core::unit::String && heard(kLane, 0) == mine,
       "another bass: the ROOT a hand chose stays, as heard: " + std::to_string(heard(kLane, 0)));
    for (const int row : {kStringBass, kStringPluck}) {
        load(row);
        int n = 0, tune = -1;
        const core::ParamDef* d = engines::paramsOf(so.engine, &n);
        for (int i = 0; i < n; ++i)
            if (!strcmp(d[i].name, "TUNE")) tune = so.params[i];
        ok(tune >= 0 && tune % kTuneOctave == 0,
           std::string(presetName(so.preset)) +
               ": its TUNE is on a C, so the lane's notes are in key: " + std::to_string(tune));
    }
    ok(heard(kLane, 0) == roleDesc((uint8_t)Role::Lead).home,
       "a lead over it goes up to where a lead plays: " + std::to_string(heard(kLane, 0)));
    h.pitch = (uint8_t)Follow::Free;
    const int free = h.root;
    load(kFmBass);
    ok(h.root == free, "a lane a hand has set FREE keeps its ROOT");
    load(kFmPluck);
}

// The lane takes a pattern once the hand rests; one visit is one UNDO, and turning back gives the lane back whole.
static void testSourceChoice() {
    const auto same = [](const LaneHead& a, const LaneHead& b) { return !memcmp(&a, &b, sizeof a); };
    {
        Rig r;
        r.home();
        Ground& g = r.pj->grounds[r.tp.pat];
        LaneHead& h = g.lanes[0];
        setSource(h, SRC_STEPS);
        h.len = 48;
        setStepOn(stepAt(g, 0, 40), true);
        const LaneHead own = h;
        r.key(Key::Sub);
        int seen = 0;
        for (const int d : {1, 1, 1, -1}) {
            r.ui->turn(0, d);
            r.sv.now += 20;
            r.ui->tick();
            seen += heardFrom(h) != SRC_STEPS;
        }
        ok(seen == 0 && same(h, own),
           "quick clicks through EUCLID and PHRASE to FOLLOW LANE, and one back: the lane plays its steps all the way");
        ok(r.val(0) == "PHRASE" && r.cell(0).pend, "the knob is ahead of the lane, and marked so: " + r.val(0));
        r.rests();
        ok(heardFrom(h) == SRC_PHRASE && phraseAt(*r.pj, h.phrase) && !r.cell(0).pend,
           "the hand rests: the lane takes the phrase");
        ok(h.len != own.len, "(this phrase is another length: " + std::to_string(h.len) + ")");
        for (int k = 0; k < 5; ++k) r.ui->turn(0, -1);
        r.rests();
        ok(same(h, own) && stepOn(stepAt(g, 0, 40)),
           "back on STEPS in the same visit: the lane as it was, 48 steps long, its far step there");
        r.toPhrase();
        ok(heardFrom(h) == SRC_PHRASE, "and the phrase again");
        r.key(Key::SongK);
        ok(same(h, own), "one UNDO for the whole visit");
    }
    {   // seconds apart: still one UNDO
        Rig r;
        r.home();
        LaneHead& h = r.pj->grounds[r.tp.pat].lanes[0];
        setSource(h, SRC_STEPS);
        const LaneHead own = h;
        r.key(Key::Sub);
        r.toPhrase();
        int pick = -1;
        for (int k = 0; k < 8; ++k)
            if (r.label(k) == "PHRASE") pick = k;
        ok(pick > 0, "PHRASE has its knob");
        const uint16_t first = h.phrase;
        r.sv.now += 3000;
        r.ui->tick();
        r.ui->turn(pick, 1);
        r.sv.now += 3000;
        r.ui->tick();
        r.ui->turn(pick, 1);
        ok(heardFrom(h) == SRC_PHRASE && h.phrase != first, "another phrase, tried at leisure");
        r.key(Key::SongK);
        ok(same(h, own),
           "one UNDO gives back the lane from before the knob was touched: source " + std::to_string(h.under));
        r.turn(0, 1);
        ok(heardFrom(h) == SRC_EUCLID, "after UNDO the knob starts a new choice from where the lane is");
    }
    {
        Rig r;
        r.home();
        Ground& g = r.pj->grounds[r.tp.pat];
        LaneHead& h = g.lanes[0];
        setSource(h, SRC_STEPS);
        r.ui->undoing().start();
        const LaneHead own = h;
        r.key(Key::Sub);
        r.turn(0, 1);
        ok(heardFrom(h) == SRC_EUCLID, "one click, and the hand rests: EUCLID");
        r.sv.now += 3000;
        r.ui->tick();
        r.turn(0, -1);
        ok(same(h, own), "one click back");
        r.key(Key::SongK);
        ok(same(h, own),
           "UNDO after a visit that ended where it began leaves the lane there: source " + std::to_string(h.under));
        r.key(Key::Lane);
        r.key(Key::Sub);
        r.toPhrase();
        r.sv.now += 3000;
        r.ui->tick();
        r.ui->turn(1, 1);
        r.sv.now += 3000;
        r.ui->tick();
        r.key(Key::SongK);
        ok(same(h, own), "one click to PHRASE, then KIND: one UNDO takes both: source " + std::to_string(h.under));
        r.key(Key::Lane);
        r.key(Key::Sub);
        r.turn(0, 1);
        r.turn(0, -1);
        h.len = 32;
        r.ui->tick();
        r.turn(0, 1);
        r.turn(0, -1);
        ok(heardFrom(h) == SRC_STEPS && h.len == 32,
           "what the choice kept of a lane that was written since is let go: LENGTH " + std::to_string(h.len));
        h = own;
        r.ui->tick();
        r.ui->turn(0, 1);
        LaneHead other = own;
        other.root = (uint8_t)(own.root + 5);
        h = other;
        r.rests();
        ok(same(h, other), "a click made for a lane that is gone lands nowhere: source " + std::to_string(h.under));
        h = own;
        r.ui->tick();
        const int hits = h.euK;
        for (int k = 0; k < 2; ++k) r.ui->turn(0, 1);
        r.ui->turn(1, 1);
        ok(heardFrom(h) == SRC_PHRASE && h.euK == hits,
           "PATTERN to PHRASE and the next knob at once: PHRASE's KIND, not the HITS that stood there: source " +
               std::to_string(h.under));
        const uint16_t named = h.phrase;
        r.turn(0, -5);
        r.key(Key::Lane);
        h.phrase = named;
        r.key(Key::Sub);
        ok(heardFrom(h) == SRC_STEPS && phraseAt(*r.pj, h.phrase), "(on STEPS, a phrase still named)");
        r.key(Key::Play);
        r.run(40);
        r.toPhrase();
        ok(heardFrom(h) == SRC_PHRASE && r.ui->waitsForBar(0),
           "a phrase the lane had before waits for its bar line too");
    }
    {
        Rig r;
        r.home();
        LaneHead& h = r.pj->grounds[r.tp.pat].lanes[0];
        setSource(h, SRC_STEPS);
        r.key(Key::Play);
        r.run(40);
        r.key(Key::Sub);
        r.toPhrase();
        ok(heardFrom(h) == SRC_PHRASE && r.ui->waitsForBar(0),
           "a phrase taken while the song plays waits for the bar line");
        r.laneOn(1);
        setSource(r.pj->grounds[r.tp.pat].lanes[1], SRC_STEPS);
        r.ui->tick();
        r.toPhrase();
        r.laneOn(0);
        ok(r.ui->waitsForBar(0) && r.ui->waitsForBar(1), "another lane takes one before the bar: both wait");
        r.key(Key::Add);
        ok(has(r.toast(), "NOT HEARD YET") && heardFrom(h) == SRC_PHRASE,
           "PRINT before it: nothing printed, and a word why: " + r.toast());
        for (int b = 0; b < 4000 && r.ui->waitsForBar(0); ++b) {
            r.run(8);
            r.sv.now += 6;
            r.ui->tick();
        }
        ok(!r.ui->waitsForBar(0), "the bar comes");
        r.key(Key::Add);
        ok(has(r.toast(), "PRINTED") && heardFrom(h) == SRC_STEPS, "then PRINT prints it: " + r.toast());
    }
}

// A phrase plays at its own length and leaves the lane's.
static void testPhraseKeepsLane() {
    for (int saved = 0; saved < 2; ++saved) {
        const std::string n = saved ? "saved and loaded on the phrase: " : "the page left on the phrase: ";
        Rig r;
        r.home();
        Ground& g = r.pj->grounds[r.tp.pat];
        LaneHead& h = g.lanes[0];
        setSource(h, SRC_STEPS);
        h.len = 64;
        h.euK = 40;
        h.euR = 33;
        for (int i = 0; i < 64; i += 7) setStepOn(stepAt(g, 0, i), true);
        const auto on = [&] {
            uint64_t m = 0;
            for (int i = 0; i < h.len; ++i) m |= (uint64_t)stepOn(stepAt(g, 0, i)) << i;
            return m;
        };
        const uint64_t beat = on();
        const auto away = [&] {
            r.key(Key::Lane);
            r.sv.now += 3000;
            r.ui->tick();
            if (saved) {
                MemSink sink;
                ok(writeProject(*r.pj, sink), n + "written");
                Project* scratch = new Project;
                MemSource src(sink.bytes);
                ok(readProject(src, *scratch, *r.pj), n + "read");
                delete scratch;
                r.ui->tick();
            }
            r.key(Key::Sub);
        };
        r.key(Key::Sub);
        r.toPhrase();
        const Phrase* p = phraseAt(*r.pj, h.phrase);
        ok(heardFrom(h) == SRC_PHRASE && p && h.len == p->len && h.len != 64, n + "the phrase plays at its own length");
        const int len = h.len;
        away();
        r.turn(0, -5);
        ok(heardFrom(h) == SRC_STEPS && h.len == 64 && on() == beat,
           n + "back on STEPS, 64 long with every step: " + std::to_string(h.len));
        ok(h.euK == 40 && h.euR == 33, n + "and its HITS and ROTATE");
        away();
        r.toPhrase();
        ok(heardFrom(h) == SRC_PHRASE && h.len == len, n + "the phrase again, at its length: " + std::to_string(h.len));
        away();
        r.turn(0, -1);
        ok(heardFrom(h) == SRC_EUCLID && h.len == 64 && h.euK == 40 && h.euR == 33,
           n + "EUCLID, on the lane's own length");
    }
    {
        Rig r;
        r.home();
        Ground& g = r.pj->grounds[r.tp.pat];
        LaneHead& h = g.lanes[0];
        setSource(h, SRC_STEPS);
        h.len = 48;
        setStepOn(stepAt(g, 0, 0), true);
        setStepOn(stepAt(g, 0, 40), true);
        r.key(Key::Sub);
        r.marked(Key::Add);
        const Phrase* p = phraseAt(*r.pj, h.phrase);
        ok(p && p->id >= kOwnPhraseId0 && heardFrom(h) == SRC_STEPS && h.len == 48,
           "KEEP PHRASE leaves the lane on its steps, 48 long: " + r.toast());
        const int kept = p ? p->len : 0;
        h.len = 64;
        r.key(Key::Lane);
        r.key(Key::Sub);
        r.toPhrase();
        ok(heardFrom(h) == SRC_PHRASE && h.len == kept,
           "PATTERN to the phrase kept: its length, " + std::to_string(h.len));
        r.key(Key::Lane);
        r.key(Key::Sub);
        r.turn(0, -5);
        ok(heardFrom(h) == SRC_STEPS && h.len == 64, "and the lane's own again: " + std::to_string(h.len));
    }
}

// One choice is one UNDO, named for the most of what it takes back; one that ends where it began is none.
static void testSourceUndoName() {
    Rig r;
    r.home();
    r.key(Key::Sub);
    const LaneHead& h = r.pj->grounds[r.tp.pat].lanes[0];
    const uint8_t was = heardFrom(h);
    r.turn(1, 1);
    r.ui->undoing().finish();
    const int before = r.ui->undoing().undos();
    while (r.val(0) != "PHRASE") r.turn(0, 1);
    r.sv.now += 2500;
    r.ui->tick();
    r.turn(1, 1);
    r.sv.now += 2500;
    r.ui->tick();
    r.turn(2, 1);
    r.key(Key::SongK);
    ok(heardFrom(h) == was && has(r.toast(), "PATTERN"),
       "PHRASE, then KIND and PHRASE after a rest: one UNDO takes the source back and says so: " + r.toast());
    while (r.val(0) != "PHRASE") r.turn(0, 1);
    r.key(Key::Lane);
    r.rests();
    r.key(Key::Sub);
    r.turn(1, 1);
    r.key(Key::SongK);
    ok(heardFrom(h) == SRC_PHRASE && has(r.toast(), "KIND"), "KIND by itself is KIND: " + r.toast());
    r.key(Key::SongK);
    ok(heardFrom(h) == was && r.ui->undoing().undos() == before, "(and back)");
    // PHRASE is left out: a phrase new to the song stays in it, and that is a step
    const LaneHead head = h;
    for (int far = 1; far < 2; ++far) {
        r.turn(0, -far);
        const bool moved = heardFrom(h) != was;
        r.turn(0, far);
        r.key(Key::Lane);
        r.rests();
        r.key(Key::Sub);
        ok(moved && !memcmp(&h, &head, sizeof head) && r.ui->undoing().undos() == before,
           "PATTERN " + std::to_string(far) + " back and on again leaves nothing to undo");
    }
}

// As ROTATE and RATE play it, in one undo; a chord phrase prints chord locks.
static void testPhrasePrint() {
    Rig r;
    r.home();
    r.key(Key::Sub);
    ok(r.ui->mode() == Mode::Step && r.label(0) == "PATTERN", "the ring between two dots opens STEPS");
    while (r.val(0) != "PHRASE") r.turn(0, 1);
    Ground& g = r.pj->grounds[r.tp.pat];
    LaneHead& h = g.lanes[0];
    const Phrase* ph = phraseAt(*r.pj, h.phrase);
    ok(heardFrom(h) == SRC_PHRASE && ph, "PATTERN turned to PHRASE: the lane plays the bank's first");
    h.rotate = 1;
    const Phrase kept = *ph;
    r.key(Key::Add);
    ok(has(r.toast(), "PHRASE PRINTED") && heardFrom(h) == SRC_STEPS,
       "PRINT on a phrase lane prints the phrase: " + r.toast());
    int wrong = 0;
    for (int i = 0; i < h.len; ++i) {
        const StepCore &want = kept.steps[(1 + i) % kept.len], &got = stepAt(g, 0, i);
        wrong += stepOn(want) != stepOn(got) ||
            (stepOn(want) &&
             (phraseNotch(want) != stepNotch(*r.pj, g, 0, got) || want.vel != got.vel || want.gate != got.gate));
    }
    ok(wrong == 0 && h.len == kept.len, "its steps are the phrase's from ROTATE: " + std::to_string(wrong) + " differ");
    r.key(Key::SongK);
    ok(heardFrom(h) == SRC_PHRASE, "one undo: the lane plays its phrase again");
    int chordAt = -1;
    const PhraseBank& bank = r.ui->phrases();
    for (int i = 0; i < bank.count() && chordAt < 0; ++i)
        if (bank.at(i).kind == (uint8_t)Role::Chord) chordAt = i;
    ok(chordAt >= 0 && r.ui->takePhrase(0, bank.at(chordAt)), "a chord phrase taken");
    h.rotate = 0;
    r.key(Key::Add);
    int on = 0, chords = 0;
    for (int i = 0; i < h.len; ++i)
        if (stepOn(stepAt(g, 0, i))) {
            ++on;
            chords += r.ui->stepEx(0, i).chord != 0;
        }
    ok(on > 0 && chords == on,
       "a printed chord phrase: every hit holds a chord (" + std::to_string(chords) + " of " + std::to_string(on) +
           ")");
}

// What TEMP would bring home was the old sound's.
static void testTempNewSound() {
    for (const bool preset : {false, true}) {
        Rig r;
        r.tap(0);
        Sound& so = r.pj->sounds[0];
        const Sound other = r.pj->sounds[1];
        r.ui->keyDown(Key::StepK);
        for (int i = 0; i < 9; ++i) r.turn(7, -3);
        ok(tempAway(r.tp.temp), "(TEMP has moved the sound)");
        const uint8_t voided = r.tp.temp.voided;
        if (preset) {
            r.key(Key::PartK);
            r.turn(0, 1);
            r.key(Key::Ok);
        } else {
            static_cast<Panel&>(*r.ui).switchEngine(0, core::unit::Sampler);
        }
        ok(r.tp.temp.voided != voided, "the new sound lets TEMP's tweak go");
        const Sound loaded = so;
        r.ui->keyUp(Key::StepK);
        r.ui->settle();
        ok(!r.ui->tempHeld() && !memcmp(&so, &loaded, sizeof so),
           preset ? "TEMP let go: the preset is as it was loaded" : "TEMP let go: the new instrument is as it started");
        ok(!memcmp(&r.pj->sounds[1], &other, sizeof other), "and no other lane has anything of it");
    }
}

// A mover not in use is OFF again, one in use at its own DEPTH; what the hand set up stays.
static void testTempMover() {
    for (const bool playing : {false, true}) {
        const std::string how = playing ? " (playing)" : " (stopped)";
        Rig r;
        r.tap(0);
        Mover* const m = r.pj->sounds[0].movers;
        for (int i = 0; i < cap::kMovers; ++i) m[i] = Mover{};
        m[1] = moverOn(moverWave(audio::Wave::Sine), MTGT_LEVEL, 200);
        r.key(Key::Amp);
        r.run(40);
        if (playing) {
            r.key(Key::Play);
            r.run(40);
        }
        const auto knob = [&](const char* name) {
            for (int i = 0; i < 8; ++i)
                if (has(r.label(i), name)) return i;
            ok(false, std::string("a knob for ") + name);
            return 0;
        };
        const auto home = [&] {
            r.ui->keyUp(Key::StepK);
            r.run(6000);
            r.ui->tick();
        };
        const int idle = knob("FILTER"), used = knob("LEVEL");
        const Mover was = m[1];

        r.ui->keyDown(Key::StepK);
        for (int i = 0; i < 5; ++i) {
            r.turn(idle, 3);
            r.turn(used, 2);
        }
        ok(m[0].source != MSRC_OFF && m[0].depth > 0 && m[1].depth > was.depth, "TEMP held: both move" + how);
        home();
        const Mover off{};
        ok(!memcmp(&m[0], &off, sizeof off),
           "let go: the one not in use is OFF again, not at " + std::to_string(m[0].depth) + how);
        ok(!memcmp(&m[1], &was, sizeof was), "and the one in use is at its own DEPTH" + how);

        r.ui->keyDown(Key::StepK);
        r.turn(idle, 3);
        r.ui->keyDown(Key::Add);
        r.ui->keyUp(Key::Add);
        const int16_t kept = m[0].depth;
        home();
        ok(m[0].source != MSRC_OFF && kept && m[0].depth == kept, "TEMP + the dot keeps it" + how);

        m[0] = Mover{};
        r.ui->keyDown(Key::StepK);
        r.turn(idle, 3);
        r.key(Key::Right);
        r.turn(knob("RATE"), 2);
        const int16_t rate = m[0].rate;
        home();
        ok(m[0].source != MSRC_OFF && m[0].rate == rate && !m[0].depth,
           "a RATE chosen by hand stays, its DEPTH goes home" + how);
    }
}

// Three bars keeps what TEMP holds as a card of the project's own.
static void testMint() {
    Rig r;
    for (int i = 0; i < cap::kHandSlots; ++i) r.pj->hand[i] = 0;
    r.home();
    r.key(Key::Glob);
    r.ui->keyDown(Key::StepK);
    r.key(Key::Ok);
    ok(has(r.toast(), "TEMP HOLDS NOTHING") && !r.pj->minted[0].id && !r.pj->mints,
       "TEMP held with nothing turned: nothing is minted, and the panel says so (" + r.toast() + ")");
    r.ui->keyUp(Key::StepK);
    r.ui->settle();
    r.home();
    const int16_t filter = r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER];
    r.ui->keyDown(Key::StepK);
    for (int i = 0; i < 9; ++i) r.turn(5, -3);
    const int16_t held = r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER];
    ok(held < filter, "TEMP holds FILTER down");
    r.key(Key::Glob);
    ok(r.ui->onTable(), "DECK's key opens TABLE with TEMP still held");
    r.key(Key::Right);
    r.key(Key::Ok);
    const uint16_t id = r.pj->minted[0].id;
    const std::string name = r.pj->minted[0].name;
    ok(isMinted(id) && r.pj->hand[1] == id && has(r.toast(), ("CARD MADE: " + name).c_str()) && r.val(4) == name,
       "TEMP held + the three bars mints it into the picked slot: " + r.toast());
    ok(r.pj->minted[0].nFx == 1 && r.pj->minted[0].fx[0].by == held - filter &&
           r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER] == held,
       "the card holds how far FILTER was from home; TEMP still holds it");
    {
        Str<96> says;
        mintSays(r.pj->minted[0], says);
        ok(std::string(says.c_str()) == (held > filter ? "FILTER UP" : "FILTER DOWN"),
           std::string("its page says what it changes (LS): ") + says.c_str());
        MintedCard two = r.pj->minted[0];
        two.nFx = 3;
        two.fx[1] = two.fx[0];
        two.fx[2] = MintFx{(uint8_t)CardDo::Rest, (uint8_t)CardTarget::None, 0, 0, -1, 0};
        Str<96> more;
        mintSays(two, more);
        ok(std::string(more.c_str()) == std::string(says.c_str()) + ", ENERGY DOWN",
           std::string("a knob kept twice is said once: ") + more.c_str());
    }
    r.ui->keyUp(Key::StepK);
    r.ui->settle();
    ok(r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER] == filter && r.pj->hand[1] == id,
       "TEMP let go: FILTER is home, the card stays");
    r.key(Key::Ok);
    ok(r.tp.cards.idAt((CardSlot)r.pj->minted[0].slot) == id &&
           r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER] == held && has(r.toast(), name.c_str()),
       "played, it does the gesture again: " + r.toast());
    r.marked(Key::Clear);
    ok(!r.pj->hand[1] && !r.tp.cards.any() && r.pj->minted[0].id == id &&
           r.pj->sounds[r.ui->sel()].colour[engines::colour::FILTER] == filter,
       "the small ring: out of the hand and lifted, still the project's");
    r.turn(4, -1);
    ok(r.pj->hand[1] == id, "it waits in the list after the deck's cards: one click back from empty");
    rowSlotInsert(*r.pj, 0, 0);
    rowSlotInsert(*r.pj, 1, 0);
    rowEventAdd(*r.pj, 1, 4, core::Landing{core::LandKind::CardLand, core::LandGrid::Step, 0, 0, id});
    r.marked(Key::Clear);
    r.marked(Key::Clear);
    ok(r.pj->minted[0].id == id && has(r.toast(), "THE SONG PLAYS IT"),
       "a card the song plays is not thrown away, and the panel says why (L6): " + r.toast());
    rowSlotRemove(*r.pj, 1);
    rowSlotRemove(*r.pj, 0);
    r.marked(Key::Clear);
    ok(!r.pj->minted[0].id && !r.pj->hand[1] && has(r.toast(), (name + " GONE").c_str()),
       "the small ring twice throws it away: " + r.toast());
    r.marked(Key::Clear);
    ok(has(r.toast(), "NOTHING TO CLEAR") && !r.pj->minted[0].id,
       "a third press has nothing left to do and says so: " + r.toast());
    r.key(Key::SongK);
    ok(r.pj->minted[0].id == id && has(r.toast(), "UNDONE"), "UNDO brings it back: " + r.toast());
    r.pj->hand[0] = cardId("D01");
    r.key(Key::Left);
    r.marked(Key::Clear);
    r.marked(Key::Clear);
    ok(r.pj->minted[0].id == id && !r.pj->hand[0], "the second press does nothing for a deck card");
    for (int i = 0; i < cap::kHandSlots; ++i) r.pj->hand[i] = (uint16_t)(13 + i);
    r.home();
    r.ui->keyDown(Key::StepK);
    for (int i = 0; i < 9; ++i) r.turn(5, -3);
    r.key(Key::Glob);
    r.key(Key::Ok);
    ok(r.pj->minted[1].id && r.pj->mints == 2 && r.pj->hand[0] == 13 && has(r.toast(), "CARD MADE"),
       "a full hand: minted all the same (" + r.toast() + ")");
    for (int k = 0; k < cap::kMintedCards; ++k) r.key(Key::Ok);
    ok(r.pj->mints == cap::kMintedCards && has(r.toast(), "8 OWN CARDS: FULL"), "the ninth is refused: " + r.toast());
    r.ui->keyUp(Key::StepK);
    r.ui->settle();
}

// A copied card outlives a load; PASTE gives it the song's next number.
static void testMintCopy() {
    Rig r;
    for (int i = 0; i < cap::kHandSlots; ++i) r.pj->hand[i] = 0;
    r.home();
    r.key(Key::Glob);
    r.marked(Key::Paste);
    ok(has(r.toast(), "NO CARD COPIED") && !r.pj->mints, "PASTE with no card held says so: " + r.toast());
    r.pj->hand[0] = cardId("D01");
    r.marked(Key::Copy);
    ok(has(r.toast(), "A FACTORY CARD") && !r.ui->clipboard().hasCard(),
       "a factory card is in every song already, and COPY says so: " + r.toast());
    r.pj->hand[0] = 0;
    r.home();
    r.ui->keyDown(Key::StepK);
    for (int i = 0; i < 9; ++i) r.turn(5, -3);
    r.key(Key::Glob);
    r.key(Key::Ok);
    r.ui->keyUp(Key::StepK);
    r.ui->settle();
    const MintedCard made = r.pj->minted[0];
    const std::string name = made.name;
    ok(made.id && r.pj->hand[0] == made.id, "a card is minted into the first slot");
    r.marked(Key::Copy);
    ok(has(r.toast(), (name + " COPIED").c_str()) && r.ui->clipboard().hasCard(), "COPY holds it: " + r.toast());
    r.key(Key::Right);
    r.marked(Key::Paste);
    const MintedCard& twin = r.pj->minted[1];
    ok(twin.id == made.id + 1 && r.pj->hand[1] == twin.id && twin.nFx == made.nFx &&
           !memcmp(twin.fx, made.fx, sizeof(made.fx)) && twin.slot == made.slot,
       "PASTE in the same song makes a second card with the same moves, in the picked slot");
    ok(std::string(twin.name) != name &&
           std::string(twin.name).substr(0, name.size() - 2) == name.substr(0, name.size() - 2) &&
           has(r.toast(), "CARD MADE"),
       "under the next number: " + std::string(twin.name) + ", " + r.toast());
    r.undoes();
    ok(!r.pj->minted[1].id && !r.pj->hand[1] && r.pj->minted[0].id == made.id,
       "UNDO takes the paste back and leaves the first");
    r.memory();
    r.turn(4, -40);
    r.key(Key::Right);
    r.key(Key::Right);
    ok(r.ui->slot() == kNewRow, "the first new song");
    r.okLoad();
    ok(!r.pj->minted[0].id && !r.pj->mints, "a new song has no cards of its own: " + r.toast());
    r.key(Key::Glob);
    ok(r.ui->onTable(), "TABLE");
    int empty = -1;
    for (int i = cap::kHandSlots - 1; i >= 0; --i)
        if (!r.pj->hand[i]) empty = i;
    r.marked(Key::Paste);
    ok(r.pj->minted[0].id == kMintBase + 1 && r.pj->minted[0].nFx == made.nFx &&
           !memcmp(r.pj->minted[0].fx, made.fx, sizeof(made.fx)) && has(r.toast(), "CARD MADE"),
       "PASTE there makes it that song's first card: " + r.toast());
    bool held = false;
    for (uint16_t h : r.pj->hand) held = held || h == r.pj->minted[0].id;
    ok(held == (empty >= 0), "and it is in the hand when the hand has room");
    for (int k = 0; k < cap::kMintedCards; ++k) r.marked(Key::Paste);
    ok(r.pj->mints == cap::kMintedCards && has(r.toast(), "8 OWN CARDS: FULL"), "the ninth is refused: " + r.toast());
}

// KITS ends in a KEEP AS KIT row named as the song; the small ring twice deletes only a kit you kept, and never reaches
// the lane.
static void testKeepKit() {
    Rig r;
    r.sv.withKits();
    {   // came with the release: not the player's
        Kit k;
        kitOf(*r.pj, "RELEASE", k);
        *r.sv.kitBank.next() = k;
        r.sv.kitBank.add();
    }
    strcpy(r.pj->name, "DUSK");
    r.home();
    const Ground before = r.pj->grounds[r.tp.pat];
    r.key(Key::PartK);
    for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1);
    ok(r.ui->browseKits() && r.ui->browseCount() == kFactoryKitCount + 2,
       "KITS lists the factory's, the card's one, and a last row");
    for (int i = 0; i < 40; ++i) r.key(Key::Right);
    const int last = r.ui->browseIdx();
    ok(last == kFactoryKitCount + 1 && std::string(r.ui->browseKitName(last)) == "DUSK" &&
           r.ui->browse().keepRow(last) && r.label(1) == "CURSOR" && r.label(2) == "CHARACTER",
       "the last row keeps the song as a kit, under the song's name: " + r.label(1) + ", " + r.label(2));
    r.marked(Key::Clear);
    ok(has(r.toast(), "NOTHING TO CLEAR") && !memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)),
       "the small ring there clears nothing: " + r.toast());
    r.pj->sounds[3].colour[engines::colour::PAN] = 222;
    r.key(Key::Ok);
    const KitBank& b = r.sv.kitBank;
    ok(b.count() == 2 && b.own(1) && !b.own(0) && std::string(b.at(1).name) == "DUSK" &&
           b.at(1).sounds[3].colour[engines::colour::PAN] == 222 && has(r.toast(), "DUSK KEPT"),
       "the three bars keeps it: " + r.toast());
    ok(r.ui->browseIdx() == kFactoryKitCount + 1 && r.ui->browse().kitOwn(r.ui->browseIdx()) &&
           r.ui->browseCount() == kFactoryKitCount + 3,
       "and the cursor is on the kit, in the list");
    r.marked(Key::Add);
    ok(r.ui->browse().keepRow(r.ui->browseIdx()) && r.sv.kitWrites == 1 &&
           std::string(r.ui->browseKitName(r.ui->browseIdx())) == "DUSK 2" && r.label(3) == "NAME" &&
           r.val(3) == "THE SONG'S",
       "the dot held and three bars, from any row: the song's second kit, with a name: " +
           std::string(r.ui->browseKitName(r.ui->browseIdx())));
    r.turn(3, 1);
    const std::string made = r.ui->browseKitName(r.ui->browseIdx());
    ok(r.val(3) == "MADE UP" && made != "DUSK 2" && made.find(' ') != std::string::npos, "NAME makes one up: " + made);
    r.turn(3, -1);
    ok(r.val(3) == "THE SONG'S" && std::string(r.ui->browseKitName(r.ui->browseIdx())) == "DUSK 2", "and turns back");
    r.turn(1, 5);
    for (int i = 0; i < 80 && std::string(r.ui->browseKitName(r.ui->browseIdx())) != "DUSK"; ++i) r.turn(2, 1);
    r.pj->sounds[3].colour[engines::colour::PAN] = -111;
    r.key(Key::Ok);
    ok(r.sv.kitWrites == 1 && has(r.toast(), "AGAIN REPLACES DUSK"),
       "a kit of that name is replaced only after a second press: " + r.toast());
    r.key(Key::Ok);
    ok(r.sv.kitWrites == 2 && b.count() == 2 && b.at(1).sounds[3].colour[engines::colour::PAN] == -111 &&
           has(r.toast(), "DUSK REPLACED"),
       "the second press replaces it: " + r.toast());
    r.key(Key::Right);
    r.turn(2, 1);
    const std::string typed = r.ui->browseKitName(r.ui->browseIdx());
    ok(typed != "DUSK 2" && typed.size() == 6, "CHARACTER changes the first letter: " + typed);
    r.key(Key::Ok);
    ok(b.count() == 3 && b.own(2) && b.at(2).name == typed && has(r.toast(), (typed + " KEPT").c_str()),
       "kept under the typed name at once: " + r.toast());
    r.key(Key::Right);
    r.turn(2, -1);
    strcpy(r.pj->name, "RELEASE");
    r.ui->turn(0, 1);
    r.ui->turn(0, -1);   // leaving KITS and coming back names the row as the song again
    for (int i = 0; i < 40; ++i) r.key(Key::Right);
    r.turn(1, 8);
    for (int i = 0; i < 80 && std::string(r.ui->browseKitName(r.ui->browseIdx())) != "RELEASE"; ++i) r.turn(2, 1);
    r.key(Key::Ok);
    ok(r.sv.kitWrites == 3 && has(r.toast(), "NAME TAKEN"), "a release kit's name is refused: " + r.toast());
    r.key(Key::Left);
    r.key(Key::Left);
    r.key(Key::Left);
    ok(std::string(r.ui->browseKitName(r.ui->browseIdx())) == "RELEASE", "on the release's kit");
    r.marked(Key::Clear);
    r.marked(Key::Clear);
    ok(b.count() == 3 && has(r.toast(), "IT STAYS") && !memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)),
       "a kit that is not the player's stays, and the lane is left alone: " + r.toast());
    r.key(Key::Right);
    r.marked(Key::Clear);
    ok(b.count() == 3 && has(r.toast(), "AGAIN DELETES DUSK"), "the first press on a kept kit asks: " + r.toast());
    r.marked(Key::Clear);
    ok(b.count() == 2 && b.find("DUSK") < 0 && r.sv.kitDeletes == 1 && has(r.toast(), "DUSK DELETED") &&
           !memcmp(&before, &r.pj->grounds[r.tp.pat], sizeof(Ground)),
       "the second deletes it: " + r.toast());
    r.key(Key::SongK);
    ok(b.count() == 3 && b.find("DUSK") >= 0 && b.own(b.find("DUSK")) &&
           b.at(b.find("DUSK")).sounds[3].colour[engines::colour::PAN] == -111 && has(r.toast(), "DUSK BACK"),
       "UNDO straight after brings it back: " + r.toast());
    r.marked(Key::Clear);
    r.marked(Key::Clear);
    ok(b.find("DUSK") < 0, "deleted again");
    r.home();
    r.turn(7, 3);
    r.ui->settle();
    r.key(Key::PartK);
    r.key(Key::SongK);
    ok(b.find("DUSK") < 0 && has(r.toast(), "UNDONE"),
       "after another edit UNDO takes that edit back, not the delete: " + r.toast());
    r.sv.kitWriteFails = true;
    for (int i = 0; i < 40; ++i) r.key(Key::Right);
    r.turn(2, 1);
    const int n = b.count();
    r.key(Key::Ok);
    ok(b.count() == n && !has(r.toast(), "KEPT"), "a failed write keeps nothing and says so: " + r.toast());
    Rig w;
    w.key(Key::PartK);
    for (int i = 0; i < 30 && !w.ui->browseKits(); ++i) w.ui->turn(0, -1);
    ok(w.ui->browseKits() && w.ui->browseCount() == kFactoryKitCount,
       "with no card's bank there is nothing to keep to, and no row");
}

// The first thing kept from a song the firmware named gives the song the name the thing took, and UNDO leaves it.
static void testKeptNamesTheSong() {
    Rig r;
    r.sv.withKits();
    strcpy(r.pj->name, "NEW SONG");
    r.key(Key::PartK);
    for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1);
    r.marked(Key::Add);
    const std::string kit = r.ui->browseKitName(r.ui->browseIdx());
    ok(kit != "NEW SONG" && kit.size() > 4 && !strcmp(r.pj->name, "NEW SONG"),
       "only shown, it changes nothing: " + kit);
    r.key(Key::Ok);
    ok(r.sv.kitWrites == 1 && kit == r.pj->name, std::string("kept: the song has its kit's name: ") + r.pj->name);
    r.key(Key::SongK);
    ok(kit == r.pj->name, std::string("UNDO doesn't take the name: ") + r.pj->name);
}

// Ours and the card's together; GROUP goes from one group to the next.
static void testKitGroups() {
    Rig r;
    r.sv.withKits();
    const auto card = [&](const char* name, int group) {
        Kit& k = *r.sv.kitBank.next();
        kitOf(*r.pj, name, k);
        k.group = (uint8_t)group;
        r.sv.kitBank.add();
    };
    card("A CLUB", 1);
    card("FROM BEFORE", 0);
    card("FROM LATER", 200);
    r.home();
    r.key(Key::PartK);
    for (int i = 0; i < 30 && !r.ui->browseKits(); ++i) r.ui->turn(0, -1);
    const BrowseMode& b = r.ui->browse();
    const auto name = [&] { return std::string(r.ui->browseKitName(r.ui->browseIdx())); };
    const auto value = [&](int i) {
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        return std::string(c[i].value.c_str());
    };
    std::vector<int> seen;
    std::set<int> kits;
    int inOrder = 0;
    for (int row = 0; row < r.ui->browseCount(); ++row) {
        const int g = b.kitPlace(row).group;
        if (seen.empty() || seen.back() != g) seen.push_back(g);
        kits.insert(b.kitAt(row));
        inOrder += r.ui->browseKitName(row) != nullptr;
    }
    ok(seen == std::vector<int>{1, 2, 3, 4, 5, 0}, "every group once, the player's own last");
    ok((int)kits.size() == kFactoryKitCount + 4 && inOrder == r.ui->browseCount(),
       "every kit on one row, and the KEEP row");
    ok(b.kitAt(r.ui->browseCount()) < 0 && b.kitAt(-1) < 0, "and none past the ends");
    ok(r.label(1) == "GROUP", "the second knob is GROUP: " + r.label(1));
    std::string way;
    for (int g : seen) {
        const KitPlace at = b.kitPlace(r.ui->browseIdx());
        ok(at.group == g && at.at == 1 && value(1) == kKitGroups[g],
           "GROUP lands on the first of " + std::string(kKitGroups[g]) + ": " + name());
        r.turn(1, 1);
    }
    ok(b.kitPlace(r.ui->browseIdx()).group == 0 && name() == "FROM BEFORE", "past the last group it stays: " + name());
    r.key(Key::Right);
    ok(name() == "FROM LATER", "a group this build does not know stands there too");
    r.turn(1, -1);
    ok(b.kitPlace(r.ui->browseIdx()).group == 5 && b.kitPlace(r.ui->browseIdx()).at == 1,
       "back: the first of the group before");
    for (int i = 0; i < 9; ++i) r.turn(1, -1);
    int row = 0;
    while (std::string(r.ui->browseKitName(row)) != "A CLUB") ++row;
    ok(r.ui->browseIdx() == 0 && b.kitPlace(row).group == 1 && b.kitPlace(row).at == b.kitPlace(row).of,
       "the card's stands with ours of its group");
    for (int i = 0; i < row; ++i) r.key(Key::Right);
    r.key(Key::Ok);
    ok(b.kitIsOn(row) && r.ui->browseKitOn() == row && has(r.toast(), "A CLUB"),
       "OK puts on the kit of that row: " + r.toast());
}

// Each home mark is the bar the knob has once the card has lifted, and a knob the lift moves has one.
static void testCardHomes() {
    const auto frame = [](Rig& r) {
        UiFrameState f;
        r.ui->settle();
        r.ui->frame(f);
        return f;
    };
    int marks = 0;
    for (int d = 0; d < kDeckCards; ++d) {
        if (kDeck[d].slot == CardSlot::None) continue;
        Rig r;
        makeDemo(*r.pj);
        const CardCtx ctx{0, 0, nullptr};
        const Project was = *r.pj;
        const auto swaps = [&](CardDo w) {
            for (int i = 0; i < kDeck[d].nFx; ++i)
                if (kDeck[d].fx(i).what == w) return true;
            return false;
        };
        const bool open = swaps(CardDo::Swap) || swaps(CardDo::TurnChords);   // these say nothing: Cards.h, beneath
        for (int p = 0; p < 2 * kViewCount; ++p) {   // every key's page, then everything's half of it
            const ViewRow& v = viewOf((Place)(p % kViewCount));
            const bool whole = p >= kViewCount;
            if (whole && !wholeFacesOf(v.place)) continue;
            for (int face = 0;; ++face) {
                *r.pj = was;
                r.tp.cards.home(*r.pj);
                if (!r.tp.cards.land(*r.pj, kDeck[d].id, ctx)) break;
                r.home();
                if (whole) r.shiftKey(v.key);
                else if (v.place != Place::Home) r.key(v.key);
                if (face >= r.ui->faces()) break;
                for (int i = 0; i < face; ++i) r.key(Key::Right);
                if (r.ui->keyPlace() != v.place) break;
                std::unique_ptr<Project> held(new Project(*r.pj));
                const UiFrameState f = frame(r);
                ok(!memcmp(held.get(), r.pj, sizeof(Project)),
                   std::string(kDeck[d].name) + ": looking under it changes nothing");
                r.tp.cards.lift(*r.pj, kDeck[d].slot, ctx);
                const UiFrameState g = frame(r);
                for (int i = 0; i < 8; ++i) {
                    if (f.home[i] >= 0.0f) ++marks;
                    const std::string at = std::string(kDeck[d].name) + ", " + v.name + " " + std::to_string(face + 1) +
                        ", " + f.cells[i].label.c_str();
                    ok(f.home[i] < 0.0f || fabsf(f.home[i] - g.cells[i].bar) < 1e-4f,
                       at + ": the mark is where it goes");
                    ok(open || f.home[i] >= 0.0f || f.cells[i].bar < 0.0f ||
                           fabsf(f.cells[i].bar - g.cells[i].bar) < 1e-4f,
                       at + ": it moves and had no mark");
                    ok(g.home[i] < 0.0f, at + ": lifted, no mark is left");
                }
            }
        }
    }
    ok(marks >= 19, "cards hold knobs on many pages, " + std::to_string(marks) + " marks");
}

// A walk of a full card's samples takes the board about a millisecond: none while the audio is held. The samples nobody
// picks here can't be read during a hold, so a walk ends the test and says on which page.
static char* shutAt = nullptr;
static size_t shutSize = 0;
static char shutWhere[96] = "";
static void testNoWalkInAHold() {
    std::unique_ptr<Rig> r(new Rig);
    SampleLib& lib = *r->lib;
    const int own = lib.count;
    for (int c = 0; c < 6; ++c) lib.addCategory(("FULL" + std::to_string(c)).c_str());
    for (int i = own; i < kMaxSamples; ++i) {
        lib.items[i] = lib.items[i % own];
        lib.items[i].cat = (uint8_t)(lib.catCount - 1 - i % 6);
    }
    lib.count = kMaxSamples;
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE),
                    from = ((uintptr_t)&lib.items[own + 64] + page - 1) / page * page,
                    to = (uintptr_t)&lib.items[kMaxSamples] / page * page;
    shutAt = (char*)from;
    shutSize = to - from;
    const auto was = signal(SIGSEGV, [](int) {
        static const char kSay[] = "FAIL a walk of the sample list while the audio is held: ";
        if (write(1, kSay, sizeof kSay - 1) < 0 || write(1, shutWhere, strlen(shutWhere)) < 0 || write(1, "\n", 1) < 0)
            _exit(2);
        _exit(1);
    });
    r->sv.onHold = [](bool h) { mprotect(shutAt, shutSize, h ? PROT_NONE : PROT_READ | PROT_WRITE); };
    Panel& p = *r->ui;
    int smp = 0;
    while (smp < kLanes - 1 && !isSampler(*r->pj, smp)) ++smp;
    p.selectLane(smp);
    ok(isSampler(*r->pj, smp), "a lane plays a sample");
    const CardCtx ctx{0, 0, nullptr};
    HeldKnob& song = r->tp.knobs.k[0];   // the song holds the lane's level
    song.off = (uint32_t)((char*)&r->pj->sounds[smp].params[1] - (char*)r->pj);
    song.wide = 2;
    song.home = (int16_t)(r->pj->sounds[smp].params[1] + 1);
    int pages = 0;
    for (int with = 0; with < 2; ++with) {
        r->tp.knobs.n = with == 0;
        if (with)
            for (int d = 0; d < kDeckCards && !r->tp.cards.any(); ++d) r->tp.cards.land(*r->pj, kDeck[d].id, ctx);
        ok(!with || r->tp.cards.any(), "a card lies on the table");
        for (int at = 0; at < kViewCount; ++at)
            for (int face = 0;; ++face) {
                const ViewRow& v = viewOf((Place)at);
                r->home();
                if (v.place != Place::Home) r->key(v.key);
                if (face >= r->ui->faces()) break;
                for (int i = 0; i < face; ++i) r->key(Key::Right);
                if (r->ui->keyPlace() != v.place) break;
                ok(r->ui->sel() == smp, "it stays on the lane");
                snprintf(shutWhere, sizeof shutWhere, "%s %d, %s", v.name, face + 1,
                         with ? "a card on the table" : "the song holds a knob");
                for (int big = 0; big < 2; ++big) {   // big: with the knob key held, a sample knob is a folder
                    if (big) r->ui->keyDown(Key::Spare);
                    UiFrameState f;
                    r->ui->settle();
                    r->ui->frame(f);
                    for (int i = 0; i < 8; ++i) {
                        r->turn(i, 1);
                        r->turn(i, -1);
                    }
                    if (big) r->ui->keyUp(Key::Spare);
                    ++pages;
                }
            }
    }
    ok(pages > 60 && r->sv.holds > 60, "it looked at " + std::to_string(pages) + " pages");
    r->sv.onHold = nullptr;
    signal(SIGSEGV, was);
}

// A full card's samples are 200 KB of SDRAM, about a millisecond a walk: a picture reads the ones it shows. Each read
// of the list faults, and the processor's trap flag then lets that one instruction by, so every read is counted.
#if defined(__linux__) && defined(__x86_64__)
static int listReads = 0;
static uintptr_t listAt = 0;
static size_t listEach = sizeof(SampleItem);
static int listMost = 2 * kMaxSamples;   // reads: past them the test ends
static const char* listSay = "";
static void listShut(bool shut) { mprotect(shutAt, shutSize, shut ? PROT_NONE : PROT_READ | PROT_WRITE); }
struct ListReads {   // counts while it lives: a sample looked at, however many of its fields
    struct sigaction segv, trap;
    ListReads() {
        struct sigaction a = {};
        a.sa_flags = SA_SIGINFO;
        a.sa_sigaction = [](int, siginfo_t* si, void* uc) {
            if ((char*)si->si_addr < shutAt || (char*)si->si_addr >= shutAt + shutSize) _exit(3);
            const uintptr_t at = ((uintptr_t)si->si_addr - listAt) / listEach + 1;
            static uintptr_t last = 0;
            // each takes microseconds: enough is known
            if ((at != last || !listReads) && ++listReads > listMost)
                _exit(write(1, listSay, strlen(listSay)) < 0 ? 2 : 1);
            last = at;
            listShut(false);
            ((ucontext_t*)uc)->uc_mcontext.gregs[REG_EFL] |= 0x100;
        };
        sigaction(SIGSEGV, &a, &segv);
        a.sa_sigaction = [](int, siginfo_t*, void* uc) {
            ((ucontext_t*)uc)->uc_mcontext.gregs[REG_EFL] &= ~0x100ll;
            listShut(true);
        };
        sigaction(SIGTRAP, &a, &trap);
        listReads = 0;
        listShut(true);
    }
    ~ListReads() {
        listShut(false);
        sigaction(SIGSEGV, &segv, nullptr);
        sigaction(SIGTRAP, &trap, nullptr);
    }
};
static void testPicturesReadFewSamples() {
    std::unique_ptr<Rig> r(new Rig);
    std::deque<std::string> paths;
    SampleLib& lib = *r->lib;
    fillCard(lib, paths, kMaxSamples - lib.count, false);
    r->sv.lib = r->lib;
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE), from = ((uintptr_t)lib.items + page - 1) / page * page,
                    to = (uintptr_t)&lib.items[kMaxSamples] / page * page;
    lib.catSize(1);   // the one walk after the list has grown
    listAt = (uintptr_t)lib.items;
    listEach = sizeof(SampleItem);
    listMost = 2 * kMaxSamples;
    listSay = "FAIL one picture, or one turn of a knob, walks the whole sample list more than once\n";
    shutAt = (char*)from;
    shutSize = to - from;
    static uint8_t arena[64 * 1024];
    const auto picture = [&] {
        ListReads count;
        gfx::Canvas cv(arena, sizeof arena);
        r->ui->settle();
        gfx::drawScreen(cv, *r->ui);
        return listReads;
    };
    r->tap(7);
    ok(isSampler(*r->pj, r->ui->sel()), "a lane plays a sample");
    // SOUNDS: seven sleeves, and up to 400 tabs, each a sample or one in several
    constexpr int kSome = 1000;
    int most = 0, turned = 0, shown = 0;
    std::string where;
    r->key(Key::PartK);
    for (int role = 0; role < 4; ++role) {
        r->turn(1, -40);
        for (int c = 0; c < 6; ++c) {
            for (int by : {0, 100, 500}) {
                for (int i = 0; i < by; ++i) r->ui->turn(4, 1);
                const int reads = picture();
                ++shown;
                if (reads > most) {
                    most = reads;
                    where = r->val(0) + ", " + r->val(1) + ", " + r->val(4);
                }
                ListReads count;
                r->ui->turn(4, -1);
                if (listReads > turned) turned = listReads;
            }
            r->turn(1, 1);
        }
        r->turn(0, 1);
    }
    ok(shown == 72 && most > 7 && most < kSome,
       "a picture of SOUNDS looks at " + std::to_string(most) + " of " + std::to_string(lib.count) +
           " samples at most (" + where + ")");
    printf("SOUNDS: %d samples read (%s), a turn %d\n", most, where.c_str(), turned);
    ok(turned < kSome, "and a turn of its list knob at " + std::to_string(turned));
    // a place in a folder may be counted once a knob, never the list
    most = 0;
    for (int at = 0; at < kViewCount; ++at)
        for (int face = 0;; ++face) {
            const ViewRow& v = viewOf((Place)at);
            r->home();
            if (v.place != Place::Home) r->key(v.key);
            if (face >= r->ui->faces()) break;
            for (int i = 0; i < face; ++i) r->key(Key::Right);
            if (r->ui->keyPlace() != v.place) break;
            const int reads = picture();
            if (reads > most) {
                most = reads;
                where = v.name;
            }
        }
    printf("other pages: %d (%s)\n", most, where.c_str());
    ok(most < 2 * kSome, "any other page at " + std::to_string(most) + " (" + where + ")");
}

// A picture may walk the presets once, for its field.
static void testPicturesReadFewPresets() {
    DirPresets& dp = shippedPresets();
    const uintptr_t page = (uintptr_t)sysconf(_SC_PAGESIZE);
    const size_t room = (sizeof(PresetInfo) * kPresetCap + 2 * page - 1) / page * page;
    PresetInfo* const mem = static_cast<PresetInfo*>(aligned_alloc(page, room));   // nothing else lies on its pages
    presetsInit(mem, kPresetCap);
    const int have = presetsOpen(dp).count, all = presetCount();
    ok(have > 100, "the library: " + std::to_string(have));
    std::unique_ptr<Rig> r(new Rig);
    listAt = (uintptr_t)mem;
    listEach = sizeof(PresetInfo);
    listMost = 8 * all;
    listSay = "FAIL one picture, or one turn of a knob, walks the presets again and again\n";
    shutAt = (char*)mem;
    shutSize = room;
    static uint8_t arena[64 * 1024];
    const auto reads = [&](const std::function<void()>& what) {
        ListReads count;
        what();
        return listReads;
    };
    const auto draw = [&] {
        gfx::Canvas cv(arena, sizeof arena);
        r->ui->settle();
        gfx::drawScreen(cv, *r->ui);
    };
    int synth = 0;
    while (isSampler(*r->pj, synth)) ++synth;
    r->tap(synth);
    r->key(Key::PartK);
    int picture = 0, turn = 0, filter = 0;
    for (int eng = 0; eng < 4; ++eng) {
        for (int i = 0; i < 20; ++i) r->ui->turn(1, -1);
        for (int role = 0; role < 5; ++role) {
            for (int n = 0; n < 6; ++n) {
                turn = std::max(turn, reads([&] { r->ui->turn(4, n % 2 ? 1 : 3); }));
                picture = std::max(picture, reads(draw));
            }
            filter = std::max(filter, reads([&] { r->ui->turn(1, 1); }));
            r->ui->settle();
            draw();
        }
        r->ui->turn(0, 1);
        draw();
    }
    printf("SOUNDS on a synth lane, %d presets: %d read for a picture, %d for a turn, %d for another ROLE\n", all,
           picture, turn, filter);
    ok(picture > 100 && picture < 2 * all,
       "a picture reads the presets once: " + std::to_string(picture) + " of " + std::to_string(all));
    ok(turn < 100, "a turn of the list knob: " + std::to_string(turn));
    ok(filter < 3 * all, "another ROLE: " + std::to_string(filter));
    presetsInit(new PresetInfo[kPresetCap], kPresetCap);
    presetsOpen(dp);
}

static void testPresetPlaces() {
    shippedPresets();
    int wrong = 0;
    for (int k = 0; k < presetCount(); ++k) {
        const PresetRow p = presetRowAt(k);
        wrong += p.id != presetIdAt(k) || presetPlaceOf(p.id) != k || p.engine != presetEngine(p.id) ||
            p.role != presetRole(p.id) || p.bright != presetBright(p.id) || p.length != presetLength(p.id);
    }
    ok(wrong == 0 && presetRowAt(-1).id == -1 && presetRowAt(presetCount()).id == -1 && presetPlaceOf(65000) == -1,
       "places and numbers agree: " + std::to_string(wrong) + " wrong");
}
#else
static void testPicturesReadFewSamples() {}
static void testPicturesReadFewPresets() {}
static void testPresetPlaces() {}
#endif

// Also after a take has come
static void testCategoriesAsWalked() {
    std::unique_ptr<SampleLib> lib(new SampleLib);
    for (const char* n : {"A", "B", "C", "NONE", "D"}) lib->addCategory(n);
    uint32_t seed = 7;
    int wrong = 0;
    for (int i = 0; i < 700; ++i) {
        seed = seed * 1664525u + 1013904223u;
        const int pick = (int)(seed >> 24) % 7;
        lib->items[i] = SampleItem{};
        lib->items[i].cat = (uint8_t)(i < 12 || i > 600 ? 1 + i % 3 : i < 300 ? 2 : pick == 0 ? 5 : 1);
        lib->count = i + 1;
        if (i % 50 && i != 699) continue;
        int used = 0;
        for (int c = 1; c < lib->catCount; ++c) {
            int n = 0, first = -1, last = -1;
            for (int k = 0; k <= i; ++k)
                if (lib->items[k].cat == c) {
                    if (first < 0) first = k;
                    wrong += lib->catPlace(k) != n || lib->catNext(k, -1) != last ||
                        (last >= 0 && lib->catNext(last, 1) != k);
                    last = k;
                    ++n;
                }
            used += n > 0;
            wrong += lib->catSize(c) != n || lib->catFirst(c) != first || (last >= 0 && lib->catNext(last, 1) != -1);
        }
        int place = 0;
        wrong += lib->catsInUse(1, place) != used || place != 0;
        std::unique_ptr<SampleRows> rows(new SampleRows);
        const auto in = [&](int k) { return lib->items[k].cat != 1; };
        rows->make(lib->count, in);
        int n = 0;
        for (int k = 0; k <= i; ++k) {
            wrong += rows->rowOf(k) != (in(k) ? n : -1);
            if (in(k)) wrong += rows->at(n++) != k;
        }
        wrong += rows->count() != n || rows->at(n) != -1 || rows->at(-1) != -1;
    }
    ok(wrong == 0, "categories and rows as a walk finds them: " + std::to_string(wrong) + " wrong");
}

// And nothing else carries one.
static void testListenMarks() {
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc& d = *engines::at(e);
        for (int p = 0; p < cap::kListenPoints; ++p) {
            const engines::ListenPoint& pt = d.listen[p];
            if (!pt.name) continue;
            const std::string at = std::string(d.name) + " " + pt.name;
            Rig r;
            Sound& so = r.pj->sounds[0];
            makeSound(so, d.id, engines::paramsOf);
            for (const uint8_t k : pt.knob)
                if (k != engines::kNoParam) so.params[k] = (int16_t)((d.params[k].lo + 3 * d.params[k].hi) / 4);
            so.movers[0] = moverOn(MSRC_ZERO, (uint8_t)p, -600, MFOL_PER_HIT);
            r.sv.listenNow[p] = -0.3f;
            int want = 0, marks = 0;
            for (const uint8_t k : pt.knob) want += k != engines::kNoParam;
            for (const Place page : {Place::Excite, Place::Body, Place::Colour}) {
                r.home();
                r.key(viewOf(page).key);
                for (int face = 0, n = r.ui->faces(); face < n; ++face) {
                    if (face) r.key(Key::Right);
                    UiFrameState f, still;
                    r.tp.playing = false;
                    r.ui->frame(still);
                    r.tp.playing = true;
                    r.ui->frame(f);
                    r.tp.playing = false;
                    for (int i = 0; i < 8; ++i) {
                        ok(still.live[i] < 0.0f, at + ": stopped, no mark");
                        if (f.live[i] < 0.0f) continue;
                        ++marks;
                        ok(fabsf(f.live[i] - f.cells[i].bar) > 1e-3f || pt.law == engines::ListenLaw::Balance,
                           at + ", " + f.cells[i].label.c_str() + ": the mark stands off the knob's own place");
                    }
                }
            }
            if (d.id == core::unit::Live && pt.knob[0] == engines::live::TUNE) want *= 2;   // on both keys
            ok(marks == want, at + ": " + std::to_string(marks) + " knobs marked of " + std::to_string(want));
        }
    }
}

// By name: a new song in a pack moves the rows
static int rowOfSong(const char* name) {
    for (int i = 0; i < kStarterCount; ++i)
        if (!strcmp(kStarters[i].name, name)) return kNewRow + i;
    ok(false, std::string("a Starter called ") + name);
    return kNewRow;
}

// The panel's words and keys, between two songs
static void testSecondEvening() {
    const auto starter = [](Rig& r, const char* name) {
        r.key(Key::File);
        r.turn(4, rowOfSong(name) - r.ui->slot());
        r.key(Key::Ok);
    };
    {
        Rig r;
        starter(r, "VENDING MACHINE");
        const Ground there = r.pj->grounds[0];
        int phrases = 0;
        for (const LaneHead& h : there.lanes) phrases += heardFrom(h) == SRC_PHRASE;
        ok(phrases > 0, "a Ground with phrases to take along");
        r.shiftKey(Key::Copy);
        starter(r, "BELL TOWER");
        const Sound bass = r.pj->sounds[5];
        r.key(Key::Right);
        ok(r.tp.pat == 1, "an empty Ground of the other song");
        int empty = -1;
        for (int l = 0; l < kLanes; ++l)
            if (r.pj->sounds[l].engine == core::kNoUnit && heardFrom(there.lanes[l]) != SRC_STEPS) empty = l;
        r.shiftKey(Key::Paste);
        ok(has(r.toast(), "PASTED, SOUNDS DIFFER"), "it plays on this song's sounds, and says so: " + r.toast());
        for (const LaneHead& h : r.pj->grounds[1].lanes)
            ok(heardFrom(h) != SRC_PHRASE || phraseAt(*r.pj, h.phrase), "no lane is left without its phrase");
        ok(empty >= 0 && r.pj->sounds[empty].engine != core::kNoUnit, "a lane with no sound here took its own");
        ok(!memcmp(&bass, &r.pj->sounds[5], sizeof(Sound)), "a lane with a sound kept it");
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: PASTE ON GROUND 2") && groundEmpty(*r.pj, r.pj->grounds[1]) &&
               r.pj->sounds[empty].engine == core::kNoUnit,
           "UNDO takes all of it back: " + r.toast());
    }
    {   // the paste changes nothing on the Ground it came from, so it is for the one that waits
        Rig r;
        starter(r, "PORCH LIGHT");
        const auto quiet = [&]() {
            r.sv.now += 3000;
            r.ui->tick();
        };
        r.key(Key::Play);
        r.run(6000);
        r.ui->tick();
        const Ground one = r.pj->grounds[0], two = r.pj->grounds[1];
        const auto twoAsWas = [&]() { return !memcmp(&r.pj->grounds[1], &two, sizeof two); };
        ok(memcmp(one.steps, two.steps, sizeof one.steps) != 0, "two Grounds that differ");
        r.shiftKey(Key::Copy);
        quiet();
        r.key(Key::Right);
        ok(r.tp.playing && r.tp.pat == 0 && r.tp.nextPat == 1, "Ground 2 waits for its line");
        r.shiftKey(Key::Paste);
        ok(has(r.toast(), "PASTED TO GROUND 4") && !memcmp(r.pj->grounds[3].steps, one.steps, sizeof one.steps),
           "the Ground goes into the first empty one, and the words say it: " + r.toast());
        ok(!memcmp(&r.pj->grounds[0], &one, sizeof one) && twoAsWas() && r.tp.pat == 0 && r.tp.nextPat == 3,
           "no Ground is written over, and the new one comes next");
        quiet();
        r.key(Key::SongK);
        ok(has(r.toast(), "STAYING ON GROUND 1") && r.tp.nextPat < 0 && groundEmpty(*r.pj, r.pj->grounds[3]),
           "UNDO takes both back, as one press made them: " + r.toast());
        quiet();
        r.key(Key::Right);
        r.tap(2);
        r.key(Key::Copy);
        quiet();
        r.key(Key::Paste);
        ok(r.tp.nextPat == 1 && has(r.toast(), "PASTED: G2 LANE 3") &&
               !memcmp(&r.pj->grounds[1].steps[stepPos(2, 0)], &one.steps[stepPos(2, 0)], sizeof(StepCore) * kMaxSteps),
           "a lane pasted on itself goes to the Ground that waits: " + r.toast());
        quiet();
        r.key(Key::SongK);
        quiet();
        r.key(Key::SongK);
        ok(has(r.toast(), "UNDONE: PASTE ON LANE 3 OF GROUND 2") && twoAsWas(), "and UNDO names it: " + r.toast());
        quiet();
        r.key(Key::Right);
        r.tap(4);
        r.key(Key::Paste);
        ok(r.tp.nextPat == 1 && has(r.toast(), "PASTED TO LANE 5") && twoAsWas() &&
               !memcmp(&r.pj->grounds[0].steps[stepPos(4, 0)], &one.steps[stepPos(2, 0)], sizeof(StepCore) * kMaxSteps),
           "a lane pasted on another lane stays on the Ground that plays: " + r.toast());
        quiet();
        r.key(Key::SongK);
        quiet();
        r.key(Key::SongK);
        quiet();
        ok(!memcmp(&r.pj->grounds[0], &one, sizeof one), "(the Ground is the copy again)");
    }
    {
        Rig r;
        starter(r, "PORCH LIGHT");
        const Ground one = r.pj->grounds[0];
        r.shiftKey(Key::Copy);
        r.shiftKey(Key::Paste);
        ok(has(r.toast(), "PASTED TO GROUND 4") && r.tp.pat == 3 &&
               !memcmp(r.pj->grounds[3].steps, one.steps, sizeof one.steps),
           "stopped, the copy is in the next empty Ground, and on show: " + r.toast());
    }
}

static void testNameWaits() {
    Rig r;
    const auto open = [&] {
        if (r.ui->mode() == Mode::ProjectM) r.key(Key::File);
        r.key(Key::File);
    };
    const auto row = [&](int to) { toRow(*r.ui, to); };
    open();
    row(kNewRow);
    ok(r.val(0) == "-", "a new song that is not in: its name is not yours to change: " + r.val(0));
    r.key(Key::Ok);
    open();
    row(kNewRow);
    ok(r.val(0) == "SAVE FIRST" && r.val(1) == "SAVE FIRST", "loaded, it wants a save first: " + r.val(0));
    row(2);
    r.shiftKey(Key::Ok);
    row(4);
    r.shiftKey(Key::Ok);
    ok(r.val(0) == "1/" + std::to_string(sizeof(Project::name) - 1), "saved, it can be named: " + r.val(0));
    row(2);
    ok(r.val(0) == "LOAD FIRST" && r.val(1) == "LOAD FIRST", "another of yours has to be loaded: " + r.val(0));
    row(3);
    ok(r.val(0) == "-", "an empty row has no name: " + r.val(0));
}

static void testTapeCopy() {
    Rig r;
    const auto name = [&](int slot) {
        SlotInfo si;
        return r.sv.slotInfo(slot, si) ? std::string(si.name) : std::string();
    };
    const auto row = [&](int to) { toRow(*r.ui, to); };
    r.key(Key::File);
    row(kNewRow);
    r.key(Key::Ok);
    r.key(Key::File);
    row(0);
    r.shiftKey(Key::Ok);
    const std::string first = name(0);
    ok(!nameOfFirmware(first.c_str()), "a song in slot 1: " + first);
    r.marked(Key::Paste);
    ok(has(r.toast(), "NO SONG COPIED"), "nothing held: " + r.toast());
    r.pj->bpm = 140;
    const Ground before = r.pj->grounds[0];
    r.marked(Key::Copy);
    ok(has(r.toast(), (first + " COPIED").c_str()), "COPY holds the song on the row: " + r.toast());
    row(3);
    r.marked(Key::Paste);
    ok(has(r.toast(), "SAVED TO SLOT 4") && name(3) == first + " 2" && r.ui->slot() == 3,
       "PASTE makes a second one there: " + r.toast() + " " + name(3));
    Project* const read = new Project;
    int missing = 0;
    ok(r.sv.loadSlot(3, *read, missing) && read->bpm == 100, "it is the one on the card, without what changed since");
    ok(!memcmp(&before, &r.pj->grounds[0], sizeof(Ground)) && r.pj->bpm == 140 && r.ui->rowLoaded(0),
       "the song in memory is as it was, and still slot 1's");
    row(0);
    r.marked(Key::Paste);
    ok(name(0) == first && name(1) == first + " 3" && r.ui->slot() == 1,
       "onto a song: beside it, in the first empty slot: " + name(1));
    row(5);
    r.marked(Key::Copy);
    ok(has(r.toast(), "SLOT 6 IS EMPTY"), "an empty row: " + r.toast());
    row(kNewRow);
    r.marked(Key::Copy);
    ok(has(r.toast(), "TURN ROW TO A SAVED SONG"), "a Starter is no saved song: " + r.toast());
    r.sv.saveFails = true;
    row(6);
    r.marked(Key::Paste);
    ok(name(6).empty() && !has(r.toast(), "SAVED TO"), "a write that fails says so: " + r.toast());
    r.sv.saveFails = false;
    r.shiftKey(Key::Copy);
    ok(has(r.toast(), "GROUND 1 COPIED"), "with SHIFT it is the Ground, as anywhere: " + r.toast());
    for (int i = 0; i < kCardSlots; ++i) r.marked(Key::Paste);
    ok(has(r.toast(), "NO EMPTY SLOT"), "a full card: " + r.toast());
    delete read;
}

// Counted after the last song
static void testExportNear() {
    Rig r;
    r.key(Key::File);
    toRow(*r.ui, 0);
    r.turn(4, 1);
    ok(r.ui->projSub() == 2, "no song on the card: ROW goes from the first slot to EXPORT, " + r.val(4));
    r.turn(4, -1);
    ok(r.ui->slot() == 0, "and back: " + r.val(4));
    for (int s : {0, 1, 4}) r.sv.saveSlot(s, *r.pj);
    r.ui->refreshCard();
    r.ui->tick();
    r.turn(4, 2);
    ok(r.ui->slot() == 2 && r.val(4) == "3 EMPTY", "an empty slot among the songs is a stop: " + r.val(4));
    r.turn(4, 3);
    ok(r.ui->slot() == 5 && r.val(4) == "6 EMPTY", "so is the first one after the last song: " + r.val(4));
    r.turn(4, 1);
    ok(r.ui->projSub() == 2 && r.val(4) == "EXPORT", "the next click is EXPORT: " + r.val(4));
    r.turn(4, 1);
    ok(r.ui->projSub() == 2, "the end");
    r.turn(4, -1);
    ok(r.ui->slot() == 5, "back over the empty ones: " + r.val(4));
    r.key(Key::Right);
    ok(r.ui->slot() == 6, "the arrows go through them: " + r.val(4));
    r.turn(4, -1);
    ok(r.ui->slot() == 5, "and the knob goes back from there one by one: " + r.val(4));
    r.sv.saveSlot(kCardSlots - 1, *r.pj);
    r.ui->refreshCard();
    r.ui->tick();
    r.turn(4, 1);
    ok(r.ui->slot() == 6, "with a song in the last slot no row is passed: " + r.val(4));
}

// On that song's tape, and it says so; a name alone is a change.
static void testLeavesUnsaved() {
    Rig r;
    const auto row = [&](int to) {
        r.key(Key::File);
        toRow(*r.ui, to);
    };
    const auto second = [&] {
        r.sv.now += 2500;
        r.ui->tick();
        return r.toast();
    };
    row(kNewRow);
    r.key(Key::Ok);
    row(0);
    r.shiftKey(Key::Ok);
    r.key(Key::File);
    row(rowOfSong("BELL TOWER"));
    r.key(Key::Ok);
    ok(has(r.toast(), "LOADED") && !has(second(), "NOT SAVED"), "a saved song is left without a word");
    row(0);
    r.key(Key::Ok);
    second();
    r.key(Key::File);
    const std::string dealt = r.pj->name;
    r.turn(1, 1);
    ok(r.pj->name != dealt, "renamed");
    const std::string name = r.pj->name;
    r.turn(4, rowOfSong("BELL TOWER") - r.ui->slot());
    r.key(Key::Ok);
    ok(has(r.toast(), "BELL TOWER LOADED"), "what comes in is told first: " + r.toast());
    const std::string then = second();
    ok(then == name + " CHANGES KEPT", "then that the one left behind has its changes: " + then);
    r.key(Key::SongK);
    second();
    ok(r.pj->name == name, "UNDO brings it back, with its name");
    r.key(Key::File);
    r.key(Key::Ok);
    ok(!has(second(), "NOT SAVED") && r.pj->name == dealt,
       "loading the same song again is going back to the save, on purpose");
    r.key(Key::File);
    ok(r.label(3) == "NAME" && r.val(3) == "ITS OWN", "NAME: " + r.val(3));
    std::vector<std::string> on;
    for (int i = 0; i < 5; ++i) {
        r.turn(3, 1);
        on.push_back(r.pj->name);
        ok(on.back() != dealt && !nameOfFirmware(r.pj->name) && r.val(3) == "MADE UP", "another: " + on.back());
    }
    for (int i = 3; i >= 0; --i) {
        r.turn(3, -1);
        ok(r.pj->name == on[(size_t)i], "back is the one before: " + std::string(r.pj->name));
    }
    r.turn(3, -1);
    ok(r.pj->name == dealt && r.val(3) == "ITS OWN" && !r.ui->edited(), "and then its own");
    r.turn(3, -1);
    ok(r.pj->name != dealt && std::find(on.begin(), on.end(), r.pj->name) == on.end(), "the other way are others");
    r.turn(3, 1);
    ok(r.pj->name == dealt, "back again");
}

int main() {
    testSecondEvening();
    testTapeCopy();
    testNameWaits();
    testLeavesUnsaved();
    testExportNear();
    testGritTurnsOneWay();
    testCardHomes();
    testNoWalkInAHold();
    testPicturesReadFewSamples();
    testPicturesReadFewPresets();
    testPresetPlaces();
    testCategoriesAsWalked();
    testListenMarks();
    shippedPresets();   // the library, as the card would give it
    testSourceChoice();
    testPhraseKeepsLane();
    testSourceUndoName();
    testPhrasePrint();
    testSoundLandsInItsRegister();
    testBrowseEngines();
    testKickHoldsTheFloor();
    testTheory();
    testStressProject();
    testFactoryLevels();
    testBasics();
    testSampler();
    testChordsArpSequencer();
    testCounterDiceAndTicks();
    testLaneTrack();
    testLaneKeysPlay();
    testEventQueue<16>();
    testEventQueue<5>();
    testRowPlays();
    testRowFace();
    testTableFace();
    testThinOnHome();
    testThinPhrasePrint();
    testThinPastAHundred();
    testWaitingStepsKeepAGround();
    testGroundFits();
    testGroundPace();
    testTempNewSound();
    testTempMover();
    testBarsMoveChanges();
    testMint();
    testMintCopy();
    testKeepKit();
    testUndoWaits();
    testThrowsEnd();
    testKeptNamesTheSong();
    testKitGroups();
    testFirstTenMinutes();
    testHand();
    testStepRecord();
    testTheatreLayers();
    testTheatrePump();
    testTheatreReach();
    testTheatreLock();
    testLaneKeyHands();
    testPatterns();
    testShortWays();
    testClearDrivenLane();
    testUndoFillNav();
    testEmptyPattern();
    testSoundsList();
    testCost();
    testHarmony();
    testMixMovers();
    testAim();
    testWaits();
    testHarmonyHeard();
    testHarmonyHold();
    testPhraseChords();
    testLearn();
    testMorph();
    testChordKeyboard();
    testNoteKeys();
    testSongNames();
    testProjectFile();
    testDeleteSlot();
    testFactoryProjects();
    testMidiExport();
    testExportScreen();
    testGlobalAndMod();
    testCathodeProject();
    testSilentKnobs();
    testReviewFindings();
    testSamplePaths();
    testKnobStops();
    testMidiMap();
    testSettle();
    testPartClosesLock();
    testFrameSnapshot();
    testFrameShowsGestures();
    testThreeBarsAndGrounds();
    testMixHold();
    testHitsOnWrittenSteps();
    testSoundsOnAndWords();
    testStepKnobs();
    testOwnPhrase();
    testLaneKnobs();
    testPitchLens();
    testLaneRate();
    testWorldRests();
    testWorldPage();
    testPickedWorldPlays();
    testPasteHoldsAudio();
    testFx();
    testFxCost();
    testLaneDetail();
    testShedFloor();
    testPresetFx();
    testSavePreset();
    testYoursBuiltIn();
    testYours();
    testLaneRole();
    testParts();
    testSlices();
    testLoops();
    testRecord();
    testKeptBesideATake();
    testSampleBrowser();
    testFiles();
    testFilesDelete();
    testUndoOnTrial();
    testFilesTellTapes();
    testShelfWords();
    testFilesMove();
    testSongPack();
    for (int what = 0; what < 5; ++what) testFilesMoveMeets(what);
    testRecordFixes();
    testNames();
    testTypes();
    testTypeOnExcite();
    testFxLocks();
    testLightHasNoEdge();
    testFrostIsTemps();
    testFrostLeavesWords();
    testRootFollowsKey();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
