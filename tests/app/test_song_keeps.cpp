// A song outlives the build that saved it and everything done with it. Songs saved by builds since 113d3e47 (tests/storage/fixtures/since, random play
// there with a song row, knob moves, own cards, phrases and a slot's kit) play the notes they played in their own build. Every song read and saved again is the
// same file. And sessions of SAVE, load, KEEP, a Ground copied from one song to another, a kit from the card in a slot of the song, UNDO and REDO
// and lanes given effects and movers lose nothing: a slot gives back what was saved in it, UNDO all the way is the first song, and REDO all the way the last.
//   ctest --test-dir tests/build -R song_keeps       (song_keeps_test <first seed> <sessions>: more of them)
// A song that plays other notes: before the release, kSoundsNow moves and the older song is refused (app/ProjectFile.cpp); after it, it is converted on load. Where the notes were wrong before and are meant to change,
// DBOY_UPDATE_GOLDEN=1 writes notes.txt again, and the pull request says which song and why.
#include <memory>
#include <random>
#include <vector>

#include "ScreenStates.h"
#include "app/Performers.h"
#include "app/Row.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 40) printf("FAIL %s\n", m.c_str());
}

namespace {
using Bytes = std::vector<uint8_t>;

Bytes fileOf(const Project& pj, const SampleLib* lib) {
    static Bytes room(app::v10::kMaxFileBytes);
    return Bytes(room.begin(), room.begin() + encodeProject(pj, room.data(), (uint32_t)room.size(), lib));
}
bool load(const Bytes& file, Project& out, const SampleLib* lib) {
    static Project scratch;
    MemSource src(file);
    return readProject(src, scratch, out, lib);
}

// Where two files part: the section, which of its kind, and the byte in it
std::string parts(const Bytes& a, const Bytes& b) {
    const auto u32 = [&](size_t i) { return (size_t)a[i] | (size_t)a[i + 1] << 8 | (size_t)a[i + 2] << 16 | (size_t)a[i + 3] << 24; };
    std::string out = a.size() == b.size() ? "" : std::to_string(a.size()) + " and " + std::to_string(b.size()) + " bytes, ";
    int grounds = 0;
    for (size_t i = app::v10::kFileHeaderBytes; i + 12 <= a.size(); i += 12 + u32(i + 8)) {
        const std::string tag((const char*)&a[i], 4);
        const int nth = tag == "GRND" ? grounds++ : 0;
        for (size_t k = i; k < i + 12 + u32(i + 8); ++k)
            if (k >= b.size() || a[k] != b[k]) return out + tag + " " + std::to_string(nth + 1) + " byte " + std::to_string((long)(k - i) - 12) + ": " + std::to_string(a[k]) + ", " + (k < b.size() ? std::to_string(b[k]) : "none");
    }
    return out + "nowhere";
}

// The notes a song plays from PLAY: its row's first bars, or two rounds of each Ground
struct Notes : NoteSink {
    uint32_t hash = 2166136261u;
    int n = 0;
    void add(uint32_t v) { for (int i = 0; i < 4; ++i) hash = (hash ^ (v >> 8 * i & 255)) * 16777619u; }
    int32_t noteOn(const NoteStart& s, int) override {
        ++n;
        add((uint32_t)s.tick);
        add((uint32_t)s.lane << 24 | (uint32_t)(uint8_t)s.pitch << 16 | (uint32_t)(uint8_t)s.slice << 8 | (uint32_t)(s.vel01 * 127.0f + 0.5f));
        return 0;
    }
    void noteOff(int, int32_t, int) override {}
};
Notes notesOf(const Project& from) {
    Notes out;
    for (int g = from.rowLen ? -1 : 0; g < (from.rowLen ? 0 : kGrounds); ++g) {
        static Project pj;   // (a song that plays moves its own values)
        pj = from;
        const std::unique_ptr<Transport> tp(new Transport);
        const std::unique_ptr<Sequencer> seq(new Sequencer(pj, *tp, out));
        if (g < 0) { tp->songPlaying = 1; tp->startRow = 0; }
        else tp->pat = (uint8_t)g;
        tp->playing = 1;
        const int steps = (g < 0 ? 24 : 2 * from.grounds[g].bars) * cap::kStepsPerBar;
        for (int b = 0; b < 200000 && tp->playing && tp->gstep < steps; ++b) seq->process(256, (uint32_t)b * 6);
    }
    return out;
}

// Two songs byte by byte in memory, so a value no file holds is missed too; but what the device works out by itself,
// letters past a name's end and a kit's name no slot plays on
bool sameSong(const Project& a, const Project& b, std::string& where) {
    static Project x, y;
    x = a; y = b;
    for (Project* p : {&x, &y}) {
        p->idle = p->ampHeld = 0;
        memset(p->loops, 0, sizeof p->loops);
        const size_t n = strnlen(p->name, sizeof p->name);
        memset(p->name + n, 0, sizeof p->name - n);
        for (int i = 0; i < cap::kRowKits; ++i) if (!rowKitUsed(*p, i)) memset(p->rowKits[i], 0, sizeof p->rowKits[i]);
    }
    const uint8_t *s = (const uint8_t*)&x, *t = (const uint8_t*)&y;
    for (size_t i = 0; i < sizeof(Project); ++i) if (s[i] != t[i]) {
        const size_t g = offsetof(Project, grounds);
        where = i >= g && i < offsetof(Project, slices) ? "Ground " + std::to_string((i - g) / sizeof(Ground) + 1) + " byte " + std::to_string((i - g) % sizeof(Ground)) : "byte " + std::to_string(i);
        where += ": " + std::to_string(s[i]) + ", " + std::to_string(t[i]);
        return false;
    }
    return true;
}

void sameAgain(const std::string& name, const Project& pj, const SampleLib* lib) {
    static Project once, twice;
    const Bytes a = fileOf(pj, lib);
    ok(load(a, once, lib), name + ": saved, it opens");
    const Bytes b = fileOf(once, lib);
    ok(a == b, name + ": saved, opened and saved again it is the same file");
    std::string where;
    const bool same = sameSong(pj, once, where);
    ok(same, name + ": saved and opened, the song is the one that was there: " + where);
    ok(load(b, twice, lib) && !memcmp(&once, &twice, sizeof once), name + ": and the same song");
}

void savedSince(const SampleLib* lib) {
    const std::string dir = std::string(DBOY_STORAGE_FIXTURES) + "/since/";
    std::vector<std::string> lines;
    char name[32];
    unsigned hash;
    int n;
    FILE* f = fopen((dir + "notes.txt").c_str(), "r");
    ok(f != nullptr, "notes.txt is there");
    if (!f) return;
    std::string out;
    char line[256];
    int songs = 0;
    static Project pj;
    while (fgets(line, sizeof line, f)) {
        if (line[0] == '#' || sscanf(line, "%31s %d %x", name, &n, &hash) != 3) { out += line; continue; }
        ++songs;
        std::ifstream in(dir + name + ".nmpj", std::ios::binary);
        const Bytes file(std::istreambuf_iterator<char>(in), {});
        ok(load(file, pj, lib), std::string(name) + "'s song opens");
        const Notes now = notesOf(pj);
        if (!getenv("DBOY_UPDATE_GOLDEN"))
            ok(now.n == n && now.hash == hash, std::string("the song ") + name + " saved plays the notes it played there (" + std::to_string(n) + " then, " + std::to_string(now.n) + " now)");
        char t[80];
        snprintf(t, sizeof t, "%s %d %08x\n", name, now.n, (unsigned)now.hash);
        out += t;
        sameAgain(std::string(name) + "'s song", pj, lib);
    }
    fclose(f);
    ok(songs >= 4, "every song in notes.txt was played");
    if (getenv("DBOY_UPDATE_GOLDEN") && (f = fopen((dir + "notes.txt").c_str(), "w"))) { fputs(out.c_str(), f); fclose(f); }
}

struct Session {
    Rig r;
    std::mt19937 rng;
    std::string at;
    std::vector<std::string> done;
    Bytes slots[3];
    int kept = 0, copied = 0, kits = 0, saved = 0, loaded = 0, effects = 0, moved = 0;

