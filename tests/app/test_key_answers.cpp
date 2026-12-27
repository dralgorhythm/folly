// Every press and every turn is answered, and the key table (app/KeyMap.h: the manual's key map and the SHIFT map on screen) tells the truth.
// Each case is played on two panels alike but for the input, so whatever differs between their pictures is the answer. On every page and face,
// stopped and playing: each key, plain and with SHIFT, changes the picture; SHIFT + a key does something else than the key exactly where the table
// has a row for it; each held key shows it is held; each knob moves its picture one way and back, or says why it can't.
// (Ergonomics review, 2026-12-21: 26 key names in docs were wrong because nothing compared the words with the keys.)
// Run: ctest --test-dir tests/build -R key_answers
#include <memory>

#include "ScreenStates.h"
#include "app/KeyMap.h"

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c && ++fails <= 60) printf("FAIL %s\n", m.c_str());
}

namespace {

using keymap::How;
using keymap::Where;

std::string look(Rig& r) {   // the picture, as its list of shapes and texts
    static uint8_t arena[192 * 1024];
    memset(arena, 0, sizeof(arena));
    gfx::Canvas cv(arena, sizeof(arena));
    r.ui->settle();
    gfx::drawScreen(cv, *r.ui);
    return std::string((const char*)arena, cv.used());
}

// What a key did: the song, the table, and where the panel is
std::string did(Rig& r) {
    std::string s((const char*)r.pj, sizeof(Project));
    memset(&s[offsetof(Project, loops)], 0, sizeof(r.pj->loops));   // (worked out by the device)
    for (int i = 0; i < kTableSlots; ++i) s += " " + std::to_string(r.tp.cards.idAt((CardSlot)i));   // (not its bytes: the gaps between its fields hold anything)
    for (int v : {(int)r.tp.cards.muted, (int)r.tp.cards.unmuted, (int)r.tp.cards.replays, (int)r.ui->cursor(), (int)r.ui->mode(), (int)r.ui->wholeMix(), (int)r.ui->onWires(), r.ui->page(), r.ui->sel(), r.ui->face(), (int)r.tp.pat, (int)r.tp.nextPat, (int)r.tp.playing, (int)r.tp.solo}) s += " " + std::to_string(v);
    return s;
}
std::string said(Rig& r) { return r.ui->toast() ? r.ui->toast() : ""; }

constexpr int kLane = 3;       // the lane picked: not an end of the row, so up and down both move
constexpr int kOther = 1;      // the lane key pressed (a card in the hand too)
constexpr int kLaneKey = (int)Key::Count;

struct Spot { Place place; int face; bool playing; int lane = kLane; };

void pass(Rig& r, uint32_t ms) { r.sv.now += ms; r.ui->tick(); }

bool open(Rig& r, const Spot& at) {
    dealDemo(*r.pj);
    r.sv.readsWork = false;
    handDeal(r);
    if (at.place == Place::Deck && at.face >= 1) for (int i = 0; i < 2; ++i) rowSlotInsert(*r.pj, i, i);   // (a song to act on; an empty one: ctest take)
    if (at.place == Place::Deck && at.face == 2) rowEventAdd(*r.pj, 0, 4, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 1, 0, 1});   // (and a change in it)
    if (at.place == Place::Fx) for (int i = 0; i < cap::kLaneFx; ++i) r.holds(at.lane, i, fx::lane::at(i)->id);   // (an effect in each place)
    r.sv.saveSlot(0, *r.pj);
    r.ui->startedOn({(int16_t)0, false});
    pass(r, 10);
    r.ui->keyDown(Key::Shift); r.ui->layerDown(at.lane); r.ui->layerUp(at.lane); r.ui->keyUp(Key::Shift);
    if (at.playing) r.play(8);
    const bool there = r.openFace(viewOf(at.place), at.face);
    pass(r, 3000);   // past what opening it said
    return there;
}

void down(Rig& r, int k) { if (k == kLaneKey) r.ui->layerDown(kOther); else r.ui->keyDown((Key)k); }
void up(Rig& r, int k) { if (k == kLaneKey) r.ui->layerUp(kOther); else r.ui->keyUp((Key)k); }

std::string words(int k) { return k == kLaneKey ? "a lane key" : keymap::capRow((Key)k)->words; }
std::string words(const Spot& s) { return std::string(viewOf(s.place).name) + " " + std::to_string(s.face + 1) + (s.playing ? ", playing" : ", stopped") + ", lane " + std::to_string(s.lane + 1) + ": "; }

// Nothing to answer: the picture already shows that it is so
bool already(const Spot& s, int k) {
    if (k == (int)Key::Lane) return s.place == Place::Home;
    if (k == (int)Key::Stop) return !s.playing;
    if (k == (int)Key::Up) return s.place == Place::File || s.place == Place::Deck;   // the top of a list
    return false;
}

