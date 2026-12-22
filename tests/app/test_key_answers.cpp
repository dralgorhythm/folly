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
    s.append((const char*)&r.tp.cards, sizeof(r.tp.cards));
    for (int v : {(int)r.ui->mode(), r.ui->page(), r.ui->sel(), r.ui->face(), (int)r.tp.pat, (int)r.tp.nextPat, (int)r.tp.playing, (int)r.tp.solo}) s += " " + std::to_string(v);
    return s;
}
std::string said(Rig& r) { return r.ui->toast() ? r.ui->toast() : ""; }

constexpr int kLane = 3;       // the lane picked: not an end of the row, so up and down both move
constexpr int kOther = 1;      // the lane key pressed (a card in the hand too)
constexpr int kLaneKey = (int)Key::Count;

struct Spot { Place place; int face; bool playing; int lane = kLane; };

void pass(Rig& r, uint32_t ms) { r.sv.now += ms; r.ui->tick(); }

void open(Rig& r, const Spot& at) {
    makeDemo(*r.pj);
    handDeal(r);
    if (at.place == Place::Deck && at.face >= 1) for (int i = 0; i < 2; ++i) rowSlotInsert(*r.pj, i, i);   // (a song to act on; an empty one: ctest take)
    if (at.place == Place::Deck && at.face == 2) rowEventAdd(*r.pj, 0, 4, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 1, 0, 1});   // (and a change in it)
    r.sv.saveSlot(0, *r.pj);
    r.ui->startedOn({(int16_t)0, false});
    pass(r, 10);
    r.ui->keyDown(Key::Shift); r.ui->layerDown(at.lane); r.ui->layerUp(at.lane); r.ui->keyUp(Key::Shift);
    if (at.playing) r.play(8);
    if (at.place != Place::Home) r.key(viewOf(at.place).key);
    for (int i = 0; i < at.face; ++i) r.key(Key::Right);
    pass(r, 3000);   // past what opening it said
}

void down(Rig& r, int k) { if (k == kLaneKey) r.ui->layerDown(kOther); else r.ui->keyDown((Key)k); }
void up(Rig& r, int k) { if (k == kLaneKey) r.ui->layerUp(kOther); else r.ui->keyUp((Key)k); }

std::string words(int k) { return k == kLaneKey ? "a lane key" : keymap::capRow((Key)k)->words; }
std::string words(const Spot& s) { return std::string(viewOf(s.place).name) + " " + std::to_string(s.face + 1) + (s.playing ? ", playing" : ", stopped") + ", lane " + std::to_string(s.lane + 1) + ": "; }

// Nothing to answer: the picture already shows that it is so
bool already(const Spot& s, int k) {
    if (k == (int)Key::Lane) return s.place == Place::Home;
    if (k == (int)Key::Stop) return !s.playing;
    if (k == (int)Key::Up) return s.place == Place::File || s.place == Place::Deck || (s.place == Place::Info && s.face == 1);   // the top of a list
    return false;
}

// Whether the table has a SHIFT row for the key here
bool shiftRowAt(Where here, int k) {
    for (const keymap::Gesture& g : keymap::kGestures)
        if ((int)g.key == k && g.how == How::Shift && (g.where == Where::Any || g.where == here)) return true;
    return false;
}

void keys(Place place, int face) {
    const Where here = keymap::whereAt(place, face);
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
                ok(held || look(r) != idle || already(s, k), words(s) + (sh ? "SHIFT + " : "") + words(k) + " says nothing");
            }
            other = other || act[0] != act[1] || say[0] != say[1];
            ok(act[0] == act[1] || act[1] == did(still) || shiftRowAt(here, k), words(s) + "SHIFT + " + words(k) + " is not in app/KeyMap.h");   // (a refusal needs no row)
        }
        if (k == (int)Key::Spare || (k == kLaneKey && place == Place::Home)) continue;   // (SHIFT is for the lane key pressed with it; a lane played or silent is ctest app's)
        ok(other || !keymap::shiftRow(k == kLaneKey ? keymap::kLaneKeys : (Key)k, here),
           std::string(viewOf(place).name) + " " + std::to_string(face + 1) + ": the SHIFT map names SHIFT + " + words(k) + ", and it does what the key alone does");
    }
}

struct Knob { std::string value; float bar; bool fixed; };
Knob knob(Rig& r, int e) {
    Cell c[8];
    r.ui->settle();
    r.ui->cells(c);
    return {std::string(c[e].label.c_str()) + " " + c[e].value.c_str() + " " + c[e].dest.c_str() + " " + std::to_string(c[e].bar), c[e].bar, c[e].dis || c[e].ro};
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
            answers = answers || now.value != was.value || !said(r).empty();
            if (was.bar >= 0 && now.bar >= 0 && !was.fixed && was.value.rfind("ROTATE ", 0))   // (ROTATE goes round: back from 0 is the last step)
                ok(d < 0 ? now.bar <= was.bar : now.bar >= was.bar, words(s) + "knob " + std::to_string(e + 1) + " runs backwards: " + was.value + " to " + now.value);
        }
        ok(answers, words(s) + "knob " + std::to_string(e + 1) + " says nothing");
    }
}

}  // namespace

int main() {
    shippedPresets();
    for (int p = 0; p < (int)Place::Count; ++p) {
        if ((Place)p == Place::Rec) continue;   // (the recorder is the device's: here REC only waits)
        for (int f = 0; f < kFacesPerKey; ++f) {
            { Rig r; open(r, {(Place)p, 0, false}); if (f >= r.ui->faces()) break; }
            keys((Place)p, f);
            for (int l = 0; l < kLanes; ++l)
                for (bool playing : {false, true}) knobs({(Place)p, f, playing, l});
        }
    }
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