    explicit Session(uint32_t seed) : rng(seed) {
        static Kit staged, home;
        r.tp.kit.staged = &staged;
        r.tp.songKit.home = &home;
        r.sv.lib = r.lib;   // (a save names its samples)
        r.sv.withKits();
        for (const char* name : {"ATTIC", "BELFRY"}) {   // two of the card's kits
            Kit k;
            kitOf(*r.pj, name, k);
            k.sounds[0].colour[engines::colour::LEVEL] = name[0] == 'A' ? -70 : -90;
            *r.sv.kitBank.next() = k;
            r.sv.kitBank.add();
        }
        for (int i = 0; i < 3; ++i) {
            dealDemo(*r.pj);
            r.pj->bpm = (uint16_t)(90 + 10 * i);
            snprintf(r.pj->name, sizeof r.pj->name, "SONG %d", i + 1);
            r.sv.saveSlot(i, *r.pj);
            slots[i] = r.sv.card[i];
        }
        r.ui->startedOn({(int16_t)2, false});
        r.ui->undoing().start();
        rest();
    }
    int one(int n) { return (int)(rng() % (uint32_t)n); }
    void rest() { for (int i = 0; i < 60; ++i) { r.sv.now += 20; r.ui->tick(); } }
    Bytes song() {
        static Project clean;
        copyClean(*r.pj, r.tp, r.sv, clean);
        return fileOf(clean, r.lib);
    }
    void sure(Key k, bool shift) {   // pressed, and again where it asks
        for (int i = 0; i < 2; ++i) {
            if (shift) r.shiftKey(k); else r.key(k);
            if (!r.ui->asking()) return;
            r.sv.now += 500;
        }
    }
    int toSlot() {
        if (r.ui->mode() != Mode::ProjectM) r.key(Key::File);
        const int s = one(3);
        toRow(*r.ui, s);
        return s;
    }
    void aLane() {   // picked, without its sound
        const int l = one(kLanes);
        r.ui->keyDown(Key::Shift); r.ui->layerDown(l); r.ui->layerUp(l); r.ui->keyUp(Key::Shift);
    }
    void fail(const std::string& what) {
        std::string how;
        for (const std::string& d : done) how += d + ", ";
        ok(false, at + ": " + what + " (" + how + ")");
    }
    void step() {
        const int what = one(10);
        const Bytes before = song();
        r.key(Key::Lane);   // HOME
        switch (what) {
            case 0: {   // SAVE
                const int s = toSlot();
                done.push_back("SAVE " + std::to_string(s + 1));
                sure(Key::Ok, true);
                slots[s] = r.sv.card[s];
                static Project back;
                if (!load(slots[s], back, r.lib) ) fail("what was saved does not open");
                if (fileOf(back, r.lib) != song()) fail("what was saved is not the song: " + parts(fileOf(back, r.lib), song()));
                static Project clean;
                copyClean(*r.pj, r.tp, r.sv, clean);
                std::string where;
                if (!sameSong(clean, back, where)) fail("a save lost something: " + where);
                ++saved;
                break;
            }
            case 1: {   // another song
                const int s = toSlot();
                done.push_back("LOAD " + std::to_string(s + 1));
                // the song that goes leaves its changes on its own tape; the one that comes has its own, but from that very song changed the save comes back
                const int from = r.ui->loadedSlot();
                const bool edited = r.ui->edited(), left = r.sv.hasLeft(s, r.sv.saveOf(s)) && !(edited && from == s);
                const Bytes was = left ? Bytes(r.sv.left[s].begin() + 4, r.sv.left[s].end()) : slots[s];
                const Bytes tapeHad = from >= 0 && r.sv.hasLeft(from, r.sv.saveOf(from)) ? r.sv.left[from] : Bytes();   // (as it was left before)
                sure(Key::Ok, false);
                static Project back;
                if (edited && from >= 0) {
                    if (!r.sv.hasLeft(from, r.sv.saveOf(from))) fail("the song left has no changes on its tape");
                    else {
                        load(Bytes(r.sv.left[from].begin() + 4, r.sv.left[from].end()), back, r.lib);
                        // (one that came of the saved song does not go over the changes that were there: test_song_change.cpp has when)
                        if (fileOf(back, r.lib) != before && r.sv.left[from] != tapeHad) fail("the changes on its tape are not what was left: " + parts(fileOf(back, r.lib), before));
                    }
                }
                load(was, back, r.lib);
                if (song() != fileOf(back, r.lib)) fail("the slot did not give back what was saved in it: " + parts(fileOf(back, r.lib), song()));
                ++loaded;
                break;
            }
            case 2: {   // a lane's steps kept as a phrase of the song
                done.push_back("KEEP");
                aLane();
                r.key(Key::Osc2);
                r.ui->keyDown(Key::Add); r.sv.now += 400; r.key(Key::Ok); r.ui->keyUp(Key::Add);
                kept += song() != before;
                break;
            }
            case 3: {   // a Ground, copied into another (and into another song)
                done.push_back("COPY");
                r.tp.pat = (uint8_t)one(4);
                r.shiftKey(Key::Copy);
                if (one(2)) { const int s = toSlot(); sure(Key::Ok, false); done.push_back("to " + std::to_string(s + 1)); r.key(Key::Lane); }
                r.tp.pat = (uint8_t)one(4);
                r.shiftKey(Key::Paste);
                copied += song() != before;
                break;
            }
            case 4: {   // a slot of the song on a kit
                done.push_back("KIT IN SLOT");
                r.shiftKey(Key::Lane);   // (SONG)
                if (!r.pj->rowLen) for (int i = 0; i < 3; ++i) r.key(Key::Ok);
                r.ui->turn(4, one(2) ? 60 : -(1 + one(4)));
                for (int i = 0; i < 40 && one(12); ++i) r.ui->turn(4, 1);
                kits += r.pj->rowKits[0][0] != 0;
                break;
            }
            case 5: done.push_back("KNOB"); r.ui->turn(one(8), one(9) - 4); break;
            case 6: done.push_back("UNDO"); sure(Key::SongK, false); break;
            case 7: {   // an effect in one of a lane's places, its values, its place in the chain
                done.push_back("EFFECT");
                aLane();
                r.key(Key::ModK);
                for (int i = one(cap::kLaneFx); i > 0; --i) r.key(Key::Right);
                if (!r.ui->slotPages().choosing()) r.key(Key::Spare);
                r.ui->turn(0, one(2) ? 1 + one(5) : -1 - one(5));
                rest();
                for (int i = 1; i < 4; ++i) if (one(2)) { r.ui->turn(i, one(5) - 2); rest(); }   // count-ok: MODEL, PRESET, PLACE
                if (!r.ui->slotPages().choosing() || r.ui->slotPages().desc()) r.key(Key::Ok);
                for (int i = 0; i < 8; ++i) if (one(2)) r.ui->turn(i, one(41) - 20);   // count-ok: the knobs
                if (!one(4)) r.key(Key::Ok);
                effects += song() != before;
                break;
            }
            case 8: {   // a mover on one of its values, or on the sound
                done.push_back("MOVER");
                aLane();
                r.key(Key::Amp);
                r.ui->turn(one(4), one(61) - 30);   // count-ok: the four depths
                r.key(Key::Right);
                r.ui->turn(0, one(2) ? 60 : one(30));
                r.ui->turn(3, one(18));   // count-ok: a pattern's place
                r.ui->turn(1, one(61) - 30);
                moved += song() != before;
                break;
            }
            default: done.push_back("REDO"); sure(Key::SongK, true); break;
        }
        rest();
    }
    void play(int steps) {
        const Bytes first = song();
        for (int i = 0; i < steps; ++i) step();
        r.key(Key::Lane);
        rest();
        sameAgain(at, *r.pj, r.lib);
        const auto& u = r.ui->undoing();
        while (u.redos()) { const int was = u.redos(); sure(Key::SongK, true); rest(); if (u.redos() >= was) { fail("REDO stopped"); return; } }
        const Bytes top = song();
        const int all = u.undos();
        while (u.undos()) { const int was = u.undos(); sure(Key::SongK, false); rest(); if (u.undos() >= was) { fail("UNDO stopped"); return; } }
        if (u.redos() != all) fail(std::to_string(all) + " UNDOs left " + std::to_string(u.redos()) + " REDOs");
        if (song() != first) fail("UNDO all the way is not the first song: " + parts(first, song()));
        for (int i = 0; i < all; ++i) { sure(Key::SongK, true); rest(); }
        if (song() != top) fail("REDO all the way is not the last song: " + parts(top, song()));
        for (int i = 0; i < 3; ++i) if (r.sv.card[i] != slots[i]) fail("slot " + std::to_string(i + 1) + " changed by itself");
    }
};
// Two slots on two kits, then the second slot on the first one's: the name nothing plays on any more is not in the file
void kitLetGo(const SampleLib* lib) {
    static Project pj;
    makeDemo(pj);
    for (int i = 0; i < 2; ++i) rowSlotInsert(pj, i, i);
    ok(rowKitSet(pj, 0, "ATTIC") && rowKitSet(pj, 1, "BELFRY") && rowKitSet(pj, 1, "ATTIC") && pj.row[1].kit == pj.row[0].kit, "two slots on one kit");
    sameAgain("a song that let a kit go", pj, lib);
}

// As many effects as a song holds, a mover on a value of each and a move of each in the song's row: all of it is in the file
void fullOfEffects(const SampleLib* lib) {
    static Project pj;
    makeDemo(pj);
    pj.rowLen = 0;
    pj.moves.n = 0;
    rowSlotInsert(pj, 0, 0);
    int n = 0;
    for (int i = 0; i < cap::kLaneFxRunning; ++i) {
        const int lane = i / cap::kLaneFx, record = i % cap::kLaneFx;
        const fx::lane::EffectDesc& d = *fx::lane::at(i % fx::lane::count());
        fx::lane::Record r;
        r.effect = d.id;
        fx::lane::defaults(d, r.v);
        r.v[fx::lane::WET] = (int16_t)(100 + i);
        if (!laneEffectFits(pj, lane, record)) continue;
        putLaneEffect(pj, lane, record, r);
        Mover& m = pj.sounds[lane].movers[record];
        m.target = slotTarget(record, 0);
        m.depth = (int16_t)(300 + i);
        SongMove& w = pj.moves.v[pj.moves.n++];
        w = SongMove{};
        w.unit = d.id; w.kind = MoveKind::Slot; w.index = (uint8_t)(record * kSlotStride); w.at = (uint8_t)lane;   // its WET
        w.step = (uint16_t)i; w.value = (int16_t)(500 + i);
        ++n;
    }
    movesSort(pj.moves.v, pj.moves.n);
    ok(n > 6, std::to_string(n) + " effects in one song");   // count-ok: more than two lanes' worth
    sameAgain("a song full of effects", pj, lib);
}
}  // namespace