// Whether the table has a row for the key here: this page's, or the wider set's it belongs to; `anywhere` counts too
bool rowAt(Where here, int k, bool shift, bool anywhere) {
    for (Where w = here;; w = keymap::wider(w)) {
        if (w == Where::Any && !anywhere) return false;
        for (const keymap::Gesture& g : keymap::kGestures)
            if ((int)g.key == k && g.where == w && (shift ? g.how == How::Shift : g.how == How::Tap || g.how == How::Twice)) return true;
        if (w == Where::Any) return false;
    }
}

struct Knob { std::string value; float bar; bool fixed; };
Knob knob(Rig& r, int e) {
    Cell c[8];
    r.ui->settle();
    r.ui->cells(c);
    return {std::string(c[e].label.c_str()) + " " + c[e].value.c_str() + " " + c[e].dest.c_str() + " " + std::to_string(c[e].bar), c[e].bar, c[e].dis || c[e].ro};
}
// A place in a list that is its last ("16/16"), or its only one: the panel says so already.
bool atEnd(const std::string& v) {
    const size_t at = v.find('/');
    if (at == std::string::npos) return false;
    const size_t from = v.rfind(' ', at) + 1;
    return atoi(v.c_str() + from) == atoi(v.c_str() + at + 1);
}
// The host holds the engines' own sounds alone, so a drum's list on SOUNDS is one or two long: as bright and as long as each other, nothing moves.
bool shortList(const std::string& v) { return v.find("/1 ") != std::string::npos || v.find("/2 ") != std::string::npos; }

// The page of the key map that a face is on: everything's pages are MIX's, whichever key they stand behind
Where whereOf(Place place, int face) {
    Rig r;
    open(r, {place, face, false});
    return keymap::whereAt(r.ui->place(), r.ui->mapFace());
}

void keys(Place place, int face) {
    const Where here = whereOf(place, face);
    for (int k = 0; k <= kLaneKey; ++k) {
        if (k == (int)Key::Shift) continue;
        bool other = false;   // SHIFT + the key is something else, stopped or playing
        for (bool playing : {false, true}) {
            const Spot s{place, face, playing};
            Rig still;
            open(still, s);
            const std::string idleNow = look(still);
            pass(still, 60);
            const std::string idle = look(still);
            std::string act[2], say[2];   // plain, SHIFT
            for (int sh = 0; sh < 2; ++sh) {
                Rig r;
                open(r, s);
                if (sh) r.ui->keyDown(Key::Shift);
                down(r, k);
                const bool held = look(r) != idleNow;
                up(r, k);
                if (sh) r.ui->keyUp(Key::Shift);
                pass(r, 60);
                act[sh] = did(r);
                say[sh] = said(r);
                ok(held || look(r) != idle || already(s, k) || (k == (int)Key::Down && s.place == Place::File && atEnd(knob(still, 4).value)), words(s) + (sh ? "SHIFT + " : "") + words(k) + " says nothing");
            }
            other = other || act[0] != act[1] || say[0] != say[1];
            ok(act[0] == act[1] || act[1] == did(still) || rowAt(here, k, true, true), words(s) + "SHIFT + " + words(k) + " is not in app/KeyMap.h");   // (a refusal needs no row)
        }
        if (k == (int)Key::Osc2) continue;   // (KEYS on every page; where no sound of a lane is on show it is NOTES that has them, as the key alone does)
        if (place == Place::Notes && (k == (int)Key::Left || k == (int)Key::Right)) continue;   // (with no hit picked both pick the first: ctest house_keys has the steps between hits)
        if (k == (int)Key::Glob || (k == kLaneKey && place == Place::Home)) continue;   // (SHIFT is for the lane key pressed with it; a lane played or silent is ctest app's)
        ok(other || !keymap::shiftRow(k == kLaneKey ? keymap::kLaneKeys : (Key)k, here),
           std::string(viewOf(place).name) + " " + std::to_string(face + 1) + ": the SHIFT map names SHIFT + " + words(k) + ", and it does what the key alone does");
    }
}

// A key one page answers in its own way has that page's row, and where the key's usual name would be wrong there, a name of its own: else the
// key map says it does what it does anywhere (it said LANE UP on every list, and STEP BACK where SHIFT + an arrow picked a lane: 2026-12-22)
void ownKeys(Place place, int face, int lane) {
    const Where here = whereOf(place, face);
    const Spot s{place, face, false, lane};
    for (int k = 0; k < kLaneKey; ++k) {
        if (place == Place::Home && (k == (int)Key::Up || k == (int)Key::Down || k == (int)Key::Lane)) continue;   // (HOME's own, and the same as anywhere)
        for (bool shift : {false, true}) {
            Rig r;
            open(r, s);
            if (shift) r.ui->keyDown(Key::Shift);
            if (!shift && (k == (int)Key::Copy || k == (int)Key::Paste)) continue;   // (alone they are the lane, on every page; the page's own with three bars)
            if (!shift && k == (int)Key::Clear) {   // (nor the small ring: what it takes there has a row that says three bars)
                r.ui->keyDown(Key::Clear);
                bool row = !r.ui->verbMarks();
                for (Where w = here; w != Where::Any; w = keymap::wider(w))
                    for (const keymap::Gesture& g : keymap::kGestures) row = row || (g.key == Key::Clear && g.where == w && g.how == How::Hold);
                ok(row, words(s) + "the small ring held with three bars takes something, and has no row in app/KeyMap.h");
                continue;
            }
            if (!r.ui->pageKey((Key)k)) continue;
            const bool arrow = k == (int)Key::Up || k == (int)Key::Down || k == (int)Key::Left || k == (int)Key::Right;
            if (shift && !rowAt(here, k, true, false)) {   // (SHIFT makes no difference: the plain row is the answer)
                ok(rowAt(here, k, false, false), words(s) + "SHIFT + " + words(k) + " is the page's own, and has no row in app/KeyMap.h");
                continue;
            }
            ok(rowAt(here, k, shift, false), words(s) + words(k) + " is the page's own, and has no row in app/KeyMap.h");
            if (!shift && arrow) ok(keymap::nameOn((Key)k, here) != keymap::nameOf((Key)k), words(s) + "the map calls " + words(k) + " what it is elsewhere");
        }
    }
}

// (The capsule lights under any turn: that is not an answer. The value moves, or the panel says why not.)
void knobs(const Spot& s) {
    for (int e = 0; e < 8; ++e) {
        bool answers = false;
        for (int d : {-4, 4}) {
            Rig r;
            open(r, s);
            const Knob was = knob(r, e);
            r.ui->turn(e, d);
            const Knob now = knob(r, e);
            answers = answers || now.value != was.value || !said(r).empty() || shortList(was.value);
            if (was.bar >= 0 && now.bar >= 0 && !was.fixed && was.value.rfind("ROTATE ", 0))   // (ROTATE goes round: back from 0 is the last step)
                ok(d < 0 ? now.bar <= was.bar : now.bar >= was.bar, words(s) + "knob " + std::to_string(e + 1) + " runs backwards: " + was.value + " to " + now.value);
        }
        ok(answers, words(s) + "knob " + std::to_string(e + 1) + " says nothing");
    }
}

// What a gesture left going shows for as long as it is heard, on every page: not only while it waits, or in the message as it lands (design review
// 2026-12-22, findings 2 and 4). Two bars on, with the message gone, the page still differs from one where nothing was done.
struct Left { const char* what; void (*start)(Rig&); };
void card(Rig& r, int lane) { r.ui->keyDown(Key::Glob); r.ui->layerDown(lane); r.ui->layerUp(lane); r.ui->keyUp(Key::Glob); }
void latch(Rig& r, bool b) {
    r.ui->keyDown(Key::ModK);
    if (b) r.ui->keyDown(Key::Shift);
    for (int i = 0; i < 2; ++i) { r.ui->layerDown(kOther); r.ui->layerUp(kOther); }
    if (b) r.ui->keyUp(Key::Shift);
    r.ui->keyUp(Key::ModK);
}
const Left kLeft[] = {
    {"a card on the table", [](Rig& r) { card(r, 1); }},   // Nothing on the One: it stays
    {"a lane thrown into slot A", [](Rig& r) { latch(r, false); }},
    {"a lane thrown into slot B", [](Rig& r) { latch(r, true); }},
    {"FILL held", [](Rig& r) { r.ui->keyDown(Key::Fill); }},
    {"SHIFT + FILL held", [](Rig& r) { r.ui->keyDown(Key::Shift); r.ui->keyDown(Key::Fill); r.ui->keyUp(Key::Shift); }},
    {"a lane muted", [](Rig& r) { r.muteKeys({kOther}); }},
};
void stays(Place place, int face) {
    constexpr int kTwoBars = 2 * 900 + 40;   // audio blocks, at the demo's 100 BPM
    const Spot s{place, face, true};
    auto after = [&](const Left* g) {
        Rig r;
        open(r, s);
        if (g) g->start(r);
        r.play(kTwoBars);
        ok(!r.ui->toast(), words(s) + (g ? g->what : "nothing") + ": the message is still up, so the check says nothing");
        return look(r);
    };
    const std::string still = after(nullptr);
    for (const Left& g : kLeft) ok(after(&g) != still, words(s) + g.what + " can be heard and not seen");
}