int main(int argc, char** argv) {
    Rig base;
    savedSince(base.lib);
    kitLetGo(base.lib);
    fullOfEffects(base.lib);
    static Project pj;
    for (int i = 0; i < kFactoryProjects; ++i) { makeFactoryProject(i, pj); sameAgain(factoryProjectName(i), pj, base.lib); }
    const uint32_t seed = argc > 1 ? (uint32_t)atoi(argv[1]) : 1;
    const int sessions = argc > 2 ? atoi(argv[2]) : 12;
    int kept = 0, copied = 0, kits = 0, saved = 0, loaded = 0, effects = 0, moved = 0;
    for (uint32_t s = seed; s < seed + (uint32_t)sessions; ++s) {
        Session x(s);
        x.at = "session " + std::to_string(s);
        x.play(24);
        kept += x.kept; copied += x.copied; kits += x.kits; saved += x.saved; loaded += x.loaded; effects += x.effects; moved += x.moved;
    }
    ok(kept && copied && kits && saved && loaded && effects && moved, "the sessions reached everything");
    printf("%d saves, %d loads, %d kept, %d copied, %d kits, %d effects, %d movers; %d checks, %d failed\n", saved, loaded, kept, copied, kits, effects, moved, checks, fails);
    return fails ? 1 : 0;
}