// An answer is one change of the picture, not a flicker on the way to it (rows F1 to F5 of the release review; found by filming every page).
void steady() {
    UiFrameState f;
    {   // a list knob turned fast: the number at once, the whole picture no more than about seven times a second
        Rig r;
        r.engine(core::unit::Metal, Key::Flt1, 0);
        const auto drawn = [&] { r.ui->frame(f); return f.late == 0 ? f.lateValue : (int)r.pj->sounds[3].params[0]; };
        int changes = 0, last = drawn();
        const int from = last;
        for (int ms = 0; ms < 480; ++ms) {
            if (ms % 40 == 0) {
                r.ui->turn(0, ms / 40 % 2 ? -1 : 1);
                ok(r.pj->sounds[3].params[0] == (ms / 40 % 2 ? from : from + 1), "the sound follows every click");
                if (!ms) ok(drawn() == from + 1, "one click shows at once");
            }
            pass(r, 1);
            if (const int now = drawn(); now != last) { ++changes; last = now; }
        }
        ok(changes >= 1 && changes <= 5, "SET turned 25 clicks a second changed its picture " + std::to_string(changes) + " times in half a second");
        r.ui->turn(0, 1);
        r.ui->turn(0, 1);
        pass(r, 200);
        ok(drawn() == r.pj->sounds[3].params[0], "at rest the picture is the value");
        r.ui->turn(0, -1);
        r.ui->turn(0, -1);
        r.key(Key::Flt2);
        r.ui->frame(f);
        ok(f.late < 0, "another page doesn't wait for this one's knob");
    }
    {   // the panel map comes and goes in parts, and a key that ends it leaves nothing behind
        Rig r;
        r.ui->keyDown(Key::Shift);
        pass(r, 400);
        for (int want = 1; want <= kShiftMapParts; ++want) { r.ui->frame(f); ok(f.shiftMap == want, "the map's part " + std::to_string(want)); pass(r, 40); }
        r.ui->keyUp(Key::Shift);
        for (int want = kShiftMapParts - 1; want >= 0; --want) { pass(r, 40); r.ui->frame(f); ok(f.shiftMap == want, "the map going, to " + std::to_string(want)); }
    }
    {   // a step tapped off: its knobs go dark once
        Rig r;
        r.stepNext();
        setSource(r.pj->grounds[r.tp.pat].lanes[0], SRC_STEPS);
        setStepOn(r.st(0, 2), true);
        setStepOn(r.st(0, 3), false);
        r.ui->layerDown(2); pass(r, 400); r.ui->layerUp(2);   // (held a while: the knobs are the step's)
        const auto dim = [&] { r.ui->frame(f); return f.cells[0].idle; };
        ok(!dim(), "a step that plays: lit"); r.key(Key::Ok); ok(dim(), "three bars take it off: dark");
        r.ui->layerDown(3); ok(!dim(), "a dark step's key down: lit"); r.ui->layerUp(3); ok(!dim(), "and lit after it");
        r.ui->layerDown(3); pass(r, 400); ok(!dim(), "held, it is that step's own knobs"); r.ui->layerUp(3);
    }
    {   // a world's setting is named at rest, not on the way past it
        Rig r;
        makeDemo(*r.pj);
        r.ui->layerDown(3); r.ui->layerUp(3);
        r.key(Key::Osc1);
        pass(r, 2000);
        ok(!r.ui->worldTurning(), "nothing turns");
        r.ui->turn(1, 1);
        ok(!r.ui->worldTurning(), "PART is the lane's: the preset keeps its name");
        r.ui->turn(7, 1);
        ok(r.ui->worldTurning(), "the World's last knob turns");
        const uint32_t was = r.ui->revision();
        pass(r, 700);
        ok(!r.ui->worldTurning() && r.ui->revision() != was, "at rest again, and drawn again to say so");
    }
}

}  // namespace

int main() {
    shippedPresets();
    steady();
    for (int p = 0; p < (int)Place::Count; ++p) {
        if ((Place)p == Place::Rec) continue;   // (the recorder is the device's: here REC only waits)
        for (int f = 0; f < 2 * kFacesPerKey; ++f) {
            if ((Place)p == Place::Info && (f == HarmonyMode::FINDS || f == HarmonyMode::CREDITS)) continue;   // (FINDS and CREDITS: + and - do nothing there yet, and say nothing)
            { Rig r; if (!open(r, {(Place)p, f, false})) break; }
            keys((Place)p, f);
            for (int l = 0; l < kLanes; ++l) ownKeys((Place)p, f, l);
            stays((Place)p, f);
            for (int l = 0; l < kLanes; ++l)
                for (bool playing : {false, true}) knobs({(Place)p, f, playing, l});
        }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
