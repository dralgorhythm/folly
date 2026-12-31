#pragma once
// The manual (web/manual/manual.md), played on the panel as someone reads it. Every line that names a key or a knob is
// read here in the manual's own order: Reader::at() goes on to it, and what follows presses the keys and turns the
// knobs it names, and looks at what the line promises. A line that is new, moved or gone stops here, so does a key or
// knob a line names that nothing here pressed, and so does a changed instrument. So a chapter and its play change
// together. And the other way round: a gesture the instrument has (KeyMap.h kGestures) that no chapter plays stops here
// too, unless web/manual/owed.txt lists it, so a feature cannot land without its line in the manual. Included by
// test_first_time.cpp, after its helpers (ok, toast, name, has).
#include <fstream>
#include <map>
#include <set>

#include "app/KeyMap.h"
#include "app/KitSwap.h"
#include "app/Learned.h"
#include "app/LedRules.h"
#include "app/NotesMark.h"
#include "app/Row.h"
#include "app/RowEdit.h"
#include "app/Slides.h"
#include "app/modes/Views.h"
#include "app/Workroom.h"
#include "engines/Live.h"
#include "midi/ControlMap.h"
#include "app/Deck.h"
#include "app/FxSettings.h"
#include "worlds/Switchyard.h"

namespace {

struct ManualLine {
    std::string words;   // as they are in the file
    std::vector<std::string> names;   // its {{key:..}} and {{knob:..}}, in order: "key:PLAY", "knob:HOME/TEMPO"
};
struct ManualChapter {
    std::string id;
    std::vector<ManualLine> lines;   // the ones that name something
    bool played = false;
};

std::vector<ManualChapter>& manual() {
    static std::vector<ManualChapter> all;
    if (!all.empty()) return all;
    std::ifstream in(DBOY_MANUAL);
    for (std::string line; std::getline(in, line);) {
        if (line.rfind("## ", 0) == 0) {
            all.push_back({line.substr(3, line.find(' ', 3) - 3), {}});
            continue;
        }
        ManualLine l{line, {}};
        for (const char* kind : {"{{key:", "{{knob:"})
            for (size_t a = line.find(kind); a != std::string::npos; a = line.find(kind, a + 2))
                l.names.push_back(line.substr(a + 2, line.find("}}", a) - a - 2));
        if (!l.names.empty() && !all.empty()) all.back().lines.push_back(l);
    }
    return all;
}

// The key the manual calls that: a page key by its page
Key keyCalled(const std::string& name) {
    for (int k = 0; k < (int)Key::Count; ++k) {
        const char* n = app::keymap::nameOf((Key)k);
        if (!n)
            if (const ViewRow* v = viewOfKey((Key)k)) n = v->name;
        if (n && name == n) return (Key)k;
    }
    ok(false, "no key is called " + name);
    return Key::Count;
}

// The gestures of the panel map that some chapter's play has made, by their row
std::set<int>& told() {
    static std::set<int> rows;
    return rows;
}
void tell(Key k, app::keymap::How how, app::keymap::Where here) {   // that page's rows, or the wider set's
    using namespace app::keymap;
    const auto mark = [&](Where w) {
        bool any = false;
        for (int i = 0; i < kGestureCount; ++i)
            if (kGestures[i].key == k && kGestures[i].how == how && kGestures[i].where == w) {
                told().insert(i);
                any = true;
            }
        return any;
    };
    for (Where w = here; !mark(w) && w != Where::Any; w = wider(w)) {}
}

// Somebody with the manual open at one chapter, and the instrument in front of them.
class Reader : public Rig {
   public:
    explicit Reader(const char* chapter) : id_(chapter) {
        for (ManualChapter& c : manual())
            if (c.id == chapter) ch_ = &c;
        ok(ch_ != nullptr, "the manual has a chapter " + id_);
        if (ch_) ch_->played = true;
        app::workroom();
        tp.kit.staged = &staged_;   // (as main() does at start-up)
        tp.songKit.home = &yours_;
        tp.song.other = &other_;
        wait(500);
    }
    ~Reader() {
        lineDone();
        if (ch_)
            ok(at_ == ch_->lines.size(),
               id_ + ": every line is played: " +
                   (at_ < ch_->lines.size() ? "not \"" + ch_->lines[at_].words.substr(0, 60) + "\"" : ""));
    }

    // On to the next line that names a key or a knob; `words` are some of it.
    void at(const char* words) {
        lineDone();
        done_.clear();
        const bool here = ch_ && at_ < ch_->lines.size() && ch_->lines[at_].words.find(words) != std::string::npos;
        ok(here,
           id_ + ": the manual goes on with \"" +
               (ch_ && at_ < ch_->lines.size() ? ch_->lines[at_].words.substr(0, 60) : "nothing") +
               "\"; played here: " + words);
        ++at_;
    }
    // A name in the line that cannot be tried here, and why.
    void not_here(const char* what, const char*) { done_.insert(what); }
    void is(bool c, const std::string& m) {
        ok(c, id_ + (at_ ? ", line " + std::to_string(at_) : "") + ": " + m + (c ? "" : "   [" + toast(*this) + "]"));
    }

    // ---- the hands
    void hold(const char* key) {
        const Key k = keyCalled(key);
        done_.insert(std::string("key:") + key);
        touched(k);
        from_[k] = here();
        held_[k] = sv.now;
        {
            const HeapSealed s;
            ui->keyDown(k);
        }
        rest(60);
    }
    void letGo(const char* key) {
        if (keyCalled(key) == Key::Spare) rest(app::feel::kTapMs);
        lift(key);
    }
    void lift(const char* key) {
        const Key k = keyCalled(key);
        // (a page borrowed: a gesture of the page it was held on)
        if (held_.count(k) && sv.now - held_[k] > 400) {
            tell(k, app::keymap::How::Hold, here());
            if (from_[k] != here()) tell(k, app::keymap::How::Hold, from_[k]);
        }
        held_.erase(k);
        {
            const HeapSealed s;
            ui->keyUp(k);
        }
        rest(60);
    }
    void press(const char* key) {
        hold(key);
        lift(key);
        rest(380);
    }
    void with(const char* held, const char* key) {
        hold(held);
        press(key);
        letGo(held);
    }
    void turned(const char* key) {
        const KeysAre to = keyCalled(key) == Key::Sub ? KeysAre::Steps
            : keyCalled(key) == Key::Osc2             ? KeysAre::Notes
                                                      : KeysAre::Chords;
        if (to != KeysAre::Chords && ui->mode() != (to == KeysAre::Steps ? Mode::Step : Mode::Notes)) open(key);
        if (ui->keysAre() != to) with("SHIFT", key);
        is(ui->keysAre() == to, std::string("SHIFT and ") + key + ": the lane keys are its");
    }
    // lane key 1 to 10
    void laneDown(int n) {
        touched(app::keymap::kLaneKeys);
        laneAt_ = sv.now;
        laneDown_ = true;
        const HeapSealed s;
        ui->layerDown(n - 1);
    }
    void laneUp(int n) {
        if (sv.now - laneAt_ > 400) tell(app::keymap::kLaneKeys, app::keymap::How::Hold, here());
        laneDown_ = false;
        const HeapSealed s;
        ui->layerUp(n - 1);
    }
    void lane(int n) {
        laneDown(n);
        rest(40);
        laneUp(n);
        rest(100);
    }
    // The knob the screen gives that name now, `d` clicks one at a time; what it says then.
    std::string turn(const char* label, int d) {
        done_.insert(std::string("knob:") + label);
        const int e = place(label);
        for (const auto& h : held_) tell(h.first, app::keymap::How::Hold, here());
        if (laneDown_) tell(app::keymap::kLaneKeys, app::keymap::How::Hold, here());
        if (e < 0) {
            is(false, std::string("a knob called ") + label + " on this page");
            return "";
        }
        for (int i = 0; i < abs(d); ++i) {
            const HeapSealed s;
            ui->turn(e, d > 0 ? 1 : -1);
        }
        return says(label);
    }
    std::string turnTo(const char* label, const char* value, int dir = 1) {   // until it says that
        const auto there = [&](const std::string& v) { return has(v, value); };
        std::string v = says(label);
        for (int i = 0; i < 200 && knob(label) && !there(v); ++i) v = turn(label, dir);
        is(there(v), std::string(label) + " can be turned to " + value + ": " + v);
        // the hand rests: a knob that waits for that (PATTERN) has taken it, and the page shows what it brought
        rest(200);
        return v;
    }
    std::string says(const char* label) { return place(label) < 0 ? "" : cells_[place(label)].value.c_str(); }
    // the word beside the knob's name
    std::string tagged(const char* label) { return place(label) < 0 ? "" : cells_[place(label)].tag.c_str(); }
    bool dim(const char* label) { return place(label) < 0 || cells_[place(label)].dis; }
    bool knob(const char* label) { return place(label) >= 0; }

    // ---- time
    // (stopped, the audio goes on too)
    void rest(uint32_t ms) {
        if (tp.playing) play((int)(ms * 375 / 1000));
        else {
            const HeapSealed s;
            if (seq) {
                seq->process(128, sv.now);
                seq->rings(false);
            }
            sv.now += ms;
            ui->tick();
        }
    }
    void wait(uint32_t ms) { rest(ms); }
    void bars(int n) {   // to the start of the n-th bar from here
        const int to = (tp.gstep / cap::kStepsPerBar + n) * cap::kStepsPerBar;
        for (int i = 0; i < 100000 && tp.playing && tp.gstep < to; ++i) play(8);
        play(8);
    }

    // ---- what is there to hear and see
    // lane keys that made a sound since the last look (stopped)
    int sounded() {
        int n = 0;
        for (LiveHit h; tp.live.pop(h);) ++n;
        return n;
    }
    Ground& ground() { return pj->grounds[tp.pat]; }
    LaneHead& head() { return ground().lanes[ui->sel()]; }
    Sound& snd() { return pj->sounds[ui->sel()]; }
    bool on(int l, int step) { return stepPlays(ground(), l - 1, step - 1, false); }
    // in one time round
    int hits(int l) {
        int n = 0;
        for (int i = 1; i <= ground().lanes[l - 1].len; ++i) n += on(l, i);
        return n;
    }
    bool home() { return ui->mode() == Mode::Play; }
    bool muted(int l) { return ui->muted(l - 1); }
    void open(const char* key) {
        ui->settle();
        Key k = keyCalled(key);
        const ViewRow* v = viewOfKey(k);
        if (!v || ui->place() != v->place) press(key);
    }
    // a key's first page, whichever it was left on
    void front(const char* key) {
        press(key);
        for (int i = 0; i < kFacesPerKey && ui->face(); ++i) press("FACE BACK");
    }
    void song() {
        press("HOME");
        with("SHIFT", "HOME");
    }   // everybody's half of L
    // BAR, BEAT or 16TH
    void lands(const char* line) {
        press("HAND");
        hold("KNOBS");
        turnTo("LANDS", line, line[0] == '1' ? -1 : 1);
        letGo("KNOBS");
        press("HOME");
    }
    void cables() {
        with("SHIFT", "PROJECTS");
        while (ui->face()) press("FACE BACK");
    }
    // C, P or the small ring held, and three bars
    void marked(const char* key) {
        hold(key);
        wait(300);
        press("OK");
        letGo(key);
        wait(200);
    }
    void face(int n) {
        for (int i = 0; i < kFacesPerKey && ui->face() != n; ++i) press("FACE ON");
        is(ui->face() == n, "FACE ON gets to face " + std::to_string(n));
    }

   private:
    app::keymap::Where here() { return app::keymap::whereAt(ui->place(), ui->mapFace()); }
    void touched(Key k) {   // which gestures of the panel map this press is
        using namespace app::keymap;
        const Where at = here();
        const bool shift = held_.count(Key::Shift);
        tell(k, shift ? How::Shift : How::Tap, at);
        if (k == last_) tell(k, How::Twice, at);
        if (held_.count(Key::Rec)) tell(k, How::WithRec, at);
        if (held_.count(Key::StepK)) tell(k, How::WithTemp, at);
        if (k == kLaneKeys && !shift)
            for (Place p : {Place::Excite, Place::Body, Place::Colour, Place::Movers, Place::Fx, Place::File})
                if (ui->place() == p) tell(k, How::Tap, Where::Sounding);
        // (SHIFT may come second)
        for (const auto& h : held_) {
            tell(h.first, How::Hold, at);
            if (k == Key::Shift) tell(h.first, How::Shift, at);
        }
        last_ = k;
    }
    int place(const char* label) {
        ui->settle();
        ui->cells(cells_);
        for (int e = 0; e < 8; ++e) {
            const char* on = cells_[e].label.c_str();
            const size_t n = strlen(label);
            // (LANE 4 IN)
            if (!strcmp(label, "LANE IN") && !strncmp(on, "LANE ", 5) && isdigit((unsigned char)on[5]) &&
                strstr(on, " IN"))
                return e;
            // (CARD 1, LEVEL 3, TEMPO G2: the same knob, on that one)
            if (!strncmp(on, label, n) &&
                (!on[n] || (on[n] == ' ' && isdigit((unsigned char)on[n + 1 + (on[n + 1] == 'G')]))))
                return e;
        }
        return -1;
    }
    void lineDone() {
        if (!at_ || !ch_ || at_ > ch_->lines.size()) return;
        for (const std::string& n : ch_->lines[at_ - 1].names) {
            const size_t slash = n.rfind('/');
            const std::string did = slash == std::string::npos ? n : "knob:" + n.substr(slash + 1);
            is(done_.count(did), "it names " + n + ", which nothing here tries");
        }
    }

    Kit staged_{}, yours_{};
    Project other_;   // the song that waits for its bar line
    std::string id_;
    ManualChapter* ch_ = nullptr;
    size_t at_ = 0;   // lines read
    std::map<Key, app::keymap::Where> from_;   // the page a key went down on
    std::map<Key, uint32_t> held_;   // keys down, and since when
    Key last_ = Key::Count;
    uint32_t laneAt_ = 0;   // a lane key: when it went down, and whether it is down
    bool laneDown_ = false;
    std::set<std::string> done_;   // the keys and knobs used since the line began
    Cell cells_[8];   // the eight knobs
};

// ---- Getting started

void readPanel() {
    Reader r("panel");
    r.at("A page key opens its page");
    for (const char* page : {"SOUNDS", "MIX", "WORLD", "STEPS", "NOTES", "EXCITE", "BODY", "COLOUR", "MOD", "FX",
                             "HAND", "HARMONY", "PROJECTS"}) {
        r.press(page);
        r.is(!r.home() && r.ui->place() == viewOfKey(keyCalled(page))->place, std::string(page) + " opens its page");
        r.press(page);
        r.is(r.home(), std::string(page) + " again goes home");
        r.press(page);
        r.press("HOME");
        r.is(r.home(), "HOME does too");
    }
    r.press("COLOUR");
    r.press("MOD");
    r.press("MOD");
    r.is(r.ui->place() == Place::Colour, "the same key again: the page before it");
    r.press("HOME");
    r.at("For a moment on a page");
    for (const char* page : {"MIX", "WORLD", "STEPS", "NOTES", "EXCITE", "BODY", "COLOUR"}) {
        r.hold(page);
        r.wait(400);
        r.is(r.ui->place() == viewOfKey(keyCalled(page))->place, std::string(page) + " held");
        r.ui->turn(7, 1);
        r.letGo(page);
        r.is(r.home(), std::string(page) + " let go: back again");
        r.wait(500);
    }
    r.press("UNDO");
    r.wait(3000);
    r.at("move along what a page has");
    r.press("FACE ON");
    r.is(r.tp.pat == 1, "on HOME, the next Ground");
    r.press("FACE BACK");
    r.is(r.tp.pat == 0, "and back");
    r.press("MIX");
    r.press("FACE ON");
    r.is(r.ui->face() == 1, "MIX has another face");
    r.press("FACE BACK");
    r.is(r.ui->face() == 0, "and back");
    r.press("STEPS");
    r.press("FACE ON");
    r.is(r.ui->stepPage() == 1 && !r.ui->face(), "on STEPS they go along the steps");
    r.press("FACE BACK");
    r.press("NOTES");
    r.press("FACE ON");
    r.is(r.ui->stepMode().picked() && !r.ui->face(), "on NOTES from hit to hit");
    r.press("NOTES");
    r.press("HOME");
    r.press("PROJECTS");
    const int tape = r.ui->slot();
    r.press("FACE ON");
    r.is(r.ui->slot() == tape + 1 && r.ui->sel() == 0, "on PROJECTS along the shelf");
    r.press("FACE BACK");
    r.is(r.ui->slot() == tape, "and back");
    r.press("HAND");
    r.press("FACE ON");
    r.is(r.ui->handCursor() == 1, "on HAND to the next card");
    r.press("FACE BACK");
    r.with("SHIFT", "HOME");
    r.press("HOME");
    r.press("SOUNDS");
    while (r.ui->browseIdx()) r.press("FACE BACK");
    r.press("FACE BACK");
    r.is(!r.ui->browseIdx() && r.ui->mode() == Mode::Browse && has(toast(r), "FIRST"),
         "on SOUNDS too, and the first is the first");
    r.press("FACE ON");
    r.is(r.ui->browseIdx() == 1, "the next sound");
    r.press("FACE BACK");
    r.press("HARMONY");
    r.press("FACE ON");
    r.is(r.ui->mode() == Mode::Info, "on HARMONY to the next chord");
    r.press("FACE BACK");
    r.press("WORLD");
    r.press("FACE ON");
    r.is(r.ui->mode() == Mode::World, "on WORLD to the next world");
    r.press("FACE BACK");
    r.press("HOME");
    r.at("change the lane, and the page stays");
    for (const char* page : {"HAND", "PROJECTS", "HARMONY", "MIX"}) {
        r.press(page);
        r.press("LANE DOWN");
        r.is(r.ui->sel() == 1, std::string("on ") + page + ", the lane below");
        r.press("LANE UP");
    }
    r.press("HOME");
    r.press("LANE DOWN");
    r.is(r.ui->sel() == 1, "the lane below");
    r.press("LANE UP");
    r.is(r.ui->sel() == 0, "the lane above");
    r.press("SOUNDS");
    r.press("LANE DOWN");
    r.is(r.ui->sel() == 1 && r.ui->mode() == Mode::Browse, "another lane's shelf");
    r.press("LANE UP");
    r.at("says yes to whatever is marked");
    r.press("SOUNDS");
    if (r.ui->mode() != Mode::Browse) r.press("SOUNDS");
    r.press("FACE ON");
    const uint32_t before = projectMark(*r.pj);
    r.press("OK");
    r.is(projectMark(*r.pj) != before && r.ui->mode() == Mode::Browse, "the sound is taken, and the shelf stays");
    r.at("A lane key plays its lane and picks it, on every page");
    for (const char* page :
         {"MIX", "WORLD", "STEPS", "NOTES", "EXCITE", "BODY", "COLOUR", "MOD", "FX", "HAND", "HARMONY", "PROJECTS"}) {
        r.press(page);
        r.sounded();
        r.lane(4);
        r.is(r.ui->sel() == 3 && r.sounded() == (strcmp(page, "MIX") ? 1 : 0),
             std::string("a lane key on ") + page + " is its lane");
        r.hold("SHIFT");
        r.lane(1);
        r.letGo("SHIFT");
        r.is(!r.ui->sel() && !r.sounded(), "with SHIFT without a sound");
        r.press("HOME");
    }
    r.at("and the lane keys change");
    for (const auto& [key, are] :
         {std::pair<const char*, KeysAre>{"STEPS", KeysAre::Steps}, {"NOTES", KeysAre::Notes}}) {
        r.hold(key);
        r.wait(500);
        r.is(r.ui->keysAre() == are, std::string(key) + " held");
        r.lane(1);
        r.wait(300);
        r.lane(1);
        r.letGo(key);
        r.is(r.ui->keysAre() == KeysAre::Lanes && r.home(), "let go: the lanes");
    }
    r.hold("HARMONY");
    r.is(r.ui->harmonyHeld(), "INFO held: the chords");
    r.lane(5);
    r.letGo("HARMONY");
    r.is(!r.ui->sel() && r.home(), "no lane is picked");
    r.hold("HOME");
    r.lane(2);
    r.letGo("HOME");
    r.is(r.tp.pat == 1 && !r.ui->sel(), "HOME held: the Grounds");
    r.hold("HOME");
    r.lane(1);
    r.letGo("HOME");
    r.hold("HAND");
    r.wait(500);
    r.is(r.ui->handHeld(), "DECK held: the cards");
    r.letGo("HAND");
    r.is(r.home(), "and nothing opened");
    r.at("To keep both hands free");
    for (const char* key : {"STEPS", "NOTES", "HARMONY"}) {
        r.with("SHIFT", key);
        const KeysAre to = r.ui->keysAre();
        r.is(to != KeysAre::Lanes && r.home(), "on HOME, and HOME stays");
        r.with("SHIFT", key);
        r.is(r.ui->keysAre() == KeysAre::Lanes && r.home(), "the same again: the lanes, and HOME stays");
        r.turned(key);
        r.press("HOME");
        r.is(r.ui->keysAre() == KeysAre::Lanes, "HOME: the lanes");
        r.turned(key);
        r.press("HAND");
        r.is(r.ui->keysAre() == to, "and they go along to another page");
        r.press("HOME");
    }
    r.at("work on the lane you picked, on every page");
    r.press("COPY");
    r.is(has(toast(r), "LANE 1 COPIED"), "the lane");
    r.press("PASTE");
    r.is(has(toast(r), "PASTED TO LANE 1"), "and here again");
    r.hold("COPY");
    r.wait(300);
    r.lane(2);
    r.letGo("COPY");
    r.is(has(toast(r), "LANE 2 COPIED") && r.ui->sel() == 0, "that lane");
    r.press("SOUNDS");
    r.press("CLEAR");
    r.is(r.hits(1), "it asks, here as anywhere");
    r.press("CLEAR");
    r.is(!r.hits(1), "again, and the lane is empty");
    r.press("UNDO");
    r.press("PLAY");
    r.bars(r.ground().bars + 1);
    r.press("PRINT");
    r.is(has(toast(r), "PRINTED") || has(toast(r), "KEPT") || has(toast(r), "ALREADY"), "the dot too: " + toast(r));
    r.press("STOP");
    r.press("UNDO");
    r.at("on just the one thing the page marks");
    r.turned("STEPS");
    r.laneDown(1);
    r.wait(500);
    r.laneUp(1);
    r.marked("COPY");
    r.is(r.ui->clipboard().hasStep(), "the step it marks");
    r.marked("PASTE");
    r.is(has(toast(r), "PASTED"), "over the one it marks: " + toast(r));
    r.marked("CLEAR");
    r.is(!r.on(1, 1), "and gone");
    r.press("UNDO");
    r.press("STEPS");
    r.press("HOME");
    r.at("held while you turn puts a knob");
    r.press("COLOUR");
    r.turn("DRIVE", 9);
    r.hold("CLEAR");
    r.turn("DRIVE", 1);
    r.letGo("CLEAR");
    r.is(!r.snd().colour[engines::colour::DRIVE], "DRIVE back where it began");
    r.press("HOME");
    r.at("Most pages have more knobs **behind** these");
    r.hold("KNOBS");
    r.is(r.knob("SWING") && !r.knob("TEMPO"), "SWING behind TEMPO");
    for (const char* k : {"ALL RESO", "ALL PUMP", "WIDTH", "REVERB", "RESO", "PUMP", "PAN"})
        r.is(r.knob(k), std::string(k) + " behind the others");
    r.letGo("KNOBS");
    r.is(r.knob("TEMPO"), "and TEMPO when it goes up");
    r.wait(400);
    r.press("KNOBS");
    r.is(r.knob("SWING"), "a tap leaves them");
    r.lane(2);
    r.is(r.knob("SWING") && r.knob("PAN"), "on another lane too");
    r.press("KNOBS");
    r.is(r.knob("TEMPO"), "until it is tapped again");
    r.press("KNOBS");
    r.press("MIX");
    r.is(r.knob("PAN") && !r.knob("WIDTH"), "or another page is opened");
    r.press("HOME");
    r.with("SHIFT", "MIX");
    r.press("KNOBS");
    r.is(has(toast(r), "NOTHING BEHIND"), "a page with nothing behind says so: " + toast(r));
    r.press("HOME");
    r.lane(1);
    r.at("HOME: `SWING`");
    r.press("HAND");
    r.hold("KNOBS");
    r.is(r.knob("SWING") && r.knob("WIDTH") && r.knob("LANDS"), "HOME's four and LANDS on HAND");
    r.letGo("KNOBS");
    r.press("HOME");
    r.at("what each mover moves, and what moves it");
    r.press("MOD");
    r.hold("KNOBS");
    r.is(r.knob("TO") && r.knob("SOURCE"), "TO and SOURCE behind the balloons");
    r.letGo("KNOBS");
    r.at("of the whole mix");
    r.front("MIX");
    r.hold("KNOBS");
    r.is(r.knob("WIDTH") && r.knob("LOW FREQ") && r.knob("HIGH FREQ") && !r.knob("PAN") && !r.ui->wholeMix(),
         "the lane's three on MIX");
    r.letGo("KNOBS");
    r.is(r.knob("PAN"), "and the first are back");
    r.face(2);
    r.hold("KNOBS");
    r.is(r.knob("MONO LOW"), "the EQ of everything");
    r.letGo("KNOBS");
    r.is(!r.knob("MONO LOW"), "and the lane's again");
    r.press("HOME");
    r.at("which puts the lane on another engine");
    const auto behind = [&](core::UnitId engine, const char* page, const char* k) {
        int l = 0;
        while (l < cap::kLanes - 1 && r.sound(l).engine != engine) ++l;
        r.lane(l + 1);
        r.press(page);
        r.is(!r.knob(k), std::string(k) + " is not on the first eight");
        r.hold("KNOBS");
        r.is(r.knob(k), std::string(k) + " behind them");
        r.letGo("KNOBS");
        r.is(!r.knob(k), "and the first are back");
        r.press("HOME");
    };
    const int was = r.ui->sel();
    behind(core::unit::Prism, "EXCITE", "OSC2 SHAPE");
    r.lane(1);
    r.press("SOUNDS");
    r.hold("KNOBS");
    r.turnTo("TYPE", "DRUM", -1);
    r.letGo("KNOBS");
    r.wait(400);
    r.press("HOME");
    behind(core::unit::Drum, "EXCITE", "SPACE A");
    r.press("EXCITE");
    r.hold("KNOBS");
    r.turnTo("TYPE", "METAL");
    r.letGo("KNOBS");
    r.is(r.snd().engine == core::unit::Metal && r.knob("SPREAD"), "METAL from EXCITE itself");
    r.press("HOME");
    r.press("UNDO");
    r.wait(500);
    r.press("UNDO");
    r.wait(500);
    r.at("the second filter of a PRISM lane");
    behind(core::unit::Prism, "BODY", "BALANCE");
    r.at("page of a PRISM or a sampler lane");
    behind(core::unit::Prism, "COLOUR", "COMPAND");
    behind(core::unit::Sampler, "COLOUR", "COMPAND");
    r.lane(was + 1);
    r.at("on a lane that plays a phrase");
    r.press("STEPS");
    r.turnTo("PATTERN", "PHRASE");
    r.is(r.knob("FILL"), "a phrase's FILL");
    r.hold("KNOBS");
    r.is(r.knob("ROTATE") && !r.knob("FILL"), "ROTATE in its place");
    r.letGo("KNOBS");
    r.press("UNDO");
    r.press("WORLD");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.hold("KNOBS");
    r.is(r.knob("PRESET"), "on WORLD, how it runs");
    r.letGo("KNOBS");
    r.press("UNDO");
    r.press("FX");
    r.hold("KNOBS");
    r.is(r.knob("EFFECT"), "on FX, which effect");
    r.letGo("KNOBS");
    r.with("SHIFT", "FX");
    r.press("KNOBS");
    r.is(r.knob("MODEL"), "on a gold effect, which model, and a tap leaves it up");
    r.press("KNOBS");
    r.is(!r.knob("MODEL"), "until it is tapped again");
    r.hold("KNOBS");
    r.is(r.knob("MODEL"), "held");
    r.wait(600);
    r.letGo("KNOBS");
    r.is(!r.knob("MODEL"), "it closes when you let go");
    r.press("HOME");
    r.at("A key on its own works on the lane you picked");
    r.press("HOME");
    r.press("MIX");
    r.is(!r.ui->wholeMix(), "MIX alone: the lane's");
    r.with("SHIFT", "MIX");
    r.is(r.ui->wholeMix(), "with SHIFT, everybody's");
    r.at("**the break**");
    r.press("HOME");
    r.press("PLAY");
    r.bars(1);
    r.wait(300);
    const auto out = [&] {
        int n = 0;
        for (int l = 0; l < cap::kLanes; ++l) n += r.tp.breakOut >> l & 1;
        return n;
    };
    r.with("SHIFT", "MUTE");
    r.is(!out(), "not before the bar");
    r.bars(1);
    r.wait(200);
    r.is(out() == cap::kLanes && !laneMuted(*r.pj, r.tp, 0), "all ten go quiet, and none is muted");
    r.hold("MUTE");
    r.lane(1);
    r.letGo("MUTE");
    r.bars(1);
    r.wait(200);
    r.is(out() == cap::kLanes - 1 && !(r.tp.breakOut & 1), "one comes back alone");
    r.press("MUTE");
    r.bars(1);
    r.wait(200);
    r.is(!out(), "M: everybody");
    r.with("SHIFT", "MUTE");
    r.bars(1);
    r.wait(200);
    r.press("UNDO");
    r.bars(1);
    r.wait(200);
    r.is(!out(), "UNDO too");
    r.press("STOP");
    r.with("SHIFT", "HOME");
    r.press("OK");
    r.press("HOME");
    r.with("SHIFT", "PLAY");
    r.is(r.tp.playing && r.tp.songPlaying, "the song");
    r.press("STOP");
    r.press("PLAY");
    r.is(r.tp.playing && !r.tp.songPlaying, "alone: the Ground");
    r.press("STOP");
    {
        const int from = r.tp.pat;
        r.with("SHIFT", "COPY");
        r.with("SHIFT", "PASTE");
        r.is(r.tp.pat != from && !memcmp(r.pj->grounds[from].steps, r.ground().steps, sizeof r.ground().steps),
             "into the next empty one, and there");
        r.with("SHIFT", "CLEAR");
        r.is(r.hits(1), "once asks");
        r.with("SHIFT", "CLEAR");
        r.is(!r.hits(1), "twice, and it is empty");
        r.press("UNDO");
        r.press("UNDO");
        while (r.tp.pat != from) r.press("FACE BACK");
    }
    r.press("PLAY");
    r.bars(r.ground().bars + 1);
    r.with("SHIFT", "PRINT");
    r.is(has(toast(r), "KEPT"), "kept: " + toast(r));
    r.press("STOP");
    r.press("UNDO");
    while (r.tp.pat) r.press("FACE BACK");
    for (const char* page : {"COLOUR", "MOD", "FX", "MIX"}) {
        r.with("SHIFT", page);
        r.is(r.ui->wholeMix(), std::string(page) + " in gold");
        r.press(page);
        r.is(!r.ui->wholeMix(), "and the lane's");
        r.press("HOME");
    }
    r.with("SHIFT", "HOME");
    r.is(r.ui->onSong(), "the whole song");
    r.press("HOME");
    r.with("SHIFT", "HOME");
    r.is(r.ui->onSong(), "SONG");
    r.with("SHIFT", "SOUNDS");
    r.is(r.ui->mode() == Mode::Browse && r.ui->browseKits(), "KITS");
    r.with("SHIFT", "HAND");
    r.is(r.ui->onFinds(), "FINDS");
    r.with("SHIFT", "PROJECTS");
    r.is(r.ui->onCables(), "MIDI");
    r.press("HOME");
    r.at("Or tap {{key:SHIFT}}");
    r.press("HOME");
    r.hold("SHIFT");
    r.wait(1500);
    {
        UiFrameState f;
        r.ui->frame(f);
        r.is(f.shiftMap, "SHIFT held alone draws the panel");
    }
    r.letGo("SHIFT");
    r.at("Hold {{key:HOME}} and they show the Grounds");
    {
        const auto view = [&] { return leds::ledView(*r.ui, r.sv.now); };
        r.press("HOME");
        r.hold("HOME");
        r.wait(300);
        r.is(leds::laneQuestion(view()) == std::string("WHICH GROUNDS"), "L held, the lane keys show the Grounds");
        r.letGo("HOME");
        r.hold("FX");
        r.lane(3);
        r.lane(3);
        r.is(leds::laneKeys(view()) == 1u << 2, "FX held, they show the lane thrown");
        r.lane(3);
        r.letGo("FX");
    }
    r.at("With {{key:REC}} on, it starts full");
    {
        const auto bar = [&](bool waits) {   // the top light, seen over two blinks
            bool on = false, off = false;
            for (int k = 0; k < 4; ++k) {
                r.wait(leds::kFastMs / 2);
                const leds::LedView v = leds::ledView(*r.ui, r.sv.now);
                ((leds::rightBar(v) >> (leds::kBarSegs - 1) & 1) ? on : off) = true;
            }
            return waits ? on && off : !on || !off;
        };
        r.press("PLAY");
        r.wait(700);
        r.hold("MUTE");
        r.lane(2);
        r.letGo("MUTE");
        r.is(r.ui->waiting().mutes && bar(true), "the top light blinks while a mute waits");
        r.wait(2600);
        r.is(!r.ui->waiting().mutes && r.tp.landedAtMs, "it landed");
        r.press("REC");
        const leds::LedView v = leds::ledView(*r.ui, r.sv.now);
        r.is(v.rec &&
                 leds::rightBar(v) ==
                     (uint16_t)(~leds::clockBar(v.shownStep, v.energy, v.ms) & ((1u << leds::kBarSegs) - 1u)),
             "REC on turns the bar inside out");
        r.press("REC");
        r.press("STOP");
    }
}

void readPlayIt() {
    Reader r("play");
    makeDemo(*r.pj);
    const std::string demo = name(r);
    r.at("2. Press {{key:PLAY}}");
    r.press("PLAY");
    r.is(r.tp.playing, "it plays");
    r.lane(3);
    r.is(r.ui->sel() == 2, "a lane key picks its lane");
    r.at("4. Hold {{key:FILL}}");
    const int rest = r.tp.energy;
    r.bars(1);
    r.hold("FILL");
    r.wait(1900);
    r.is(r.tp.energy > rest, "the band lifts");
    r.letGo("FILL");
    r.bars(2);
    r.is(r.tp.energy == rest, "and comes back down");
    r.at("5. Press {{key:FACE ON}}");
    r.press("FACE ON");
    r.is(r.tp.pat == 0 && r.tp.nextPat == 1, "the next part waits");
    r.bars(r.ground().bars + 1);
    r.is(r.tp.pat == 1, "then takes over");
    r.at("6. Tap lane key 3");
    r.lane(3);
    r.press("WORLD");
    r.is(r.ui->mode() == Mode::World && heardFrom(r.head()) == SRC_WORLD, "a world on show, and lane 3 is its");
    r.turn("COUPLING", 45);
    r.bars(2);   // (and up goes COUPLING, the next line)
    r.at("You can't break anything");
    r.press("PROJECTS");
    for (int i = 0; i < 200 && r.ui->slot() > kDemoRow; ++i) r.turn("ROW", -1);
    r.press("OK");
    r.wait(3000);
    r.is(name(r) == demo && r.tp.pat == 0, "the demo again");
    r.not_here("key:SHIFT", "held while it switches on, which the board reads before there is a panel");
}

void readFirstBeat() {
    Reader r("first");
    r.at("1. Open {{key:PROJECTS}}");
    r.press("PROJECTS");
    r.is(r.ui->slot() == kNewRow, "the page opens on the first new song");
    r.turn("ROW", -1);
    r.is(r.ui->slot() == kEmptyRow, "the empty song is one step before it");
    r.press("OK");
    r.press("HOME");
    r.press("PLAY");
    r.is(r.tp.playing && !r.hits(1) && !r.hits(2) && !r.hits(3), "it plays, and there is nothing in it");
    r.at("2. Tap lane key 1");
    r.lane(1);
    r.turned("STEPS");
    r.lane(1);
    r.lane(5);
    r.press("FACE ON");
    r.lane(1);
    r.lane(5);
    r.is(r.hits(1) == 4 && r.on(1, 1) && r.on(1, 5) && r.on(1, 9) && r.on(1, 13), "a kick on every beat");
    r.at("3. {{key:SHIFT}} + lane key 3");
    r.hold("SHIFT");
    r.lane(3);
    r.letGo("SHIFT");
    r.is(r.ui->sel() == 2 && r.ui->mode() == Mode::Step, "that lane, and the page stays");
    r.turnTo("HITS", "7");
    r.is(r.hits(3) == 7, "the lane gets that many hits: " + std::to_string(r.hits(3)));
    r.at("4. {{key:SHIFT}} + lane key 2");
    r.hold("SHIFT");
    r.lane(2);
    r.letGo("SHIFT");
    r.turnTo("HITS", "2");
    r.turnTo("ROTATE", "4");
    r.is(r.hits(2) == 2 && r.on(2, 5) && r.on(2, 13), "two hits that answer the kick");
    r.at("5. To change the sound");
    r.press("SOUNDS");
    const Sound sound = r.snd();
    r.turn("SCROLL", 2);
    r.wait(1000);
    r.is(!memcmp(&sound, &r.snd(), sizeof(sound)), "listening changes nothing");
    r.press("OK");
    r.is(memcmp(&sound, &r.snd(), sizeof(sound)), "OK brings the new sound");
    r.at("6. Pick a lane with nothing on it");
    r.press("HOME");
    r.lane(4);
    r.press("WORLD");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.is(heardFrom(r.head()) == SRC_WORLD, "the lane is the world's to play");
    r.at("7. When you hear something good");
    r.bars(3);
    r.press("PRINT");
    r.is(heardFrom(r.head()) == SRC_STEPS && r.hits(4) > 0, "what it played is the lane's steps");
    r.at("To start from something");
    r.press("STOP");
    r.press("PROJECTS");
    while (r.ui->slot() < kNewRow) r.turn("ROW", 1);
    r.turn("ROW", 1);
    r.is(r.ui->slot() == kNewRow + 1, "and ROW goes on to the next");
    r.turn("ROW", -1);
    r.turn("PACK", 1);
    r.is(r.ui->slot() == kNewRow + packFirst(1), "PACK goes to the next pack's first");
    r.turn("PACK", -1);
    r.is(r.ui->slot() == kNewRow && kStarterPackCount == 6, "and back: six of them");
    for (int i = 0; i < kDeckCards && name(r) != "BARE BONES"; ++i) {   // (the one it calls the plainest)
        if (i) {
            r.press("STOP");
            r.press("HOME");
            r.press("PROJECTS");
            r.turn("ROW", 1);
        }
        r.press("OK");
        r.is(!r.tp.playing, "OK loads it and waits");
        r.press("PLAY");
        r.press("STOP");
        r.press("PLAY");
    }
    r.is(name(r) == "BARE BONES" && r.home(), "Bare Bones is one of the new songs, and Folly goes home with it");
    r.is(r.tp.playing && r.hits(1) && r.hits(2) && r.hits(3) && !r.hits(4), "a kick, a snare and a hat play");
}

void readKeep() {
    Reader r("keep");
    r.press("PROJECTS");
    r.press("OK");
    r.lane(1);
    r.press("STEPS");
    r.lane(2);
    r.wait(2000);
    r.is(r.sv.keeps > 0, "with nothing playing and the hands still, the song is kept");
    r.at("To save it, press");
    const std::string was = name(r);
    r.press("PROJECTS");
    r.with("SHIFT", "OK");
    const std::string first = name(r);
    r.is(!r.sv.card[0].empty() && r.ui->loadedSlot() == 0 && first != was,
         "it goes into the first empty slot and gets a name: " + first);
    r.turn("ROW", 1);
    r.with("SHIFT", "OK");
    r.is(!r.sv.card[1].empty() && name(r) == first + " 2", "a copy gets a number after its name: " + name(r));
    r.turn("NAME", 1);
    r.is(name(r) != first + " 2", "and a turn is another: " + name(r));
    const std::string mine = name(r);
    r.with("SHIFT", "OK");
    r.press("OK");
    SlotInfo si;
    r.is(r.sv.slotInfo(1, si) && mine == si.name && !r.ui->edited(), "saved again under it");
}

void readSheet() {
    Reader r("sheet");
    r.at("**Play, stop**");
    r.press("PLAY");
    r.is(r.tp.playing, "it plays");
    r.press("STOP");
    r.is(!r.tp.playing, "and stops");
    r.at("**Load a song**");
    r.press("PROJECTS");
    r.turn("ROW", 1);
    r.press("OK");
    r.wait(500);
    const std::string mine = name(r);
    r.is(r.home(), "it is there, on HOME");
    r.at("**Save it**");
    r.with("SHIFT", "OK");
    r.is(!r.sv.card[0].empty(), "on the first empty tape");
    r.at("**Take back, bring back**");
    r.turn("LEVEL", -3);
    const int level = r.snd().colour[engines::colour::LEVEL];
    r.wait(1500);
    r.press("UNDO");
    r.is(r.snd().colour[engines::colour::LEVEL] != level, "back");
    r.with("SHIFT", "UNDO");
    r.is(r.snd().colour[engines::colour::LEVEL] == level, "and brought back");
    r.at("**Get out of anything**");
    for (const char* page : {"SOUNDS", "MIX", "HARMONY"}) {
        r.press(page);
        r.press("HOME");
        r.is(r.home(), std::string("HOME from ") + page);
    }
    r.at("**See this map on the screen**");
    r.hold("SHIFT");
    r.wait(1500);
    {
        UiFrameState f;
        r.ui->frame(f);
        r.is(f.shiftMap, "the panel is drawn");
    }
    r.letGo("SHIFT");

    r.at("**Turn steps on and off**");
    r.press("PROJECTS");
    while (r.ui->slot() > kEmptyRow) r.turn("ROW", -1);
    while (r.ui->slot() < kEmptyRow) r.turn("ROW", 1);
    r.press("OK");
    r.wait(500);
    r.press("HOME");
    r.lane(1);
    r.hold("STEPS");
    r.lane(1);
    r.press("FACE ON");
    r.lane(1);
    r.letGo("STEPS");
    r.is(r.hits(1) == 2 && r.on(1, 1) && r.on(1, 9), "a step, and one of the next eight");
    r.at("**Change one step**");
    const int vel = r.st(0, 0).vel;
    r.hold("STEPS");
    while (r.ui->stepPage()) r.press("FACE BACK");
    r.laneDown(1);
    r.wait(500);
    r.turn("VELOCITY", -3);
    r.laneUp(1);
    r.letGo("STEPS");
    r.is(r.st(0, 0).vel != vel && r.on(1, 1), "that step's");
    r.at("**Spread hits evenly**");
    r.press("HOME");
    r.lane(3);
    r.press("STEPS");
    r.turnTo("HITS", "4");
    r.is(r.hits(3) == 4 && r.on(3, 1) && r.on(3, 5) && r.on(3, 9) && r.on(3, 13), "four, evenly");
    r.at("**Record what you tap**");
    r.press("HOME");
    r.press("PLAY");
    r.press("REC");
    r.bars(1);
    r.lane(5);
    r.wait(400);
    r.press("REC");
    r.is(r.hits(5) == 1 && !r.ui->stepRecording(), "written, and REC ends it");
    r.at("**Let a world play the lane**");
    r.lane(4);
    r.press("WORLD");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.is(heardFrom(r.head()) == SRC_WORLD, "the lane is in a world");
    r.at("**Keep what the lane played**");
    r.bars(3);
    r.press("PRINT");
    r.is(heardFrom(r.head()) == SRC_STEPS && r.hits(4) > 0, "what it played is its steps");
    r.press("STOP");
    r.at("**Empty the lane**");
    r.press("CLEAR");
    r.is(r.hits(4) > 0, "once asks");
    r.press("CLEAR");
    r.is(!r.hits(4), "twice, and it is empty");

    r.at("**Play notes**");
    r.press("HOME");
    r.hold("NOTES");
    r.wait(500);
    r.is(r.ui->keysAre() == KeysAre::Notes, "the lane keys are notes");
    r.lane(3);
    r.is(r.ui->sel() == 3, "and pick no lane");
    r.letGo("NOTES");
    r.at("**Play chords**");
    r.hold("HARMONY");
    r.is(r.ui->harmonyHeld(), "the lane keys are chords");
    r.lane(5);
    r.letGo("HARMONY");
    r.at("**Keep both hands free**");
    for (const char* key : {"NOTES", "HARMONY", "STEPS"}) {
        r.turned(key);
        r.press("HOME");
    }
    r.at("**Key and scale**");
    r.press("HARMONY");
    r.press("KNOBS");
    const std::string key = r.says("KEY"), scale = r.says("SCALE");
    r.is(r.turn("KEY", 2) != key && r.turn("SCALE", 1) != scale, "both turn");
    r.press("HOME");
    r.at("**Teach a MIDI controller**");
    r.hold("HARMONY");
    r.turn("LEVEL", 1);
    r.is(has(toast(r), "MOVE") || has(toast(r), "LEVEL"), "it waits for the controller: " + toast(r));
    r.letGo("HARMONY");
    r.wait(1000);

    r.at("**Another sound**");
    r.lane(1);
    r.press("SOUNDS");
    const Sound before = r.snd();
    r.turn("SCROLL", 2);
    r.wait(1000);
    r.press("OK");
    r.is(memcmp(&before, &r.snd(), sizeof before), "the lane has it");
    r.at("**Ten new sounds**");
    const Sound second = r.pj->sounds[1];
    r.with("SHIFT", "SOUNDS");
    r.press("FACE ON");
    r.press("FACE ON");
    r.press("OK");
    r.wait(1500);
    r.is(memcmp(&second, &r.pj->sounds[1], sizeof second), "the other lanes have new ones too");
    r.at("**Make a knob move by itself**");
    r.press("COLOUR");
    r.hold("MOD");
    r.turn("DRIVE", 4);
    r.letGo("MOD");
    r.is(has(toast(r), "DRIVE"), "a mover has it: " + toast(r));
    r.at("**Add an effect**");
    r.press("FX");
    r.press("KNOBS");
    const std::string none = r.says("EFFECT");
    r.is(r.turn("EFFECT", 1) != none, "one is in");
    r.press("KNOBS");
    r.at("**A knob back to plain**");
    r.press("COLOUR");
    r.turn("DRIVE", 9);
    r.hold("CLEAR");
    r.turn("DRIVE", 1);
    r.letGo("CLEAR");
    r.is(!r.snd().colour[engines::colour::DRIVE], "where it began");
    r.at("**The knob behind a knob**");
    r.press("HOME");
    r.hold("KNOBS");
    r.is(r.knob("SWING"), "SWING behind TEMPO");
    r.wait(500);
    r.letGo("KNOBS");
    r.is(!r.knob("SWING"), "until you let go");
    r.press("KNOBS");
    r.is(r.knob("SWING"), "a tap leaves it");
    r.press("KNOBS");
    r.at("**Copy, paste or remove one thing**");
    r.turned("STEPS");
    while (r.ui->stepPage()) r.press("FACE BACK");
    r.laneDown(1);
    r.wait(500);
    r.laneUp(1);
    r.marked("COPY");
    r.is(r.ui->clipboard().hasStep(), "the step it marks");
    r.marked("CLEAR");
    r.is(!r.on(1, 1), "gone");
    r.marked("PASTE");
    r.is(r.on(1, 1), "and there again");
    r.press("HOME");

    r.at("**Mute this lane, or several**");
    r.press("MUTE");
    r.is(r.muted(1), "this one");
    r.hold("MUTE");
    r.lane(1);
    r.lane(3);
    r.letGo("MUTE");
    r.is(!r.muted(1) && r.muted(3), "and those");
    r.at("**Hear one lane alone**");
    r.press("MUTE");
    r.press("MUTE");
    const auto alone = [&] {
        r.hold("MUTE");
        r.laneDown(1);
        r.wait(700);
        r.laneUp(1);
        r.letGo("MUTE");
        r.wait(300);
    };
    alone();
    r.is(!r.muted(1) && r.muted(5), "the others are out");
    alone();
    r.is(!r.muted(5), "and back");
    r.at("**Mute all ten, and back**");
    r.press("PLAY");
    r.bars(1);
    r.with("SHIFT", "MUTE");
    r.bars(1);
    r.wait(200);
    r.is(r.tp.breakOut == (1u << cap::kLanes) - 1, "all ten");
    r.press("MUTE");
    r.bars(1);
    r.wait(200);
    r.is(!r.tp.breakOut, "and back");
    r.at("**Build up, or drain**");
    const int rests = r.tp.energy;
    r.bars(1);
    r.hold("FILL");
    r.wait(1900);
    r.is(r.tp.energy > rests, "up");
    r.letGo("FILL");
    r.bars(2);
    r.hold("SHIFT");
    r.hold("FILL");
    r.bars(1);
    r.is(r.tp.energy < rests, "down");
    r.letGo("FILL");
    r.letGo("SHIFT");
    r.press("STOP");
    r.at("**Turn knobs that go back**");
    const auto lvl = [&] { return (int)r.snd().colour[engines::colour::LEVEL]; };
    const int was = lvl();
    r.hold("TEMP");
    r.turn("LEVEL", -4);
    r.letGo("TEMP");
    r.wait(1500);
    r.is(lvl() == was, "home again");
    r.hold("TEMP");
    r.turn("LEVEL", -4);
    r.press("PRINT");
    r.letGo("TEMP");
    r.wait(1500);
    r.is(lvl() != was, "PRINT, and it stays");
    r.at("**Throw a lane into the echo**");
    r.hold("FX");
    r.lane(3);
    r.lane(3);
    r.is(leds::laneKeys(leds::ledView(*r.ui, r.sv.now)) == 1u << 2, "twice, and it is left there");
    r.lane(3);
    r.letGo("FX");
    r.at("**Play a card**");
    r.hold("HAND");
    r.wait(500);
    r.is(r.ui->handHeld(), "the cards, one to a lane key");
    r.lane(1);
    r.letGo("HAND");

    r.at("**Go to a Ground**");
    r.hold("HOME");
    r.lane(2);
    r.letGo("HOME");
    r.is(r.tp.pat == 1, "Ground 2");
    r.hold("HOME");
    r.lane(1);
    r.letGo("HOME");
    r.at("**Copy it into the next empty one**");
    r.with("SHIFT", "COPY");
    r.with("SHIFT", "PASTE");
    r.is(r.tp.pat == 1 && r.hits(1) && r.hits(3), "the copy, and you are there");
    r.at("**Keep what all ten just played**");
    r.press("PLAY");
    r.bars(r.ground().bars + 1);
    r.with("SHIFT", "PRINT");
    r.is(has(toast(r), "KEPT"), "kept: " + toast(r));
    r.press("STOP");
    r.at("**Put Grounds in order**");
    r.with("SHIFT", "HOME");
    r.hold("HOME");
    r.lane(1);
    r.lane(2);
    r.letGo("HOME");
    r.is(r.ui->onSong(), "on the song's page");
    r.at("**Play the whole song**");
    r.with("SHIFT", "PLAY");
    r.is(r.tp.playing && r.tp.songPlaying, "the song");
    r.press("STOP");
    r.at("**Export it to the card**");
    r.press("PROJECTS");
    r.turn("ROW", 60);
    r.press("OK");
    r.is(r.ui->exporting(), "it begins");
    r.press("STOP");
}

// ---- Rhythm

void readHome() {
    Reader r("home");
    r.press("PROJECTS");
    r.press("OK");
    r.at("silences the lane at the next bar");
    r.press("HOME");
    r.lane(1);
    r.press("PLAY");
    r.bars(1);
    r.wait(300);
    r.press("MUTE");
    r.is(!r.muted(1), "not yet");
    r.bars(1);
    r.is(r.muted(1), "at the bar");
    r.lands("16TH");
    r.press("MUTE");
    r.wait(200);
    r.is(!r.muted(1), "with LANDS on 16TH, on the next step");
    r.lands("BAR");
    r.hold("MUTE");
    r.lane(2);
    r.lane(3);
    r.letGo("MUTE");
    r.bars(1);
    r.is(r.muted(2) && r.muted(3) && !r.muted(1) && r.ui->sel() == 0,
         "held, the lanes tapped, together, and the picked one stays");
    r.press("FACE ON");
    r.bars(r.ground().bars + 1);
    r.is(r.tp.pat == 1 && r.muted(2) && r.muted(3), "a mute stays when the next Ground comes");
    r.hold("MUTE");
    r.lane(2);
    r.lane(3);
    r.letGo("MUTE");
    r.bars(1);
    r.is(!r.muted(2) && !r.muted(3), "and again brings them back");
    r.press("STOP");
    r.press("FACE BACK");
    r.at("takes the lane's rhythm, and");
    r.press("HOME");
    r.lane(1);
    r.press("COPY");
    r.lane(6);
    const Sound own = r.snd();
    r.press("PASTE");
    bool same = heardFrom(r.ground().lanes[5]) == heardFrom(r.ground().lanes[0]);
    for (int i = 1; i <= r.head().len; ++i) same &= r.on(6, i) == r.on(1, i);
    r.is(same && !memcmp(&own, &r.snd(), sizeof own), "the rhythm comes, the sound stays");
    r.hold("PASTE");
    r.wait(300);
    r.lane(7);
    r.lane(8);
    r.letGo("PASTE");
    r.is(r.hits(7) == r.hits(1) && r.hits(8) == r.hits(1) && r.ui->sel() == 5,
         "PASTE held: on two more, and the lane picked stays");
    r.hold("CLEAR");
    r.wait(300);
    r.lane(7);
    r.letGo("CLEAR");
    r.is(!r.hits(7) && r.hits(8) && r.ui->sel() == 5, "CLEAR held: that lane alone");
    r.hold("PRINT");
    r.wait(300);
    r.lane(8);
    r.letGo("PRINT");
    r.is(r.ui->sel() == 5, "PRINT held: that lane's");
    r.hold("COPY");
    r.wait(300);
    r.lane(8);
    r.letGo("COPY");
    r.is(r.ui->sel() == 5, "COPY held: from that lane");
    r.at("twice, because it asks first");
    r.turned("STEPS");
    r.lane(2);
    r.press("HOME");
    r.press("CLEAR");
    r.is(r.hits(6) && has(toast(r), "6 "), "it asks: " + toast(r));
    r.press("CLEAR");
    r.is(!r.hits(6), "the steps go");
    r.wait(5000);
    r.press("STEPS");
    r.turnTo("PATTERN", "PHRASE");
    r.press("HOME");
    r.press("CLEAR");
    r.is(heardFrom(r.head()) == SRC_PHRASE, "a phrase plays on while it asks");
    r.press("CLEAR");
    r.is(heardFrom(r.head()) == SRC_STEPS && !r.hits(6), "and goes too");
    r.hold("CLEAR");
    r.wait(300);
    r.lane(8);
    r.letGo("CLEAR");
    r.is(!r.hits(8), "held with a lane key, at once");
    r.press("UNDO");
    r.is(r.hits(8), "and back");
    r.at("rests the lane's weakest hits");
    r.lane(3);
    const int all = r.hits(3);
    int left = 0, of = 0, least = 0;
    r.turn("THIN", 1);
    sscanf(r.says("THIN").c_str(), "%d OF %d", &left, &of);
    r.is(of > 2 && left == of - 1 && r.hits(3) == all, "one hit rests, and it is still written: " + r.says("THIN"));
    r.turn("THIN", 40);
    sscanf(r.says("THIN").c_str(), "%d OF", &least);
    r.is(least > 0 && least < left, "the strongest play: " + r.says("THIN"));
    r.at("It works on steps, phrases and worlds alike");
    r.turn("THIN", -1);
    r.with("SHIFT", "PRINT");
    r.turn("THIN", -40);
    r.is(has(r.says("THIN"), "OFF"), "back to where it was");
    r.at("pushes every second step late");
    const int swing = r.pj->swing;
    r.hold("KNOBS");
    r.turn("SWING", 5);
    r.letGo("KNOBS");
    r.is(r.pj->swing != swing && r.knob("TEMPO"), "SWING with KNOBS held, and TEMPO again after it");
    r.turn("TEMPO", 0);
    r.press("HAND");
    r.is(r.knob("SWING"), "on HAND too");
    r.press("HOME");
    r.at("**Go to the next**");
    r.press("FACE ON");
    r.is(r.tp.pat == 1, "the next Ground");
    r.press("FACE BACK");
    r.is(r.tp.pat == 0, "and the one before");
    r.at("**Go straight to one**");
    r.press("FACE ON");
    r.is(r.tp.pat == 1, "the next Ground");
    r.press("FACE BACK");
    r.is(r.tp.pat == 0, "and the one before");
    r.press("PLAY");
    r.press("MIX");
    r.hold("HOME");
    r.lane(3);
    r.letGo("HOME");
    r.bars(r.ground().bars + 1);
    r.is(r.tp.pat == 2 && r.ui->mode() == Mode::Mixer && !r.pj->rowLen, "from any page, straight to a Ground");
    r.press("STOP");
    r.press("STOP");
    r.press("FACE ON");
    r.at("**Build the next Ground from this one**");
    r.press("HOME");
    r.press("FACE BACK");
    r.press("FACE BACK");
    r.with("SHIFT", "COPY");
    r.with("SHIFT", "PASTE");
    r.is(r.tp.pat > 0 && !memcmp(r.pj->grounds[0].steps, r.ground().steps, sizeof r.ground().steps) && r.hits(1),
         "a copy in the next empty Ground, and there with it");
    const int made = r.tp.pat;
    r.press("UNDO");
    r.is(groundEmpty(*r.pj, r.pj->grounds[made]), "one UNDO takes it back");
    r.at("**Take it to another song**");
    while (r.tp.pat) r.press("FACE BACK");
    r.with("SHIFT", "PASTE");
    r.is(r.hits(1), "pasted");
    r.at("**Empty it**");
    const Sound kick = r.pj->sounds[0];
    r.with("SHIFT", "CLEAR");
    r.is(r.hits(1), "once is nothing yet");
    r.with("SHIFT", "CLEAR");
    r.is(!r.hits(1) && !r.hits(2) && !memcmp(&kick, &r.pj->sounds[0], sizeof kick),
         "twice, and it is empty; the sounds stay");
    r.hold("HOME");
    r.lane(3);
    r.letGo("HOME");
    r.press("HOME");
    r.press("FACE BACK");
    r.is(r.tp.pat == 1 && r.hits(1) && r.ground().rest > r.pj->grounds[0].rest, "Ground 2 lifts the song");
    r.press("FACE ON");
    r.is(r.tp.pat == 2 && !r.hits(1) && r.ground().rest < r.pj->grounds[0].rest, "Ground 3 breaks it down");
    r.press("PLAY");
    r.bars(r.ground().bars - 1);
    r.hold("FILL");
    r.press("FACE BACK");
    r.bars(1);
    r.letGo("FILL");
    r.is(r.tp.pat == 1, "the break, FILL on its last bar, and back to the lift");
}

void readStep() {
    Reader r("step");
    r.press("PROJECTS");
    r.press("OK");
    r.at("shows when a lane plays");
    r.press("STEPS");
    r.at("**Write**");
    const bool third = r.on(1, 3);
    r.hold("STEPS");
    r.lane(3);
    r.letGo("STEPS");
    r.is(r.on(1, 3) != third && r.ui->keysAre() == KeysAre::Lanes, "STEPS held: its step");
    r.hold("STEPS");
    r.lane(3);
    r.letGo("STEPS");
    r.turned("STEPS");
    r.lane(3);
    r.is(r.on(1, 3) != third, "a lane key turns a step on or off");
    r.at("**Move**");
    r.press("FACE ON");
    r.is(r.ui->stepPage() == 1, "eight steps on");
    r.press("FACE BACK");
    r.is(r.ui->stepPage() == 0, "and back");
    const int one = r.head().len;
    r.head().len = 32;
    r.press("FACE ON");
    r.press("FACE ON");
    r.is(r.ui->stepPage() == 2, "twice, a bar on");
    r.press("FACE BACK");
    r.press("FACE BACK");
    r.is(r.ui->stepPage() == 0, "and back");
    r.head().len = (uint8_t)one;
    r.at("**Length**");
    const int len = r.head().len, next = r.ground().lanes[1].len;
    r.turn("LENGTH", len > 16 ? -1 : 1);
    r.is(r.head().len != len && r.ground().lanes[1].len == next, "every lane its own length");
    r.at("The page follows the music");
    r.press("PLAY");
    r.bars(1);
    r.is(r.ui->stepMode().onMusic(), "with the music");
    r.lane(8);
    r.is(!r.ui->stepMode().onMusic() && r.tp.playing, "a step touched stops the house, not the music");
    r.press("STEPS");
    r.is(r.ui->stepMode().onMusic(), "and back to it");
    r.press("STOP");
    r.press("UNDO");
    r.wait(300);
    r.press("HOME");
    r.hold("SHIFT");
    r.lane(1);
    r.letGo("SHIFT");
    r.turned("STEPS");
    while (r.ui->stepPage()) r.press("FACE BACK");
    if (!r.on(1, 1)) r.lane(1);
    r.at("then hold a step's key, or several");
    r.press("STEPS");
    r.turned("STEPS");
    r.with("SHIFT", "STEPS");
    r.with("SHIFT", "STEPS");
    r.is(r.knob("PATTERN"), "the lane's knobs");
    r.laneDown(1);
    r.wait(500);
    r.is(r.knob("NUDGE") && r.knob("VELOCITY"), "held, the step's");
    r.laneUp(1);
    r.is(r.knob("NUDGE") && r.on(1, 1), "and they stay with it");
    r.press("STEPS");
    r.is(r.knob("PATTERN") && !r.home(), "the page's key: the lane's again");
    const StepCore other = r.st(0, 1);
    const int vel = r.st(0, 0).vel, prob = r.st(0, 0).prob;
    r.laneDown(1);
    r.wait(400);
    r.turn("VELOCITY", -3);
    r.turn("PROB", -3);
    r.laneUp(1);
    r.is(r.st(0, 0).vel != vel && r.st(0, 0).prob != prob && !memcmp(&other, &r.st(0, 1), sizeof other) && r.on(1, 1),
         "only that step changes");
    r.lane(2);
    if (!r.on(1, 2)) r.lane(2);
    const int v2 = r.st(0, 1).vel;
    r.laneDown(1);
    r.laneDown(2);
    r.wait(400);
    r.turn("VELOCITY", -3);
    r.laneUp(1);
    r.laneUp(2);
    r.is(r.st(0, 1).vel != v2 && r.on(1, 1) && r.on(1, 2), "two held change together");
    r.at("A faint lantern is one");
    int at = 1;
    while (at < 8 && r.on(1, at)) ++at;
    if (r.on(1, at)) r.lane(at);
    const uint8_t window = r.st(0, at - 1).energy;
    r.laneDown(at);
    r.wait(500);
    r.turn("ENERGY", 1);
    r.is(r.on(1, at) && r.st(0, at - 1).energy != window, "on an empty step, the first turn puts a note there");
    r.turn("PLAYS", 1);
    r.is(r.st(0, at - 1).cond != 0, "when it plays");
    r.laneUp(at);
    r.is(r.knob("PLAYS"), "and it stays picked");
    r.press("STEPS");

    r.at("make it shorter or longer");
    const uint8_t gate = r.st(0, 0).gate, note = r.notch(0, 0);
    r.laneDown(1);
    r.press("FACE ON");
    r.is(r.st(0, 0).gate > gate, "a step longer");
    r.press("FACE BACK");
    r.laneUp(1);
    r.at("move it an octave");
    r.laneDown(1);
    r.press("LANE UP");
    r.is(r.notch(0, 0) == note + 12, "an octave");
    r.press("LANE DOWN");
    r.laneUp(1);
    r.is(r.notch(0, 0) == note, "and back");
    r.at("copy, paste and remove it");
    r.laneDown(1);
    r.press("COPY");
    r.laneUp(1);
    r.laneDown(7);
    r.press("PASTE");
    r.laneUp(7);
    r.is(r.on(1, 7) && r.st(0, 6).vel == r.st(0, 0).vel, "the step again, somewhere else");
    r.laneDown(7);
    r.press("CLEAR");
    r.laneUp(7);
    r.is(!r.on(1, 7) && r.on(1, 1), "and away");
    r.at("Let go and it stays picked");
    r.lane(1);
    r.lane(1);
    r.laneDown(1);
    r.wait(500);
    r.laneUp(1);
    r.is(r.ui->stepMode().picked(), "held and let go, it stays picked");
    r.marked("COPY");
    r.press("OK");
    r.is(!r.on(1, 1), "the step picked off");
    r.press("OK");
    r.is(r.on(1, 1), "and on");
    r.press("OK");
    r.marked("PASTE");
    r.is(r.on(1, 1), "and the copy on it");
    r.marked("CLEAR");
    r.is(!r.on(1, 1), "taken away");
    r.press("UNDO");
    r.is(r.on(1, 1), "and back");
    r.press("STEPS");
    r.at("1. Hold a step and press the key of a sound page");
    r.laneDown(1);
    r.press("FX");
    r.laneUp(1);
    r.is(r.ui->ps.lockOn, "FX opens its lock");
    r.press("STEPS");
    r.laneDown(1);
    r.press("MIX");
    r.laneUp(1);
    r.is(r.ui->ps.lockOn && has(toast(r), "LOCK"), "its lock opens, and the screen says so");
    r.at("Only this step changes");
    r.turn("LEVEL", -5);
    int first = 0;
    r.is(findLocks(r.ground(), stepPos(0, 0), &first) == 1 && !findLocks(r.ground(), stepPos(0, 1), &first),
         "the step remembers it, the others do not");
    r.marked("CLEAR");
    r.is(!findLocks(r.ground(), stepPos(0, 0), &first), "CLEAR throws its locks away");
    r.at("3. Press {{key:STEPS}} to finish");
    r.press("STEPS");
    r.is(!r.ui->ps.lockOn && r.on(1, 1), "closed, and the step as it was");

    while (r.ui->stepPage()) r.press("FACE BACK");
    r.at("1. Press {{key:PLAY}}, then {{key:REC}}, and tap");
    r.press("HOME");
    r.lane(5);
    r.press("CLEAR");
    r.press("CLEAR");
    r.press("PLAY");
    r.press("REC");
    r.bars(1);
    r.lane(5);
    r.wait(400);
    r.is(r.hits(5) == 1, "what you play is written");
    r.at("2. Press {{key:REC}} or {{key:STOP}} to end");
    r.press("REC");
    r.lane(5);
    r.wait(300);
    r.is(r.hits(5) == 1 && !r.ui->stepRecording(), "REC again, and it is not");
    r.press("REC");
    r.press("STOP");
    r.is(!r.ui->recWaits() && !r.ui->stepRecording(), "STOP ends it too");
    r.at("For a few hits, hold {{key:REC}}");
    r.press("REC");
    r.is(r.ui->recWaits(), "stopped, it waits for PLAY");
    r.press("PLAY");
    r.is(r.ui->stepRecording(), "and writes then");
    r.press("REC");
    r.hold("REC");
    r.lane(6);
    r.letGo("REC");
    r.wait(300);
    r.is(r.hits(6) > 0 && !r.ui->stepRecording(), "held, for just the hits you want");
    r.hold("REC");
    r.press("PLAY");
    r.letGo("REC");
    r.is(r.ui->stepRecording() && r.tp.playing, "PLAY pressed in the hold, and it stays on");
    r.press("REC");
    r.press("REC");
    r.press("REC");
    r.press("STOP");
    r.at("If you can't hear your steps");
    r.hold("SHIFT");
    r.lane(1);
    r.letGo("SHIFT");
    r.turned("STEPS");
    r.turnTo("PATTERN", "PHRASE");
    r.turn("PHRASE", 1);
    r.wait(500);
    r.lane(r.on(1, 2) ? 3 : 2);
    r.is(has(toast(r), "A PHRASE PLAYS THIS LANE"),
         "a step on a phrase lane is not written, and it says why and what changes that");
    r.bars(3);
    r.press("PRINT");
    r.is(heardFrom(r.head()) == SRC_STEPS && r.hits(1), "PRINT makes the phrase steps you can change");
    r.wait(3000);
    const bool was = r.on(1, 5);
    r.lane(5);
    r.is(r.on(1, 5) != was && !has(toast(r), "PLAYS THIS"), "and it is heard from then on");
}

void readNotes() {
    Reader r("notes");
    r.press("PROJECTS");
    r.press("OK");
    const auto own = [&r](int lane, Follow pitch) {   // a lane that plays its own steps, one of them on the first beat
        LaneHead& h = r.ground().lanes[lane - 1];
        setSource(h, SRC_STEPS);
        h.pitch = (uint8_t)pitch;
        if (!r.on(lane, 1)) setStepOn(r.st(lane - 1, 0), true);
    };
    own(1, Follow::Key);
    own(4, Follow::Key);
    own(8, Follow::Key);
    r.at("the lane keys are a keyboard");
    r.hold("SHIFT");
    r.lane(4);
    r.letGo("SHIFT");
    r.press("NOTES");
    r.is(!r.ui->keysOn(), "the page alone: lanes");
    r.hold("NOTES");
    r.wait(300);
    r.is(r.ui->keysOn(), "held, its notes");
    r.letGo("NOTES");
    r.open("NOTES");
    r.turned("NOTES");
    r.is(r.ui->noteLane() && r.ui->noteKeys(), "a lane that follows the key");
    r.is(r.ui->keyNote(7) - r.ui->keyNote(0) == 12, "8 is the octave");
    const int plain = r.ui->keyNote(2);
    r.lane(9);
    r.is(r.ui->keyNote(2) == plain - 12, "9: down");
    r.lane(10);
    r.is(r.ui->keyNote(2) == plain, "10: up");
    r.hold("SHIFT");
    r.is(r.ui->keyNote(2) == plain + 1, "a semitone");
    r.letGo("SHIFT");
    {
        const Ground was = r.ground();
        r.lane(5);
        r.is(!memcmp(&was, &r.ground(), sizeof was), "a key only plays");
    }
    r.at("The next key sets its note");
    r.press("FACE ON");
    r.is(r.ui->stepMode().picked() && r.knob("VELOCITY"), "a hit, and its knobs");
    const int cursor = r.ui->cursor();
    r.lane(5);
    r.is(r.on(4, cursor + 1) && r.notch(3, cursor) == 4 && r.ui->cursor() == cursor,
         "its note, and the frame stays on it");
    r.press("FACE BACK");
    r.press("NOTES");
    r.is(!r.ui->stepMode().picked() && !r.home() && r.knob("BASE"), "and the lane's again");
    r.at("**Write one note after another**");
    r.press("REC");
    r.lane(3);
    const int at = r.ui->cursor();
    r.is(r.on(4, at + 1) && r.notch(3, at) == 2, "written");
    r.laneDown(6);
    const int next = r.ui->cursor();
    const uint8_t shorter = r.st(3, next).gate;
    r.press("FACE ON");
    r.is(r.st(3, next).gate > shorter, "held, a step longer");
    r.laneUp(6);
    r.is(next == (at + 1) % r.head().len && r.notch(3, next) == 5, "the next one goes after it");
    r.press("OK");
    r.is(!r.on(4, next + 1), "OK takes it off");
    r.press("REC");
    r.press("HOME");
    r.at("On a synth lane, press");
    r.lane(10);
    r.press("CLEAR");
    r.press("CLEAR");
    makeSound(r.sound(9), core::unit::Sampler, engines::paramsOf);
    r.press("SOUNDS");
    r.turnTo("ROLE", "LEAD");
    r.press("OK");
    r.is(has(toast(r), "TYPE: SYNTH LANE"), "on a sampler lane the shelf says what to turn");
    r.hold("KNOBS");
    r.turn("TYPE", 1);
    r.letGo("KNOBS");
    r.is(r.says("TYPE") == "PRISM", "a synth lane");
    r.turnTo("ROLE", "LEAD");
    r.turn("SCROLL", 1);
    r.press("OK");
    r.is(r.snd().role == (uint8_t)Role::Lead, "a lead sound");
    r.with("SHIFT", "NOTES");
    r.is(r.ui->noteLane() && r.ui->keysOn(), "a lead follows the key by itself");
    r.press("PLAY");
    r.press("REC");
    r.bars(1);
    r.lane(3);
    r.wait(200);
    r.lane(6);
    r.wait(400);
    std::set<int> notes;
    for (int i = 1; i <= r.head().len; ++i)
        if (r.on(10, i)) notes.insert(r.notch(9, i - 1));
    r.is(notes == std::set<int>{2, 5}, "each note stays where it fell");
    r.press("HOME");
    const int before = r.hits(10);
    r.lane(10);
    r.wait(400);
    r.is(r.hits(10) >= before, "on HOME a lane key plays only the lane's own note");
    r.open("NOTES");
    r.press("REC");
    r.is(!r.ui->stepRecording(), "done");
    for (int i = 0; i < 4 && r.hits(10); ++i) r.press("UNDO");
    r.is(!r.hits(10), "UNDO takes the notes back");
    r.press("STOP");
    r.press("HOME");
    r.hold("SHIFT");
    r.lane(1);
    r.letGo("SHIFT");
    r.at("Pick a hit with {{key:FACE ON}}");
    r.press("NOTES");
    r.press("FACE ON");
    r.at("`RAISE VOICES, MIDI` means");
    r.press("NOTES");
    r.press("FACE ON");
    r.is(r.knob("CHORD"), "the knob with the chord");
    r.turn("CHORD", 1);
    r.is(!has(r.says("CHORD"), "OFF"), "a chord: " + r.says("CHORD"));
    r.turn("CHORD", -1);
    r.press("FACE ON");
    r.turn("CHORD", 1);
    r.is(!r.knob("SLIDE"), "a chord takes the knob");
    r.turn("VOICING", 1);
    r.is(has(r.says("VOICING"), "1ST INV"), "turned over: " + r.says("VOICING"));
    r.turn("SPREAD", 1);
    r.is(has(r.says("SPREAD"), "OPEN"), "opened: " + r.says("SPREAD"));
    r.turn("STRUM", 1);
    r.turn("CHORD", -1);
    r.is(r.knob("SLIDE"), "and gives it back");
    r.at("The note before bends into this one");
    r.head().arp.mode = 0;
    r.is(r.knob("SLIDE"), "no chord: SLIDE");
    const int hit = r.ui->cursor(), whole = r.snd().colour[engines::colour::SLIDE];
    r.turn("SLIDE", 6);
    r.is(r.snd().colour[engines::colour::SLIDE] == whole && slideOn(r.ground(), *r.pj, 0, hit) > whole,
         "only the way into that hit: " + r.says("SLIDE"));
    r.turn("GATE", -1);
    r.at("the notes slide by what");
    r.press("NOTES");
    r.turnTo("SLIDE", "OFF", -1);
    r.turn("SLIDE", 12);
    r.is(r.snd().colour[engines::colour::SLIDE] > 0, "the whole lane: " + r.says("SLIDE"));
    r.turn("ARP", 1);
    r.is(!r.knob("SLIDE"), "an arpeggio takes the seat");
    r.turnTo("ARP GATE", "100%");
    r.turn("ARP", -1);
    r.is(r.knob("SLIDE"), "and gives it back");
    makeSound(r.sound(7), core::unit::Sampler, engines::paramsOf);
    r.press("HOME");
    r.hold("SHIFT");
    r.lane(8);
    r.letGo("SHIFT");
    r.press("NOTES");
    int first = 0;
    r.press("FACE ON");
    r.turn("STEP SAMPLE", 1);
    r.is(findLocks(r.ground(), stepPos(7, r.ui->cursor()), &first) == 1, "one hit, a sample of its own");
}

void readSource() {
    Reader r("source");
    r.press("PROJECTS");
    r.press("OK");
    r.at("to choose what plays the lane");
    r.turned("STEPS");
    r.is(r.ui->mode() == Mode::Step, "its page");
    for (const char* s : {"EUCLID", "PHRASE", "FOLLOW LANE"}) r.turnTo("PATTERN", s);
    r.at("Your own steps wait underneath");
    for (int l : {0, 1, 2}) setSource(r.ground().lanes[l], SRC_STEPS);   // (the demo's own lanes may be in a World)
    {
        r.hold("SHIFT");
        r.lane(1);
        r.letGo("SHIFT");
        const LaneHead own = r.ground().lanes[0];
        const int hits = r.hits(1);
        int passed = 0;
        for (int k = 0; k < 2; ++k) {
            r.turn("PATTERN", 1);
            passed += heardFrom(r.ground().lanes[0]) != heardFrom(own);
        }
        r.is(!passed, "the patterns passed are never the lane's");
        r.wait(200);
        r.is(heardFrom(r.ground().lanes[0]) == SRC_PHRASE, "the hand rests, and the lane takes it");
        r.turnTo("PATTERN", "YOUR STEPS", -1);
        r.is(!memcmp(&r.ground().lanes[0], &own, sizeof own) && r.hits(1) == hits,
             "turned back: all its steps, at their own length");
        r.turnTo("PATTERN", "EUCLID");
        r.wait(2000);
        r.turnTo("PATTERN", "PHRASE");
        r.wait(2000);
        r.turn("PHRASE", 1);
        r.wait(2000);
        r.press("UNDO");
        r.is(!memcmp(&r.ground().lanes[0], &own, sizeof own), "one UNDO, however many were tried");
        r.hold("SHIFT");
        r.lane(2);
        r.letGo("SHIFT");
    }
    r.at("A world can play the lane too");
    r.press("WORLD");
    r.is(r.knob("LANE IN"), "the world's page");
    r.turned("STEPS");
    {
        r.hold("SHIFT");
        r.lane(5);
        r.letGo("SHIFT");
        r.turnTo("PATTERN", "YOUR STEPS", -1);
        const Ground own = r.ground();
        r.turnTo("PATTERN", "EUCLID");
        r.is(r.head().under == SRC_EUCLID && !memcmp(own.steps, r.ground().steps, sizeof own.steps), "the steps wait");
        r.turnTo("PATTERN", "YOUR STEPS", -1);
        r.is(!memcmp(&own, &r.ground(), sizeof own), "and come back");
        r.turnTo("PATTERN", "EUCLID");
        const int hits = r.hits(5);
        r.lane(2);
        r.is(r.head().under == SRC_STEPS && abs(r.hits(5) - hits) == 1, "its hits are steps, one switched");
    }
    r.at("What the lane just played becomes its steps");
    r.hold("SHIFT");
    r.lane(3);
    r.letGo("SHIFT");
    r.turnTo("PATTERN", "PHRASE");
    r.press("PLAY");
    r.bars(4);
    r.press("PRINT");
    r.is(heardFrom(r.head()) == SRC_STEPS && r.hits(3), "after the fact, it is the lane's steps");
    r.at("To make a phrase of your own");
    r.hold("SHIFT");
    r.lane(1);
    r.letGo("SHIFT");
    r.turnTo("PATTERN", "YOUR STEPS", -1);
    if (!r.hits(1)) r.lane(1);
    r.press("HOME");
    r.press("STEPS");
    r.turned("STEPS");
    r.marked("PRINT");
    r.is(has(toast(r), "MINE 1"), "kept: " + toast(r));
    r.hold("SHIFT");
    r.lane(2);
    r.letGo("SHIFT");
    r.turnTo("PATTERN", "PHRASE");
    r.turnTo("KIND", "KICK", -1);
    r.turnTo("PHRASE", "MINE 1");
    r.is(has(r.says("PHRASE"), "MINE 1"), "and another lane can play it: " + r.says("PHRASE"));
    for (const char* s : {"YOUR STEPS", "EUCLID", "PHRASE", "FOLLOW LANE"}) {
        r.turnTo("PATTERN", s, s[0] == 'Y' ? -1 : 1);
        r.is(r.knob("LEAN"), std::string("whatever plays it: ") + s);
    }
    r.turn("LEAN", 60);
    r.is(r.says("LEAN") == "+50%", "half a step late: " + r.says("LEAN"));
    r.turn("LEAN", -60);
    r.is(r.says("LEAN") == "-50%", "half a step early: " + r.says("LEAN"));
    r.turnTo("LEAN", "ON GRID");
    r.turnTo("PATTERN", "YOUR STEPS", -1);
    r.turn("LEAN", 5);
    r.laneDown(2);
    r.wait(500);
    r.is(r.says("NUDGE") == "ON GRID", "a step keeps its own: " + r.says("NUDGE"));
    r.turn("NUDGE", 1);
    r.turn("NUDGE", -1);
    r.laneUp(2);
    r.press("STEPS");
    r.turnTo("LEAN", "ON GRID", -1);
    r.at("at another speed while everything else goes on");
    for (const char* v : {"HALF", "DOUBLE"}) {
        r.turnTo("RATE", v);
        r.is(r.says("RATE") == v, "a click further: " + r.says("RATE"));
    }
    r.turnTo("RATE", "NORMAL", -1);
    r.is(r.says("RATE") == "NORMAL", "and back: " + r.says("RATE"));
    r.press("HOME");
    r.turned("STEPS");
    for (const char* s : {"YOUR STEPS", "EUCLID", "PHRASE", "FOLLOW LANE"}) {
        r.turnTo("PATTERN", s, s[0] == 'Y' ? -1 : 1);
        r.is(r.knob("LILT"), std::string("whatever plays it: ") + s);
    }
    r.is(r.says("LILT") == "OFF", "off in the middle: " + r.says("LILT"));
    r.turn("LILT", 40);
    r.is(r.says("LILT") == "100%", "to the right, as far as it goes: " + r.says("LILT"));
    r.turn("LILT", -20);
    r.is(r.says("LILT") == "OFF", "back in the middle it is off: " + r.says("LILT"));
    r.turn("LILT", -8);
    r.is(r.says("LILT") == "40%", "to the left: " + r.says("LILT"));
    r.turnTo("LILT", "OFF");

    const auto pick = [&](int lane) {
        r.hold("SHIFT");
        r.lane(lane);
        r.letGo("SHIFT");
    };
    pick(7);
    for (int l : {7, 8}) {   // two synth lanes, the tune's with steps
        setEngine(*r.pj, l - 1, core::unit::Prism, engines::paramsOf);
        setSource(r.ground().lanes[l - 1], SRC_STEPS);
    }
    pick(8);
    r.at("set {{knob:STEPS/PATTERN}} to `FOLLOW LANE`");
    r.press("HOME");
    r.press("STEPS");
    r.turnTo("PATTERN", "FOLLOW LANE");
    r.turnTo("LANE", "7", -1);
    r.at("turn {{knob:NOTES/PITCH}} to `IN KEY`");
    r.pj->scale = 0;
    r.press("NOTES");
    r.turnTo("PITCH", "OWN NOTES", -1);
    r.turnTo("PITCH", "IN KEY");
    r.is(has(r.says("PITCH"), "SCALE OFF"), "it says so: " + r.says("PITCH"));
    r.press("HARMONY");
    r.press("KNOBS");
    r.turnTo("SCALE", "MAJOR");
    r.press("NOTES");
    r.is(r.says("PITCH") == "IN KEY", "and then not: " + r.says("PITCH"));
    r.at("until both lanes play the same note");
    // the tune: the scale of A major, a step a note
    r.pj->key = 9;
    LaneHead& tune = r.ground().lanes[6];
    tune.pitch = (uint8_t)Follow::Key;
    tune.root = 60;
    tune.base = 0;
    tune.len = 8;
    for (int i = 0; i < 8; ++i) {
        setStepNotch(*r.pj, r.ground(), 6, i, i);
        setStepOn(stepAt(r.ground(), 6, i), true);
    }
    struct Notes : QuietSink {
        std::vector<int> of[kLanes];
        int32_t noteOn(const app::NoteStart& n, int) override {
            of[n.part].push_back(n.pitch);
            return 0;
        }
    };
    const auto above = [&](int degrees) {   // lane 8 is that many notes of the scale over lane 7, on every note
        static constexpr int kMajor[] = {0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19};
        Notes n;
        Transport tp;
        tp.playing = true;
        Sequencer seq(*r.pj, tp, n);
        seq.setSampleRate(48000);
        for (int b = 0; b < 400; ++b) seq.process(128, b * 8 / 3);
        const auto degree = [](int note) {   // counted from A3; -1 off the scale
            for (int d = 0; d < (int)std::size(kMajor); ++d)
                if (note == 57 + kMajor[d]) return d;
            return -1;
        };
        bool right = n.of[6].size() >= 8 && n.of[7].size() >= 8;
        for (int i = 0; right && i < 8; ++i)
            right = degree(n.of[6][i]) >= 0 && degree(n.of[7][i]) == degree(n.of[6][i]) + degrees;
        return right;
    };
    r.turnTo("ROOT", "C4", r.pj->grounds[r.tp.pat].lanes[7].root > 60 ? -1 : 1);
    r.is(above(0), "the same notes");
    r.turn("ROOT", 4);
    r.is(above(2), "a third up, in the scale");
    r.turn("ROOT", 3);
    r.is(above(4), "a fifth up, in the scale");
}

void readWorlds() {
    Reader r("worlds");
    const auto slot = [&] {
        worlds::SlotView v;
        int s = -1;
        uint8_t c = 0;
        r.ui->worldView(v, s, c);
        return s;
    };
    r.lane(2);
    r.turned("STEPS");
    r.lane(1);
    if (!r.on(2, 1)) r.lane(1);
    r.press("HOME");
    r.lane(4);
    r.at("Pick a lane and press");
    r.press("WORLD");
    r.is(r.knob("LANE IN") && r.knob("PART"), "the lane's knobs");
    r.at("runs along the worlds");
    const LaneHead own = r.head();
    r.turnTo("LANE IN", "NO WORLD", -1);
    r.wait(400);
    r.is(!r.head().over, "NO WORLD is the first stop");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.is(r.head().over && r.head().under == own.under, "the lane is in, its own rhythm underneath");
    r.press("PLAY");
    r.bars(1);
    r.wait(300);
    r.turn("LANE IN", -1);
    r.wait(400);
    r.is(r.tp.seat[3] != 0, "playing, it waits");
    r.bars(1);
    r.is(!r.tp.seat[3], "for the bar line");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.is(!r.tp.seat[3], "and to go in");
    r.bars(1);
    r.is(r.tp.seat[3] != 0, "the same");
    r.press("STOP");
    const std::string part = r.says("PART");
    r.turn("PART", 1);
    if (r.says("PART") == part) r.turn("PART", -1);
    r.is(r.says("PART") != part, "another part of the world");
    r.at("is what its own rhythm does meanwhile");
    for (const char* s : {"REST", "PLAY TOO", "ON HITS", "IN GAPS"}) r.turnTo("STEPS", s, s[0] == 'R' ? -1 : 1);
    r.turnTo("STEPS", "REST", -1);
    r.head().pitch = (uint8_t)Follow::Key;
    r.turn("RANGE", 2);
    r.turn("RANGE", -2);
    r.at("Look around as long as you like");
    r.press("HOME");
    r.press("WORLD");
    const LaneHead came = r.head();
    for (int i = 0; i < 3; ++i) {
        r.turn("LANE IN", 1);
        r.wait(400);
    }
    r.is(r.ground().lanes[3].over, "another world");
    r.press("UNDO");
    r.is(!memcmp(&r.head(), &came, sizeof came), "one UNDO, however many were tried");
    r.at("To move several lanes");
    r.hold("WORLD");
    r.lane(5);
    r.lane(6);
    r.lane(6);
    r.letGo("WORLD");
    r.is(r.ground().lanes[4].over && !r.ground().lanes[5].over && r.ui->mode() == Mode::World,
         "one goes in, and one tapped twice stays");
    r.press("UNDO");
    r.is(!r.ground().lanes[4].over && r.head().over, "UNDO takes back what the hold did");
    r.at("go from one to the next");
    r.lane(5);
    r.turn("LANE IN", 3);
    r.wait(400);
    r.lane(4);
    const int a = slot();
    r.press("FACE ON");
    r.is(slot() != a, "the other world");
    r.press("FACE BACK");
    r.is(slot() == a, "and back");
    r.turnTo("LANE IN", "LOOM");
    r.wait(400);
    r.turn("WEAVE", 20);
    const std::string twill = r.says("WEAVE");
    r.turn("WEAVE", -1);
    r.is(r.says("WEAVE") != twill, "each click is another setting");
    r.turn("WEAVE", 1);
    r.is(!r.dim("REPEAT"), "REPEAT is there on a wide weave");
    r.turn("REPEAT", 1);
    r.turn("WEAVE", -20);
    r.is(r.says("WEAVE") == "PLAIN" && r.knob("REPEAT") && r.dim("REPEAT"), "and is dimmed on a plain one");
    r.at("for how the world runs");
    r.press("KNOBS");
    r.is(r.knob("PRESET") && r.knob("CYCLE"), "a tap, and the knobs are how it runs");
    r.press("OK");
    r.is(!r.knob("PRESET"), "OK, and back");
    r.press("KNOBS");
    const auto w = [&]() -> WorldSetup& { return r.ground().worlds[r.head().world]; };
    const WorldSetup fresh = w();
    r.turn("PRESET", 1);
    if (!memcmp(fresh.knobs, w().knobs, sizeof fresh.knobs)) r.turn("PRESET", -1);
    r.is(memcmp(fresh.knobs, w().knobs, sizeof fresh.knobs), "PRESET sets its knobs");
    r.turn("SEED", 1);
    r.is(fresh.seed != w().seed, "SEED deals it again");
    r.turn("HEARS", 1);
    r.turn("HEARS", -1);   // (Loom hears nothing, and says so)
    r.turn("QUANTIZE", 1);
    r.turn("GRID", 1);
    r.turn("CYCLE", 1);
    r.turn("CYCLE", -1);
    r.turn("MISCHIEF", 1);
    r.is(w().mischief > 0, "a little of it");
    r.turn("MISCHIEF", -1);
    r.is(w().mischief == 0, "and none");
    r.press("KNOBS");
    r.is(!r.knob("PRESET"), "and back");
    r.at("About Aftershock");
    r.turnTo("LANE IN", "AFTERSHOCK", -1);
    r.wait(400);
    r.is(w().hear < cap::kLanes && r.hits(w().hear + 1), "it starts on the first lane that plays");
    r.press("KNOBS");
    const uint8_t on = w().hear;
    r.turn("HEARS", 1);
    if (w().hear == on) r.turn("HEARS", -1);
    r.is(w().hear != on, "and HEARS moves it to another");
    r.press("KNOBS");
    r.turn("PART", -2);
    r.is(r.says("PART") == "FIRST", "PART begins at the first answer");
    r.turn("PART", 1);
    r.is(r.says("PART") == "SECOND", "then the second");
    r.turn("PART", 1);
    r.is(r.says("PART") == "TAIL", "then every one after those");
    namespace yard = worlds::switchyard;
    worlds::SlotView v;
    const auto look = [&]() -> const yard::State& {
        int s = -1;
        uint8_t c = 0;
        r.ui->worldView(v, s, c);
        return *reinterpret_cast<const yard::State*>(v.state);
    };
    const auto plays = [&] {
        const yard::State& s = look();
        return yard::heard(s, &v.hand, v.ran());
    };
    r.at("About Switchyard");
    r.turnTo("LANE IN", "SWITCHYARD");
    r.wait(400);
    r.hold("WORLD");
    r.lane(2);
    r.lane(3);
    r.letGo("WORLD");
    int aboard = 0;
    for (const LaneHead& h : r.ground().lanes) aboard += rideOf(h) != 0;
    r.is(aboard == 3, "held, and the drums tapped get on: " + std::to_string(aboard));
    r.at("The doors");
    r.turn("SHUNT", -9);
    r.press("PLAY");
    r.with("SHIFT", "WORLD");
    r.is(r.ui->keysAre() == KeysAre::Doors, "the lane keys are its doors");
    r.bars(2);
    r.is(!yard::awayFrom(look().order) && !plays().held, "nobody swaps by themselves now");
    r.laneDown(3);
    r.wait(1500);
    r.is(plays().held && plays().door == 2, "a door held keeps its tram coming");
    r.laneUp(3);
    r.bars(1);
    r.is(!plays().held && plays().door == yard::doorAt(look(), v.ran()),
         "let go, and the song is where it would have been");
    r.lane(9);
    r.bars(1);
    r.is(yard::awayFrom(look().order) == 2, "9 swaps two trams: " + std::to_string(yard::awayFrom(look().order)));
    r.lane(10);
    r.bars(2);
    r.is(!yard::awayFrom(look().order), "10 sends everyone home");
    const int was = r.ui->sel();
    r.hold("SHIFT");
    r.lane(was == 4 ? 6 : 5);
    r.letGo("SHIFT");
    r.is(r.ui->sel() != was, "with SHIFT held the keys are lanes");
}

void readEnergy() {
    Reader r("energy");
    makeDemo(*r.pj);
    r.at("sets where the Ground rests");
    for (const char* s : {"BREAK", "GROUND", "LIFT", "PEAK"}) r.turnTo("ENERGY", s, s[0] == 'B' ? -1 : 1);
    // (how hard: tests/play/test_steps.cpp peakTests)
    r.press("PLAY");
    r.bars(1);
    r.is(r.tp.energy == EN_PEAK, "it plays at Peak");
    r.press("STOP");
    r.turnTo("ENERGY", "GROUND", -1);
    r.at("**Build up**");
    r.press("PLAY");
    r.bars(1);
    r.hold("FILL");
    r.wait(500);
    r.lane(3);
    r.is(r.ui->sel() == 2, "a lane key accents its lane");
    r.wait(1200);
    r.is(r.tp.energy > EN_GROUND, "it climbs");
    r.letGo("FILL");
    r.bars(2);
    r.is(r.tp.energy == EN_GROUND, "and comes home");
    r.at("**Drain**");
    r.hold("SHIFT");
    r.hold("FILL");
    r.bars(1);
    r.is(r.tp.energy < EN_GROUND, "it drains");
    r.letGo("FILL");
    r.letGo("SHIFT");
    r.bars(2);
    const auto light = [&] {
        UiFrameState f;
        r.ui->frame(f);
        return f.moments;
    };
    r.press("HOME");
    r.hold("FILL");
    r.wait(1000);
    r.is(light().climb > 0.0f, "light climbs");
    r.letGo("FILL");
    r.bars(2);
    r.is(light().climb == 0.0f, "and is gone");
    r.turnTo("ENERGY", "BREAK", -1);
    r.bars(2);
    r.is(light().shade == 1.0f, "BREAK is dark");
    r.turnTo("ENERGY", "GROUND");
    r.bars(2);
    r.is(light().shade == 0.0f, "and light again");
}

void readHarmony() {
    Reader r("harmony");
    r.at("has the Ground's chords");
    r.press("HARMONY");
    r.is(r.ui->mode() == Mode::Info && r.ui->face() == 0, "its first face");
    Progression& p = r.ground().prog;
    p.length = 2;
    p.slots[1] = p.slots[0];
    r.at("**Walk along them**");
    r.press("FACE ON");
    r.is(r.ui->harmonyCursor() == 1 && r.ui->face() == 0, "the next chord");
    r.press("FACE BACK");
    r.is(r.ui->harmonyCursor() == 0, "and back");
    r.is(r.knob("CHORD") && r.knob("STACK") && r.knob("BARS") && r.knob("BASS"), "the knobs are that chord's own");
    r.press("FACE ON");
    r.at("**Add one**");
    r.press("FACE ON");
    r.is(r.ui->harmonyCursor() == 2, "the berth past the last chord");
    r.turn("CHORD", 1);
    r.is(p.length == 3 && p.slots[2].degree == p.slots[1].degree + 1 && r.ui->harmonyCursor() == 2 &&
             r.ui->harmonySlot() == 2,
         "CHORD turned there ties up a chord, one on from the last, and you stand on it");
    r.press("UNDO");
    r.is(p.length == 2 && r.ui->harmonyCursor() == 2, "UNDO takes it away, and you are at the berth again");
    r.press("REC");
    r.hold("HARMONY");
    r.lane(4);
    r.letGo("HARMONY");
    r.is(p.length == 3 && p.slots[2].degree == 3, "a chord played with REC on ties up one more");
    r.press("REC");
    r.press("UNDO");
    if (p.length == 3) r.press("UNDO");
    r.press("FACE BACK");
    r.marked("COPY");
    r.marked("PASTE");
    r.is(p.length == 3 && p.slots[2].degree == p.slots[1].degree, "a copy is tied up");
    r.marked("CLEAR");
    r.is(p.length == 2, "and untied");
    while (r.ui->harmonyCursor() != 1) r.press("FACE BACK");
    r.at("**Take one away**");
    r.marked("COPY");
    r.marked("PASTE");
    r.is(p.length == 3, "one more");
    r.marked("CLEAR");
    r.is(p.length == 2, "and it is gone");
    while (r.ui->harmonyCursor() != 1) r.press("FACE BACK");
    r.at("**Borrow one**");
    r.press("OK");
    r.is(p.slots[1].flags & kSlotBorrow, "borrowed");
    r.press("OK");
    r.is(!(p.slots[1].flags & kSlotBorrow), "and put back");
    r.at("**Set the key**");
    r.press("KNOBS");
    r.is(r.knob("KEY") && r.knob("SCALE") && r.knob("RATE"), "a level up");
    r.turnTo("TURNAROUND", "ON");
    r.is(p.turnaround, "on");
    r.press("KNOBS");
    r.is(r.knob("CHORD"), "and the chord's own again");
    r.press("PLAY");
    r.bars(1);
    r.hold("FILL");
    r.wait(1000);
    r.is(r.tp.chordDegree == 4, "the last bar of a held FILL plays the fifth chord");
    r.letGo("FILL");
    r.bars(1);
    r.is(r.tp.chordDegree == 0, "and the bar line comes home");
    r.bars(1);
    r.at("on any page, and lane keys 1 to 7 are the chords");
    r.press("HOME");
    const auto chord = [&](int key) {
        r.hold("HARMONY");
        r.lane(key);
        r.letGo("HARMONY");
    };
    chord(5);
    r.bars(1);
    r.is(r.tp.chordDegree == 4 && r.home(), "a chord on the bar, and the page stays");
    r.lands("16TH");
    r.bars(1);
    r.wait(200);
    chord(6);
    r.wait(250);
    r.is(r.tp.chordDegree == 5, "sooner, where LANDS says");
    r.lands("BAR");
    r.bars(2);
    chord(8);
    r.bars(1);
    r.is(r.tp.chordDegree == 5, "8 is the last one again");
    r.at("the chords you play are written");
    r.open("HARMONY");
    r.with("SHIFT", "HARMONY");
    r.is(r.ui->onChords() && r.ui->keysAre() == KeysAre::Chords, "HARMONY, and its chords");
    r.bars(1);
    const int lane = r.ui->sel();
    r.lane(3);
    r.bars(1);
    r.is(r.tp.chordDegree == 2 && r.ui->sel() == lane, "a chord from the page, and the lane stays picked");
    r.press("STOP");
    const int slot = r.ui->harmonyCursor();
    const int was = p.slots[slot].degree;
    r.sounded();
    r.lane(6);
    r.is(p.slots[slot].degree == was && r.ui->harmonyCursor() == slot, "stopped: heard, and nothing written");
    r.press("REC");
    r.lane(6);
    r.is(p.slots[slot].degree == 5 && r.ui->harmonyCursor() != slot,
         "with REC on written where you stand, and on to the next");
    r.press("REC");
    r.press("UNDO");
    r.press("PLAY");
    r.bars(1);
    r.at("says how the lane's notes are read");
    r.press("NOTES");
    for (const char* s : {"OWN NOTES", "IN KEY", "TO CHORD", "FOLLOWS KEY", "FOLLOWS CHORD", "AUTO"})
        r.turnTo("PITCH", s, s[0] == 'O' ? -1 : 1);
}

// ---- Sound

void readSounds() {
    Reader r("sounds");
    r.press("PROJECTS");
    r.press("OK");
    r.at("is one long shelf");
    r.lane(1);
    r.press("SOUNDS");
    r.is(r.ui->mode() == Mode::Browse, "the shelf");
    r.at("and stop: you hear it");
    r.turnTo("ROLE", "ALL", -1);
    r.turn("SCROLL", 2);
    {
        const size_t n = r.sv.previews.size();
        r.turn("SCROLL", 1);
        r.wait(1000);
        r.is(r.sv.previews.size() > n, "stop, and it plays");
    }
    r.press("HOME");
    r.press("SOUNDS");
    r.at("Leave, and the lane");
    r.turnTo("ROLE", "ALL", -1);
    const int all = r.ui->browseCount();
    r.press("PLAY");
    const Sound own = r.snd();
    const size_t heard = r.sv.previews.size();
    r.turn("SCROLL", 3);
    r.wait(1000);
    r.is(r.sv.previews.size() > heard && !memcmp(&own, &r.snd(), sizeof own),
         "scroll and stop, and it plays; nothing is changed");
    const int over = r.sv.previewsOver;
    r.press("HOME");
    r.wait(50);
    r.is(r.sv.previewsOver == over + 1, "leave, and the lane has its own sound back");
    r.press("SOUNDS");
    r.turnTo("ROLE", "ALL", -1);
    r.turn("SCROLL", 3);
    r.wait(1000);
    r.press("OK");
    r.is(memcmp(&own, &r.snd(), sizeof own), "until OK");
    r.press("UNDO");
    r.press("HOME");
    r.at("for the whole shelf");
    r.press("HOME");
    r.press("SOUNDS");
    r.turn("SCROLL", 1);
    r.press("OK");
    r.is(memcmp(&own, &r.snd(), sizeof own) && r.ui->mode() == Mode::Browse, "kept, and the shelf stays");
    r.press("UNDO");
    r.is(own.engine == r.snd().engine && !memcmp(own.params, r.snd().params, sizeof own.params),
         "UNDO brings the old one back");
    r.press("HOME");
    r.press("SOUNDS");
    r.turn("ROLE", 1);
    r.is(r.ui->browseCount() < all, "a role is a part of the shelf");
    const int row = r.ui->browseIdx();
    r.press("FACE ON");
    r.is(r.ui->browseIdx() == row + 1, "the next sound");
    r.press("FACE BACK");
    r.is(r.ui->browseIdx() == row, "and the one before");
    {
        const int l = r.ui->sel();
        r.press("LANE DOWN");
        r.is(r.ui->sel() == l + 1 && r.ui->mode() == Mode::Browse, "the next lane's shelf");
        r.press("LANE UP");
        r.is(r.ui->sel() == l, "and back");
    }
    r.press("HOME");
    r.press("SOUNDS");
    r.turnTo("ROLE", "ALL", -1);
    const auto place = [&r](int (*of)(int)) { return of(r.ui->browseItem(r.ui->browseIdx())); };
    r.turn("BRIGHT", -200);
    const int dark = place(presetBright);
    r.turn("BRIGHT", 3);
    r.is(place(presetBright) >= dark, "a brighter one");
    r.turn("LENGTH", -200);
    const int brief = place(presetLength);
    r.turn("LENGTH", 1);
    const int one = r.ui->browseIdx();
    r.is(place(presetLength) >= brief, "a longer one");
    r.turn("LENGTH", 1);
    r.turn("LENGTH", -1);
    r.is(r.ui->browseIdx() == one, "back over the same sounds");
    const BrowseMode& shelf = r.ui->browse();
    for (int k = 0; k < BrowseMode::kHeard + 2; ++k) {
        r.turn("SCROLL", k ? 1 : -200);
        r.wait(400);
    }
    r.is(r.ui->trying() == r.ui->part() && shelf.heard(0) == shelf.item(shelf.idx()) &&
             shelf.heard(BrowseMode::kHeard - 1) >= 0 && shelf.heard(BrowseMode::kHeard) < 0,
         "on trial, with the last five behind it");
    r.press("HOME");
    r.wait(50);
    r.is(r.ui->trying() < 0, "gone home");
    r.at("**Vary a sound**");
    {
        const Sound was = r.snd();
        r.press("SOUNDS");
        const auto vary = [&](int by) {
            r.hold("KNOBS");
            r.turn("VARY", by);
            r.letGo("KNOBS");
            r.wait(400);
        };
        vary(5);
        r.is(r.ui->browse().varied() == 5 && !memcmp(&was, &r.snd(), sizeof was), "heard, not kept");
        r.press("OK");
        const Sound first = r.snd();
        r.is(memcmp(first.params, was.params, sizeof was.params) != 0, "OK keeps it");
        r.is(!r.ui->browse().varied(), "and VARY is home");
        r.press("UNDO");
        vary(5);
        r.press("OK");
        r.is(memcmp(first.params, r.snd().params, sizeof was.params) != 0, "another direction");
        r.press("UNDO");
    }
    r.at("the sample you stop on");
    {
        const Project was = *r.pj;
        const int lane = r.ui->part();
        r.press("HOME");
        makeSound(r.sound(lane), core::unit::Sampler, engines::paramsOf);
        const Sound own = r.snd();
        r.press("PLAY");
        r.bars(1);
        const auto rest = [&] {
            const size_t n = r.sv.trials.size();
            r.press("HOME");
            r.press("SOUNDS");
            r.turnTo("ROLE", "ALL", -1);
            r.turn("SCROLL", 3);
            r.wait(1000);
            return r.sv.trials.size() > n && r.sv.trials.back().part == lane;
        };
        r.is(rest(), "the lane plays it");
        r.is(!memcmp(&own, &r.snd(), sizeof own), "and the song is as it was");
        r.at("**Keep it**");
        r.press("OK");
        r.is(r.snd().params[Rig::kSmpKey] != own.params[Rig::kSmpKey], "OK, and it is the lane's");
        r.press("UNDO");
        r.press("HOME");
        r.at("**Go back to the lane's own**");
        for (const char* back : {"UNDO", "STOP", "HOME", "LANE DOWN"}) {
            if (!r.tp.playing) r.press("PLAY");
            r.is(rest(), "tried again");
            const int over = r.sv.previewsOver;
            r.press(back);
            r.wait(50);
            r.is(r.sv.previewsOver > over && !memcmp(&own, &r.sound(lane), sizeof own),
                 std::string(back) + ": the lane plays its own");
            r.press("HOME");
            r.lane(lane + 1);
        }
        if (!r.tp.playing) r.press("PLAY");
        *r.pj = was;
    }
    r.at("goes to the kits");
    r.press("HOME");
    r.with("SHIFT", "SOUNDS");
    r.is(r.ui->browseKits(), "the kits");
    const int group = r.ui->browse().kitPlace(r.ui->browseIdx()).group;
    r.turn("GROUP", 1);
    r.is(r.ui->browse().kitPlace(r.ui->browseIdx()).group != group, "GROUP: the next group of kits");
    r.turn("GROUP", -1);
    r.bars(1);
    r.wait(200);
    r.turn("SCROLL", 1);
    const Sound kick = r.pj->sounds[0];
    r.press("OK");
    r.is(!memcmp(&kick, &r.pj->sounds[0], sizeof kick), "not yet");
    r.bars(1);
    r.wait(300);
    r.is(memcmp(&kick, &r.pj->sounds[0], sizeof kick), "a kit, on the bar");
    r.press("STOP");
    r.at("left past `KITS` for `FILES`");
    r.sv.lib = r.lib;
    r.sv.moreFiles = {"DRUMS/a.txt", "DRUMS/Thud.wav"};
    static char paths[256];
    r.lib->pathRoom = [](int bytes) { return bytes <= (int)sizeof paths ? paths : nullptr; };
    r.press("HOME");
    r.press("SOUNDS");
    r.turnTo("ENGINE", "FILES", -1);
    r.wait(100);
    const Dig& files = r.ui->browse().dig();
    const auto findKind = [&](FileKind k) {
        for (int i = 0; i < files.count() && files.kind(r.ui->browseIdx()) != k; ++i) r.turn("SCROLL", 1);
        return files.kind(r.ui->browseIdx()) == k;
    };
    r.is(findKind(FileKind::Folder), "the card's folders");
    r.press("OK");
    r.wait(100);
    r.turn("SCROLL", 1);
    r.is(*files.folder(), "OK opens one");
    r.wait(400);
    r.turn("FOLDER", -1);
    r.wait(400);
    r.is(!*files.folder(), "FOLDER to the left goes up");
    r.turn("FOLDER", 1);
    r.wait(100);
    r.is(*files.folder(), "and to the right goes in");
    r.is(findKind(FileKind::Wav), "a WAV in it");
    r.wait(400);
    r.is(files.heard() >= 0, "stop on a WAV to hear it");
    r.press("OK");
    r.is(r.ui->isSamplerPart(r.ui->curSound()), "a WAV on a synth lane");
    r.press("UNDO");
    r.press("SOUNDS");
    r.at("To move or rename a WAV");
    r.press("HOME");
    r.press("SOUNDS");
    r.turnTo("ENGINE", "FILES", -1);
    r.wait(400);
    r.is(findKind(FileKind::Wav), "the WAV to move");
    r.marked("COPY");
    r.is(*files.inHand(), "C takes it");
    r.turn("FOLDER", -1);
    r.wait(400);
    r.marked("PASTE");
    r.is(files.naming(), "P asks its name in another folder");
    r.turn("CHARACTER", 1);
    r.press("OK");
    for (int i = 0; i < 30; ++i) r.wait(100);
    r.is(files.moving() < 0 && !*files.folder() && findKind(FileKind::Wav), "OK moves it");
    r.at("To delete a WAV");
    r.press("HOME");
    r.press("SOUNDS");
    r.turnTo("ENGINE", "FILES", -1);
    r.wait(400);
    r.is(findKind(FileKind::Wav), "the WAV");
    r.marked("CLEAR");
    r.wait(400);
    Str<32> users;
    files.users(users);
    r.is(!users.empty(), "what else plays it");
    const int rows = files.count();
    r.marked("CLEAR");
    r.is(files.count() == rows - 1, "deleted");
    r.press("UNDO");
    r.wait(100);
    r.is(files.count() == rows, "and back");
    r.press("HOME");
    r.at("**A sound**");
    r.press("BODY");
    r.marked("PRINT");
    r.is(r.ui->mode() == Mode::Save, "a name for it");
    r.is(std::string(r.ui->saveName()).find(' ') != std::string::npos, "it has a name from the song");
    r.turn("SAVE AS", 1);   // this one is not the player's
    r.press("OK");
    r.is(r.ui->mode() != Mode::Save || has(toast(r), "NO PRESET FOLDER"),
         "and OK keeps it, on the card (there is none here)");
    r.press("HOME");
    r.press("SOUNDS");
    r.marked("PRINT");
    r.is(r.ui->mode() == Mode::Save, "from the shelf too");
    r.press("HOME");
    r.at("**All ten as a kit**");
    r.sv.withKits();
    r.press("HOME");
    r.press("SOUNDS");
    r.turnTo("ENGINE", "YOURS", -1);
    r.is(r.ui->browse().yours(), "the shelf of your own");
    r.turnTo("ENGINE", "KITS", -1);
    r.marked("PRINT");
    r.is(r.knob("CHARACTER") && r.ui->browse().keepRow(r.ui->browseIdx()), "it has a name, from any row");
    r.press("OK");
    r.is(r.sv.kitBank.count() == 1, "kept on the card");
    r.turn("SCROLL", 200);
    const std::string was = r.ui->browseKitName(r.ui->browseIdx());
    r.turn("NAME", 1);
    const std::string made = r.ui->browseKitName(r.ui->browseIdx());
    r.is(made != was, "NAME");
    r.turn("CURSOR", 1);
    r.turn("CHARACTER", 1);
    r.is(made != r.ui->browseKitName(r.ui->browseIdx()), "CURSOR and CHARACTER");
    r.turn("SCROLL", -1);
    r.at("**Delete a kit or a sound of yours**");
    r.marked("CLEAR");
    r.is(r.sv.kitBank.count() == 1, "it asks");
    r.marked("CLEAR");
    r.is(!r.sv.kitBank.count(), "deleted");
    r.press("UNDO");
    r.is(r.sv.kitBank.count() == 1, "and back");
    r.sv.hasKits = false;
    r.press("HOME");
    r.at("is the sound source");
    const auto labels = [&](const char* key) {
        r.press(key);
        Cell c[8];
        r.ui->settle();
        r.ui->cells(c);
        std::string s;
        for (const Cell& x : c) s += std::string(x.label.c_str()) + ",";
        return s;
    };
    r.press("HOME");
    makeSound(r.sound(0), core::unit::Drum, engines::paramsOf);
    makeSound(r.sound(1), core::unit::Prism, engines::paramsOf);
    r.lane(1);
    const std::string e1 = labels("EXCITE"), b1 = labels("BODY"), c1 = labels("COLOUR");
    r.press("HOME");
    r.lane(2);
    r.is(labels("EXCITE") != e1 && labels("BODY") != b1 && labels("COLOUR") == c1,
         "two change with the engine, COLOUR is the same");

    r.at("choose the lane");
    const auto sounds = [&r](int n) {
        r.tp.hitAtMs[r.ui->sel()] = 0;
        r.lane(n);
        return r.tp.hitAtMs[r.ui->sel()] != 0;
    };
    r.press("HOME");
    r.lane(2);
    r.hold("NOTES");
    r.wait(300);
    r.is(r.ui->noteKeys(), "held");
    r.letGo("NOTES");
    r.press("EXCITE");
    r.with("SHIFT", "NOTES");
    r.is(r.ui->keysOn() && r.ui->sel() == 1 && sounds(5) && r.ui->sel() == 1,
         "a lane key plays the lane, and picks none");
    r.with("SHIFT", "NOTES");
    r.is(!r.ui->keysOn(), "the same again: lanes");
    r.with("SHIFT", "NOTES");
    r.press("HOME");
    r.is(!r.ui->keysOn(), "HOME does it too");
    r.press("COLOUR");
    r.press("EXCITE");
    r.with("SHIFT", "NOTES");
    for (const char* page : {"EXCITE", "BODY", "COLOUR", "SOUNDS", "MOD", "FX"}) {
        r.press(page);
        r.is(r.ui->keysOn(), std::string("on ") + page + " too");
    }
    r.is(r.ui->keyNote(7) - r.ui->keyNote(0) == 12, "key 8 is the octave");
    const int plain = r.ui->keyNote(2);
    r.hold("SHIFT");
    r.is(r.ui->keyNote(2) == plain + 1, "a semitone higher");
    r.lane(3);
    r.letGo("SHIFT");
    r.lane(9);
    r.is(r.ui->keyNote(2) == plain - 12, "9: an octave down");
    r.lane(10);
    r.is(r.ui->keyNote(2) == plain, "10: up");
    r.press("LANE DOWN");
    r.is(r.ui->sel() == 2, "the next lane");
    r.press("LANE UP");
    r.is(r.ui->sel() == 1, "and back");
    r.at("the lane's own steps wait");
    r.press("PLAY");
    r.bars(1);
    r.lane(1);
    r.is(r.tp.rests == 1u << 1, "its steps wait");
    r.bars(2);
    r.is(!r.tp.rests, "and are back");
    r.press("REC");
    r.lane(1);
    r.is(r.ui->stepRecording() && !r.tp.rests, "with REC they go on");
    r.press("REC");
    r.press("STOP");
    r.at("still counts");
    r.open("NOTES");
    r.turnTo("PITCH", "OWN NOTES", -1);
    r.turnTo("PITCH", "IN KEY");
    r.hold("SHIFT");
    r.is(r.ui->keyHeard(1) != r.ui->keyNote(1) || r.ui->keyHeard(0) != r.ui->keyNote(0),
         "IN KEY: a semitone outside the scale is fitted");
    r.letGo("SHIFT");
    r.at("**Let the notes play by themselves**");
    r.open("NOTES");
    if (!r.ui->keysOn()) r.with("SHIFT", "NOTES");
    r.press("PRINT");
    r.is(!r.ui->keysLatch(), "on NOTES, PRINT is for the lane's own notes");
    r.press("HOME");
    r.press("EXCITE");
    if (!r.ui->keysOn()) r.with("SHIFT", "NOTES");
    r.press("PRINT");
    r.lane(1);
    r.lane(3);
    r.is(r.ui->keysLit() == 5, "two lit");
    r.press("PLAY");
    r.tp.hitAtMs[1] = 0;
    r.bars(1);
    r.is(r.tp.hitAtMs[1] != 0, "they play by themselves");
    r.lane(3);
    r.is(r.ui->keysLit() == 1, "one out");
    r.lane(3);
    r.press("PRINT");
    r.is(!r.ui->keysLit(), "all out");
    r.press("PRINT");
    r.lane(1);
    r.lane(3);
    r.press("STOP");
    r.is(!r.ui->keysLit(), "STOP too");
    r.at("silences lit notes with their lane");
    if (!r.ui->keysLatch()) r.press("PRINT");
    r.lane(1);
    r.lane(3);
    r.press("PLAY");
    r.bars(1);
    r.press("MUTE");
    r.bars(3);
    r.tp.hitAtMs[1] = 0;
    r.bars(1);
    r.is(r.muted(2) && !r.tp.hitAtMs[1], "not through MUTE");
    r.press("MUTE");
    r.bars(3);
    r.is(r.tp.hitAtMs[1] != 0, "and again after it");
    r.lane(3);
    r.is(r.ui->keysLit() == 1, "one out");
    r.press("PRINT");
    r.is(!r.ui->keysLit() && !r.ui->keysLatch(), "all out");
    r.press("PRINT");
    r.lane(1);
    r.press("STOP");
    r.is(!r.ui->keysLit(), "STOP too");
}

void readEngines() {
    Reader r("engines");
    r.at("Turn {{knob:SOUNDS/ENGINE}} on {{key:SOUNDS}}");
    r.press("SOUNDS");
    r.turnTo("ROLE", "ALL", -1);
    const int all = r.ui->browseCount();
    r.turn("ENGINE", 1);
    r.is(r.ui->browseCount() < all, "one engine's sounds: " + r.says("ENGINE"));
    r.at("To put your lane on another engine");
    r.press("HOME");
    r.lane(1);
    r.press("SOUNDS");
    r.wait(1000);
    const Project own = *r.pj;
    const int lane = r.ui->sel();
    setLock(r.ground(), stepPos(lane, 0), 1, 200);
    r.wait(1000);
    const Project locked = *r.pj;
    r.press("EXCITE");
    r.hold("KNOBS");
    r.is(r.knob("TYPE"), "on EXCITE too");
    r.turnTo("TYPE", "LIVE");
    r.wait(400);
    r.is(r.snd().engine == core::unit::Live, "to the last engine there");
    r.letGo("KNOBS");
    r.press("UNDO");
    r.is(!memcmp(r.pj, &locked, sizeof locked), "one UNDO, the whole turn");
    r.press("SOUNDS");
    r.wait(1000);
    r.hold("KNOBS");
    for (int i = 0; i < presetEngineCount(); ++i) r.turn("TYPE", -1);
    r.wait(400);
    r.is(r.says("TYPE") == "SAMPLER", "all the way left, the sampler");
    r.is(has(toast(r), "1 LOCKS LOST"), "the screen says how many locks went: " + toast(r));
    for (int i = 0; i < presetEngineCount(); ++i) {
        r.turn("TYPE", 1);
        r.wait(400);
        r.is(r.snd().engine == presetEngineAt(i) &&
                 !memcmp(r.ground().steps, own.grounds[&r.ground() - r.pj->grounds].steps, sizeof own.grounds[0].steps),
             "every engine, on the same notes: " + r.says("TYPE"));
        if (r.snd().engine == locked.sounds[lane].engine)
            r.is(!memcmp(r.pj, &locked, sizeof locked), "its own again, locks and all");
    }
    r.letGo("KNOBS");
    const auto on = [&](const char* engine) {
        r.press("SOUNDS");
        r.hold("KNOBS");
        for (int i = 0; i < presetEngineCount(); ++i) r.turn("TYPE", -1);
        r.turnTo("TYPE", engine);
        r.letGo("KNOBS");
        r.wait(400);
    };
    const auto turns = [&](const char* k) {
        const Sound was = r.snd();
        r.turn(k, 9);
        r.is(memcmp(&was, &r.snd(), sizeof was), std::string(k) + " does something");
    };
    r.press("UNDO");
    r.is(!memcmp(r.pj, &locked, sizeof locked), "one UNDO, the whole turn");
    r.at("at rest until you turn it");
    r.press("HOME");
    for (const char* e : {"DRUM", "METAL", "MODAL"}) {
        on(e);
        r.press("BODY");
        r.press("FACE ON");
        turns("ATTACK");
        r.press("FACE BACK");
    }
    on("STRING");
    r.press("EXCITE");
    turns("RISE");
    r.press("BODY");
    turns("LET GO");
    r.press("FACE ON");
    turns("ATTACK");
    r.turn("RELEASE", -20);
    r.is(r.knob("SUSTAIN"), "the same page on the fourth");
    r.press("FACE BACK");
    r.press("HOME");
    on("MODAL");
    r.press("EXCITE");
    turns("BOUNCE");
    turns("RISE");
    r.press("HOME");
    on("STRING");
    r.press("BODY");
    turns("WOOD");
    r.is(!r.dim("BOX"), "with WOOD up, BOX is there to turn");
    turns("BOX");
    r.at("you hear it at once, through the lane's colour");
    r.press("HOME");
    on("LIVE");
    r.is(r.snd().engine == core::unit::Live && r.snd().params[engines::live::PLAYS] == engines::live::ALWAYS,
         "TYPE opens the input");
    r.at("for what came in a moment ago");
    r.press("EXCITE");
    r.is(r.knob("WHEN"), "WHEN is on its page");
    turns("WHEN");
    r.press("BODY");
    r.turnTo("HEARS", "LANE 3");
    r.is(r.pj->hears == 3, "a lane in place of LINE IN");
    r.turnTo("HEARS", "LINE IN", -1);
    r.turn("GAIN", 3);
    r.turn("INPUT", 1);
    r.is(r.pj->lineGain > 0 && r.pj->lineSide == 1, "GAIN and INPUT are the song's");
    r.press("HOME");
    r.at("pressed while nothing plays shuts an open lane");
    r.press("STOP");
    const uint16_t open = 1u << r.ui->sel();
    r.tp.staysOpen = open;   // (the audio says so: tests/play/test_live_page.cpp)
    r.press("STOP");
    r.is(r.tp.shut == open, "shut");
    r.press("PLAY");
    r.is(!r.tp.shut, "until PLAY");
    r.press("STOP");
    r.press("STOP");
    r.hold("MUTE");
    r.lane(r.ui->sel() + 1);
    r.letGo("MUTE");
    r.is(!r.tp.shut, "MUTE and the lane too");
}

void readPrism() {
    Reader r("prism");
    r.at("PRISM is the one for basses");
    r.lane(4);
    r.press("SOUNDS");
    r.turnTo("ENGINE", "PRISM");
    r.turn("SCROLL", 1);
    r.press("OK");
    r.is(r.snd().engine == core::unit::Prism, "a PRISM sound");
    r.press("EXCITE");
    for (const char* k : {"SHAPE", "TIMBRE", "MORPH", "MODEL"}) {
        const Sound was = r.snd();
        r.turn(k, 1);
        if (!memcmp(&was, &r.snd(), sizeof was)) r.turn(k, -1);
        r.is(memcmp(&was, &r.snd(), sizeof was), std::string(k) + " does something");
    }
}

void readSampler() {
    Reader r("sampler");
    r.card();
    r.press("EXCITE");
    r.is(r.ui->isSamplerPart(r.ui->part()), "a sampler lane");
    r.at("for `FOLDER`, to change folder");
    const int folder = r.lib->items[r.snd().params[Rig::kSmpKey]].cat;
    r.hold("KNOBS");
    r.turn("FOLDER", 1);
    r.letGo("KNOBS");
    r.ui->turn(0, 1);
    const int now = r.lib->items[r.snd().params[Rig::kSmpKey]].cat;
    r.is(now != folder, "another folder");
    r.at("The sample tells the lane its job");
    r.press("SOUNDS");
    r.turnTo("LANE ROLE", "BASS");
    r.is(Harmony::followOf(r.ui->lane(), r.snd().role) == Follow::Chord, "set to BASS it follows the chords");
    r.press("EXCITE");
    r.at("Put a loop on the lane. {{key:EXCITE}} has a page");
    setupSlice(r);
    r.press("HOME");
    r.press("EXCITE");
    for (int i = 0; i < 4 && !r.knob("MODE"); ++i) r.press("FACE ON");
    r.turnTo("MODE", "SYNC");
    r.turnTo("MODE", "STEP", -1);
    r.wait(500);
    r.is(r.knob("MODE"), "each step plays its slice");
    r.at("opens the slices one by one");
    r.press("OK");
    r.is(r.ui->sliceEdit(), "open");
    r.press("OK");
    r.is(!r.ui->sliceEdit(), "closed");
    r.at("On `SAMPLE`, turn {{knob:SAMPLER/PLAY}} to `LOOP`");
    while (r.ui->face()) r.press("FACE BACK");
    r.turnTo("PLAY", "LOOP");
    for (const char* k : {"START", "END", "XFADE", "AUTO", "LOOP IN"}) {
        for (int i = 0; i < kFacesPerKey && !r.knob(k); ++i) r.press("FACE ON");
        const Sound was = r.snd();
        r.turn(k, 2);
        if (!memcmp(&was, &r.snd(), sizeof was)) r.turn(k, -2);
        r.is(memcmp(&was, &r.snd(), sizeof was), std::string(k) + " does something");
    }
}

void readRecording() {
    Reader r("recording");
    r.sv.recOn = true;
    r.at("1. Plug something into LINE IN");
    r.lane(8);
    r.with("SHIFT", "REC");
    r.is(r.ui->mode() == Mode::Record, "the recorder");
    r.at("The take starts on the bar line");
    r.press("PLAY");
    r.turn("BARS", -1);
    r.turn("BARS", 1);
    r.press("REC");
    r.is(r.sv.recNow.state == REC_ARMED && r.sv.recNow.bars == 2 && r.sv.recAsked.need > 0,
         "it waits for the bar line, two bars of it");
    r.at("keeps it. {{key:CLEAR}}, pressed twice, drops it");
    r.sv.recNow.state = REC_DONE;
    r.press("CLEAR");
    r.press("CLEAR");
    r.is(r.sv.recDrops == 1, "dropped");
    r.press("REC");
    r.sv.recNow.state = REC_DONE;   // (it ends by itself: tests/app/test_take_bars.cpp)
    r.press("OK");
    r.is(r.sv.recKeeps == 1 && r.ui->soundValue(r.ui->part(), PG_SLC, SLC_MODE) == SLICE_SYNC, "kept, a loop");
    r.at("Its old steps are gone");
    r.press("UNDO");
    r.is(r.ui->soundValue(r.ui->part(), PG_SLC, SLC_MODE) != SLICE_SYNC, "back as it was");
    r.at("waits for the first sound instead");
    r.turn("BARS", -2);
    r.wait(100);
    r.is(r.ui->recSettings().need == 0, "FREE");
    r.press("STOP");
    r.press("REC");
    r.is(r.sv.recNow.state == REC_ARMED && !r.sv.recAsked.need, "stopped, it waits for the first sound");
    r.sv.recNow.state = REC_TAKING;
    r.press("REC");
    r.is(r.sv.recNow.state == REC_DONE, "and REC stops it");
    r.press("OK");
    r.at("**Keep what you just played**");
    r.press("STOP");
    r.sv.recPast = 4;
    r.with("SHIFT", "REC");
    r.press("PRINT");
    r.is(r.sv.recNow.state == REC_DONE && r.sv.recNow.bars == 4, "without REC, all it heard on FREE");
    r.turn("BARS", 2);
    r.wait(100);
    r.is(r.sv.recNow.bars == 2 && r.sv.recNow.from == 2, "BARS says how many, the last ones first");
    r.press("FACE BACK");
    r.is(r.sv.recNow.from == 1, "earlier");
    r.press("FACE ON");
    r.is(r.sv.recNow.from == 2, "and later");
    r.press("CLEAR");
    r.press("CLEAR");
    r.is(r.sv.recNow.state == REC_IDLE, "dropped like any take");
    r.at("**Three lanes from one take**");
    r.turnTo("MAKES", "3 LANES");
    r.press("PRINT");
    r.wait(100);
    r.is(r.ui->recSettings().three && r.sv.recNow.state == REC_DONE, "three lanes from it");
    r.press("OK");   // (which lanes, and their steps: tests/play/test_rec_page.cpp)
    r.is(r.sv.recNow.state == REC_IDLE, "kept");
    r.press("UNDO");
    r.at("**Record one lane**");
    r.turnTo("HEARS", "LANE 3");
    r.is(r.pj->hears == 3 && r.sv.recFrom == REC_LANE, "the lane, and the song keeps it");
    r.sv.recNow.lane = 2;   // as the recorder says
    r.press("PRINT");
    const uint8_t was = r.sound(2).mute;
    r.press("OK");
    r.sv.recNow.lane = -1;
    r.is(!was && r.sound(2).mute, "kept, and the lane is muted");
    r.press("UNDO");
    r.at("**Record Folly itself**");
    r.press("HOME");
    for (int i = 0; i < 2; ++i) {
        r.hold("MUTE");
        r.laneDown(2);
        r.wait(700);
        r.laneUp(2);
        r.letGo("MUTE");
        r.bars(1);
        r.is(r.ui->laneHeard(1) && r.ui->laneHeard(0) == (i == 1), i ? "and the others back" : "one lane alone");
    }
    r.with("SHIFT", "REC");
    r.turnTo("HEARS", "FOLLY");
    r.is(r.sv.recFrom == REC_FOLLY && r.pj->hears == 3, "FOLLY, for this take");
    r.with("SHIFT", "REC");
    r.press("HOME");
    r.press("STOP");
    r.press("REC");
    r.is(r.ui->recWaits(), "on its own it is for the lane keys");
}

void readColour() {
    Reader r("colour");
    r.at("is the last thing that happens to a sound before its effects");
    r.press("COLOUR");
    r.is(r.ui->place() == Place::Colour, "its page");
    {
        int l = 0;
        while (l < cap::kLanes - 1 && r.sound(l).engine != core::unit::Prism) ++l;
        r.lane(l + 1);
        r.press("FACE ON");
        r.is(r.ui->face() == 1 && r.knob("COMPAND") && r.knob("GRIT MIX"), "GRIT, eight more");
    }
    r.press("MIX");
    r.is(r.knob("LEVEL") && r.knob("PAN") && r.knob("DELAY") && r.knob("REVERB"), "all four on it");
    r.with("SHIFT", "COLOUR");
    r.is(r.ui->wholeMix() && r.knob("FILTER") && r.knob("DRIVE") && r.knob("BITS"), "in gold");
}

void readMovers() {
    Reader r("movers");
    r.at("is a lane's modulation");
    r.lane(1);
    r.press("MOD");
    r.is(r.ui->place() == Place::Movers, "its page");
    r.at("opens and closes the sound once a bar");
    const auto m = [&](int i) { return r.snd().movers[i]; };
    r.turn("TO FILTER", 10);
    r.is(m(0).target == MTGT_FILTER && isWave(m(0).source) && m(0).rate == core::kTicksPerBar && m(0).depth > 0,
         "a sweep, once a bar");
    r.at("gives each note a vibrato");
    r.turn("TO PITCH", 10);
    r.is(m(1).target == MTGT_PITCH && m(1).start == (uint8_t)audio::WaveStart::EachNote, "a vibrato on each note");
    r.at("drifts from side to side with the lane's world");
    r.turn("TO PAN", 10);
    r.is(moverSlot(m(2).source) == 0 && m(2).target == MTGT_PAN, "the lane's world pans it");
    r.at("sends harder hits further away");
    r.turn("TO REVERB", 10);
    r.is(m(3).source == MSRC_VEL && m(3).target == MTGT_SEND_B, "a hard hit goes further");
    r.turn("TO REVERB", -20);
    r.is(m(3).depth < 0, "either direction");
    r.turn("RATE", 2);
    r.is(m(0).rate > 0 && m(0).rate < (int)core::kTicksPerBar, "in time with the song");
    r.turn("RATE", 30);
    r.is(m(0).rate < 0, "then Hz");
    r.at("and turn a knob that shapes a sound, on any page");
    r.press("MIX");
    r.hold("MOD");
    r.turn("PAN", 8);
    r.letGo("MOD");
    r.is(r.ui->place() == Place::Mix && m(r.ui->movers().picked()).target == MTGT_PAN,
         "a knob aimed at from its own page");
    r.front("MOD");
    r.press("FACE ON");
    r.at("opens the mover you turned last");
    r.press("HOME");
    r.front("MOD");
    r.turn("TO FILTER", 1);
    r.press("FACE ON");
    r.is(r.ui->movers().face() == MoversMode::ONE && r.ui->movers().picked() == 0, "it opens");
    r.turn("TO", 3);
    r.is(m(0).target == MTGT_PAN, "TO is what it moves");
    r.turn("SOURCE", 3);
    r.is(m(0).source == moverWave(audio::Wave::Square), "SOURCE is what moves it");
    r.turn("SOURCE", -3);
    r.turn("SKEW", 20);
    r.turn("PHASE", 10);
    r.is(m(0).skew == 200 && m(0).phase == 100, "leaned, and shifted along");
    r.turn("START", 1);
    r.turn("FADE", 5);
    r.is(m(0).start == (uint8_t)audio::WaveStart::EachNote && m(0).fade > 0, "each note, coming in slowly");
    r.at("goes on past the waves");
    r.turn("SOURCE", 60);
    r.is(m(r.ui->movers().picked()).source == MSRC_LOUD + cap::kLanes - 1, "how loud the last lane sounds");
    r.turn("SOURCE", -2 * cap::kLanes);
    r.is(m(r.ui->movers().picked()).source == MSRC_TOUCH, "TOUCH comes before the lanes");
    r.turn("SOURCE", -1);
    r.is(m(r.ui->movers().picked()).source == MSRC_WHEEL, "and WHEEL before it");
    r.turn("SOURCE", 2);
    r.is(m(r.ui->movers().picked()).source == MSRC_LANE && m(r.ui->movers().picked()).rate > 0,
         "the first lane's hits, with a fall in time");
    r.turn("SOURCE", -5);
    r.turn("GLIDE", 4);
    r.is(m(r.ui->movers().picked()).source == MSRC_ZERO + 2 && m(r.ui->movers().picked()).fade > 0, "ENERGY, slowly");
    r.at("reaches FILTER, PAN, LEVEL");
    r.press("FX");
    r.turnTo("EFFECT", "CRUSH");
    r.wait(500);
    r.press("MOD");
    if (r.ui->movers().face() != MoversMode::ONE) r.press("FACE ON");
    r.turnTo("TO", "CRUSH");
    r.is(isSlotTarget(m(r.ui->movers().picked()).target), "a mover on the lane's effect");
    r.at("has four movers for the whole mix, in gold");
    r.with("SHIFT", "MOD");
    r.is(r.ui->place() == Place::Movers && r.ui->wholeMix(), "in gold");
    r.turn("TO FILTER", 6);
    r.is(r.pj->mixMovers[0].target == MIX_FILTER && r.pj->mixMovers[0].depth > 0, "they sweep its filter");
    r.with("SHIFT", "COLOUR");
    r.hold("MOD");
    r.turn("FILTER", 4);
    r.letGo("MOD");
    r.is(r.pj->mixMovers[0].depth > 60 && r.pj->fx.punch[kPunchAmount] == fxDefault(FX_PUNCH, kPunchAmount),
         "aimed at from its own page");
    r.press("COLOUR");
    r.press("MOD");
}

// ---- The mix

void readMix() {
    Reader r("mix");
    r.at("is a paper theatre");
    r.press("MIX");
    r.sounded();
    r.lane(2);
    r.is(r.ui->sel() == 1 && !r.sounded(), "a lane key picks its lane, in silence");
    r.at("**One lane**");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::Scope && r.knob("PAN"), "SCOPE, with MIX's knobs");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::LaneEq && r.knob("MID"), "the lane's EQ");
    r.press("FACE ON");
    r.press("HOME");
    r.press("MIX");
    r.is(r.knob("PAN"), "one lane");
    r.at("**Everything**");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::Scope && r.knob("PAN"), "SCOPE, with MIX's knobs");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::LaneEq && r.knob("MID"), "the lane's EQ");
    r.with("SHIFT", "MIX");
    r.is(r.ui->wholeMix() && r.knob("WIDTH"), "gold");
    r.press("MIX");
    r.is(!r.ui->wholeMix() && r.knob("MID"), "the lane again, on the page it was left on");
    r.press("FACE ON");
    r.is(r.knob("PAN"), "the lane's");
    r.hold("KNOBS");
    r.is(r.knob("WIDTH") && r.knob("LOW FREQ") && r.knob("HIGH FREQ") && !r.ui->wholeMix(), "the lane's, behind them");
    r.letGo("KNOBS");
    r.is(r.knob("PAN"), "and the first again");
    r.at("**Several lanes**");
    const Sound a = r.sound(0), b = r.sound(2);
    r.laneDown(1);
    r.laneDown(3);
    r.turn("LEVEL", -4);
    r.laneUp(1);
    r.laneUp(3);
    const auto level = [](const Sound& s) { return s.colour[engines::colour::LEVEL]; };
    r.is(level(r.sound(0)) < level(a) && level(r.sound(2)) < level(b), "they move together");
    r.wait(2000);
    r.press("UNDO");
    r.is(level(r.sound(0)) == level(a) && level(r.sound(2)) == level(b), "one UNDO takes them all back");
    r.at("**A closed hat cuts an open one**");
    r.hold("KNOBS");
    r.laneDown(3);
    r.laneDown(4);
    r.turn("CHOKE", 1);
    r.laneUp(3);
    r.laneUp(4);
    r.is(chokeOf(r.sound(2)) == 1 && chokeOf(r.sound(3)) == 1, "one turn puts both lanes in GROUP 1");
    r.letGo("KNOBS");
    r.wait(2000);
    const auto main4 = [&](int apart) {
        const int was = r.pj->master;
        for (int i = 0; i < 4; ++i) {
            r.wait(apart);
            r.ui->handTurn(7, -1);
        }
        r.wait(500);
        const int by = was - r.pj->master;
        r.pj->master = (int16_t)was;
        return by;
    };
    r.with("SHIFT", "MIX");
    r.wait(400);
    const int slowly = main4(200), quickly = main4(15);
    r.press("MIX");
    r.wait(400);
    r.is(slowly == 4 && quickly > 2 * slowly, "four clicks of MAIN, slow and quick");
    r.at("**Hear one alone**");
    const auto alone = [&] {
        r.hold("MUTE");
        r.laneDown(3);
        r.wait(700);
        r.laneUp(3);
        r.letGo("MUTE");
    };
    alone();
    r.is(r.ui->laneHeard(2) && !r.ui->laneHeard(0) && !r.ui->laneHeard(1), "that lane alone");
    r.press("HOME");
    r.is(!r.ui->laneHeard(0), "it stays so when you leave");
    r.press("MIX");
    alone();
    r.is(r.ui->laneHeard(0) && r.ui->laneHeard(1), "the same again: the others are back");
    r.at("When loud hits push everything else away");
    const int main = r.pj->master;
    r.with("SHIFT", "MIX");
    r.turn("MAIN", -5);
    r.press("MIX");
    r.wait(400);
    r.is(r.pj->master < main, "MAIN down");
    r.at("goes round its pages");
    r.with("SHIFT", "MIX");
    for (const int page : {MixPages::Whole, MixPages::Eq, MixPages::Comp, MixPages::Pump}) {
        r.is(r.ui->mixPages().page() == page, "page " + std::to_string(page));
        r.press("FACE ON");
    }
    r.is(r.ui->face() == 0, "and round again");
    r.with("SHIFT", "COLOUR");
    r.is(r.ui->mixPages().page() == MixPages::Filter, "its page");
    r.with("SHIFT", "MOD");
    r.is(r.ui->place() == Place::Movers && r.ui->wholeMix(), "gold movers");
    r.with("SHIFT", "FX");
    r.is(r.ui->mixPages().page() == MixPages::SendA, "effect A");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::SendB, "effect B");
    r.press("FACE BACK");
    const auto send = [&](int lane) { return r.sound(lane).colour[engines::colour::DELAY]; };
    const int one = send(0), three = send(2);
    r.laneDown(1);
    r.laneDown(3);
    r.turn("DELAY 3", 4);
    r.laneUp(1);
    r.laneUp(3);
    r.is(send(0) > one && send(2) > three, "the last knob turns the lanes held");
    r.with("SHIFT", "MIX");
    r.is(r.ui->mixPages().page() == MixPages::Whole, "the stage");
    r.with("SHIFT", "FX");
    r.press("KNOBS");
    r.turn("MODEL", 1);
    r.is(r.pj->fx.delay[kFxModel] == 1, "another model");
    r.press("OK");
    r.at("**Switch an effect off**");
    r.press("OK");
    r.is(r.ui->pattern().fxOff == 1u << OFF_DELAY, "off here");
    r.press("OK");
    r.is(!r.ui->pattern().fxOff, "and back");
    r.at("**Start a page afresh**");
    r.turn("FEEDBACK", 9);
    r.marked("CLEAR");
    r.is(r.pj->fx.delay[2] == fxDefault(FX_DELAY, 2) && r.pj->fx.delay[kFxModel] == 1 && send(0) > one,
         "but for its model and what the lanes send");
    r.press("FACE ON");
    r.is(r.ui->mixPages().page() == MixPages::SendB, "effect B");
    r.press("FACE ON");
    r.is(r.ui->face() == 0, "and round again");
    r.at("makes room for the kick");
    r.with("SHIFT", "MIX");
    r.press("FACE BACK");
    r.is(r.ui->mixPages().page() == MixPages::Pump, "PUMP");
    const auto pump = [&](int lane) { return r.sound(lane).colour[engines::colour::DUCK]; };
    const int far = pump(2);
    r.lane(3);
    r.turn("PUMP", 9);
    r.is(pump(2) > far, "lane 3 goes further down");
    r.turn("PUSHED BY", 1);
    r.is(r.pj->fx.comp[kFxDuckSource] == 1, "lane 2 pushes");
}

void readFx() {
    Reader r("fx");
    r.at("All lanes share two more, in gold");
    r.with("SHIFT", "FX");
    r.is(r.ui->wholeMix(), "everything");
    r.press("FX");
    r.is(r.ui->mode() == Mode::Fx, "one lane");
    r.press("FX");
    r.at("The names at the top are the places");
    r.press("FX");
    r.is(r.ui->mode() == Mode::Fx && r.ui->face() == 0, "the first place");
    r.press("FACE ON");
    r.is(r.ui->face() == 1, "the next one");
    r.press("FACE BACK");
    r.is(r.ui->face() == 0, "and back");
    r.lane(2);
    r.is(r.ui->mode() == Mode::Fx && r.ui->sel() == 1, "lane 2's");
    r.lane(1);
    const auto here = [&]() -> const fx::lane::Record& {
        const fx::lane::Settings& s = r.sound(r.ui->sel()).slots;
        return s.rec[s.places()[r.ui->face()]];
    };
    r.at("**Choose an effect**");
    r.turnTo("EFFECT", "DELAY");
    r.wait(500);
    r.is(here().effect == core::unit::LaneDelay, "a delay in the first place");
    r.turn("MODEL", 1);
    r.is(here().v[fx::lane::MODEL] == 1 + fx::lane::find(core::unit::LaneDelay)->presets[0].v[fx::lane::MODEL],
         "another kind");
    const fx::lane::Record was = here();
    r.turn("PRESET", 1);
    r.is(memcmp(&was, &here(), sizeof was), "a sound to start from");
    r.turn("EFFECT", 1);
    r.wait(500);
    r.is(here().effect == core::unit::LaneRoom, "a room");
    r.turn("EFFECT", -1);
    r.wait(500);
    r.is(here().effect == core::unit::LaneDelay, "the delay again");
    r.press("UNDO");
    r.is(here().effect == core::kNoUnit, "UNDO: as it was before the visit");
    r.turnTo("EFFECT", "DELAY");
    r.wait(500);
    r.press("OK");
    r.is(r.knob("TIME"), "its own knobs");
    r.press("KNOBS");
    r.is(r.knob("EFFECT"), "and choosing again");
    for (int l = 4; l < 6; ++l) {
        r.lane(l);
        r.turnTo("EFFECT", "AMP");
        r.wait(500);
    }
    r.lane(6);
    r.turnTo("EFFECT", "AMP");
    r.wait(500);
    r.is(r.ui->slotPages().darkFor() && here().effect == core::kNoUnit, "a third amp waits");
    r.lane(1);
    r.turnTo("EFFECT", "EMPTY", -1);
    r.wait(500);
    r.is(here().effect == core::kNoUnit, "out");
    r.turnTo("EFFECT", "DELAY");
    r.wait(500);
    r.at("**How much**");
    const int16_t wet = here().v[fx::lane::WET];
    r.turn("WET", 5);
    r.is(here().v[fx::lane::WET] > wet, "more");
    r.at("**Its place in the chain**");
    r.turn("PLACE", 1);
    r.is(r.ui->face() == 1 && here().effect == core::unit::LaneDelay, "second, and the page goes with it");
    r.press("KNOBS");
    r.at("**Copy it**");
    r.marked("COPY");
    r.lane(3);
    r.marked("PASTE");
    r.is(here().effect == core::unit::LaneDelay && r.ui->sel() == 2, "on lane 3");
    r.at("**Back to its first preset**");
    r.marked("CLEAR");
    r.is(here().v[fx::lane::WET] != r.sound(0).slots.rec[r.sound(0).slots.places()[1]].v[fx::lane::WET],
         "as it is when you pick it");
    r.at("**Off, while this Ground plays**");
    r.press("OK");
    r.is(r.ground().laneFxOff && !r.pj->grounds[1].laneFxOff, "off in this Ground alone");
    r.press("OK");
    r.is(!r.ground().laneFxOff, "and back");
    r.at("it puts one voice, sung or sampled");
    r.wait(1000);
    const Project unsung = *r.pj;
    r.press("KNOBS");
    r.turnTo("EFFECT", "VOICE TUNE");
    r.press("KNOBS");
    r.is(here().effect == core::unit::LaneVoiceTune, "VOICE TUNE on the lane");
    r.press("EXCITE");
    r.hold("KNOBS");
    r.turnTo("TYPE", "LIVE");
    r.letGo("KNOBS");
    r.is(r.snd().engine == core::unit::Live, "a LIVE lane to sing into");
    r.press("BODY");
    const auto quiet = r.pj->lineGain;
    r.turn("GAIN", 3);
    r.is(r.pj->lineGain > quiet, "and the voice is louder");
    for (int k = 0; k < 12 && memcmp(r.pj, &unsung, sizeof unsung); ++k) r.press("UNDO");
    r.is(!memcmp(r.pj, &unsung, sizeof unsung), "UNDO, back to the delay");
    r.at("to send that lane into the shared delay");
    r.hold("FX");
    r.laneDown(3);
    r.is(r.ui->thrown(0) == 4, "lane 3 into A");
    r.laneUp(3);
    r.is(!r.ui->thrown(0), "while you hold it");
    r.lane(2);
    r.lane(2);
    r.is(r.ui->thrown(0) == 2, "again in the same hold, and it stays");
    r.lane(2);
    r.letGo("FX");
    r.press("MIX");
    r.hold("TEMP");
    const std::string dry = r.says("REVERB");
    r.is(r.turn("REVERB", 20) != dry, "into the reverb while TEMP is held");
    r.letGo("TEMP");
    r.bars(1);
    r.wait(300);
    r.is(r.says("REVERB") == dry, "and home");
    r.press("HOME");
    r.at("In the middle it does nothing");
    r.with("SHIFT", "COLOUR");
    r.turn("FILTER", 20);
    r.is(r.says("FILTER") != "OFF", "to the right");
    r.turnTo("FILTER", "OFF", -1);
    r.wait(1000);
    for (const char* s : {"REPEAT", "TAPE", "FILTER"}) r.turnTo("MODEL", s, s[0] == 'F' ? -1 : 1);
    r.at("the kick stays while the rest goes");
    {
        const std::string was = r.says("KEEP LOW");
        r.is(r.turn("KEEP LOW", 9) != was, "KEEP LOW, " + r.says("KEEP LOW"));
    }
    r.hold("TEMP");
    r.turn("FILTER", 20);
    r.is(r.says("FILTER") != "OFF", "away");
    r.letGo("TEMP");
    r.wait(200);
    r.is(r.says("FILTER") == "OFF", "and home");
    r.wait(1000);
    r.at("picks what each one is");
    r.with("SHIFT", "FX");
    r.press("KNOBS");
    r.turnTo("MODEL", "CHORUS");
    r.is(r.pj->fx.slots[0] == SLOT_CHORUS, "the chorus in A");
    r.press("OK");
    r.is(!r.knob("MODEL"), "OK, and back to its knobs");
}

void readPerform() {
    Reader r("perform");
    makeDemo(*r.pj);
    r.at("Hold {{key:TEMP}} and turn a few knobs");
    r.press("PLAY");
    r.press("COLOUR");
    r.lane(1);
    const auto filter = [&] { return (int)r.sound(0).colour[engines::colour::FILTER]; };
    const int home = filter();
    r.hold("TEMP");
    r.turn("FILTER", -20);
    r.is(filter() != home, "away");
    r.letGo("TEMP");
    r.bars(1);
    r.is(filter() == home, "and home, on the beat");
    r.hold("TEMP");
    r.turn("FILTER", -20);
    r.press("PRINT");
    r.letGo("TEMP");
    r.bars(1);
    r.is(filter() != home, "PRINT, and it stays");
    r.press("HAND");
    r.is(r.knob("TEMP RELEASE") && r.knob("TEMP LAND"), "how it comes home is on HAND");
    r.at("It works on what shapes the sound");
    r.press("MIX");
    r.press("FX");
    r.press("NOTES");
    r.press("STEPS");
    const int lean = r.head().lean;
    r.hold("TEMP");
    r.turn("LEAN", 4);
    r.letGo("TEMP");
    r.bars(1);
    r.is(r.head().lean != lean, "STEPS' knobs stay where they are turned");
    r.press("HOME");
    const int bpm = r.pj->bpm, rest = r.ground().rest;
    r.hold("TEMP");
    r.turn("TEMPO", 3);
    r.turn("ENERGY", 1);
    r.letGo("TEMP");
    r.bars(1);
    r.is(r.pj->bpm != bpm && r.ground().rest != rest, "and so do TEMPO and ENERGY");
    r.turn("TEMPO", -3);
    r.turn("ENERGY", -1);
    r.at("and each lane key has one");
    const auto down = [&] { return r.tp.cards.any(); };
    r.hold("HAND");
    r.lane(1);
    r.letGo("HAND");
    r.bars(1);
    r.is(down(), "a card on the next bar");
    r.hold("HAND");
    r.lane(1);
    r.letGo("HAND");
    r.bars(1);
    r.is(!down(), "again, and it lifts");
    r.at("If you don't want to wait");
    r.lands("16TH");
    r.hold("HAND");
    r.lane(1);
    r.wait(250);
    r.is(down(), "on the next step");
    r.lane(1);
    r.wait(250);
    r.is(!down(), "and off again");
    r.letGo("HAND");
    r.lands("BAR");
    r.at("for its page, with your {{word:hand}}");
    r.press("STOP");
    r.press("HAND");
    r.is(r.ui->onTable(), "the table");
    r.press("FACE ON");
    r.is(r.ui->handCursor() == 1, "the next place");
    r.press("FACE BACK");
    r.is(r.ui->handCursor() == 0, "the first");
    const int card = r.pj->hand[0];
    r.turn("CARD", 1);
    r.is(r.pj->hand[0] != card, "another card sits there");
    r.turn("CARD", -1);
    r.press("PLAY");
    r.bars(1);
    r.hold("HAND");
    r.lane(1);
    r.letGo("HAND");
    r.bars(1);
    r.is(down(), "HAND held, a lane key");
    r.hold("HAND");
    r.lane(1);
    r.letGo("HAND");
    r.bars(1);
    r.is(!down(), "lifts it");
    r.wait(200);
    r.press("OK");
    r.is(!down(), "OK waits for the bar");
    r.bars(1);
    r.is(down(), "and plays the picked one");
    r.wait(200);
    r.press("OK");
    r.bars(1);
    r.is(!down(), "and again lifts it");
    r.press("FACE ON");
    const int gone = r.pj->hand[1];
    r.marked("CLEAR");
    r.is(r.pj->hand[1] != gone, "out of the hand");
    r.press("UNDO");

    r.at("1. Hold {{key:TEMP}} and turn knobs");
    r.press("COLOUR");
    r.hold("TEMP");
    r.turn("FILTER", 30);
    const int sweet = filter();
    r.at("2. Keep holding it");
    r.press("HAND");
    r.press("OK");
    r.is(has(toast(r), "CARD MADE"), "a card of your own");
    r.at("3. Let go of {{key:TEMP}}");
    r.not_here("key:TEMP", "still held since the first of them: let go here");
    r.letGo("TEMP");
    r.bars(1);
    r.is(filter() != sweet, "the sound goes home");
    int mine = -1;
    for (int i = 0; i < cap::kHandSlots; ++i)
        if (r.pj->hand[i] >= kMintBase) mine = i;
    r.is(mine >= 0 && r.pj->minted[0].id, "and the card is in the hand");
    r.at("A card can carry the knobs of {{key:COLOUR}}");
    r.press("COLOUR");
    r.press("MIX");
    r.press("HAND");
    r.at("When the hand is full");
    r.turn("CARD", 1);
    r.turn("CARD", -1);
    while (r.ui->handCursor() < mine) r.press("FACE ON");
    while (r.ui->handCursor() > mine) r.press("FACE BACK");
    r.marked("CLEAR");
    r.marked("CLEAR");
    r.is(!r.pj->minted[0].id, "thrown away");
    r.at("To take one to another song");
    r.press("UNDO");
    r.press("UNDO");
    r.is(r.pj->minted[0].id, "(it is there again)");
    r.marked("COPY");
    r.is(has(toast(r), "COPIED"), "copied");
    r.press("PROJECTS");
    r.turn("ROW", 2);
    r.press("OK");
    r.wait(3000);
    r.is(!r.pj->minted[0].id, "another song, with none of its own");
    r.press("HAND");
    r.marked("PASTE");
    r.is(r.pj->minted[0].id, "and there it is");
    r.press("UNDO");
    r.press("UNDO");

    r.at("takes back the last thing you did");
    r.press("STOP");
    r.press("COLOUR");
    const int a = filter();
    r.turn("FILTER", 3);
    r.wait(1500);
    const int b = filter();
    r.turn("FILTER", 3);
    r.wait(1500);
    r.press("UNDO");
    r.is(filter() == b, "a turn is one thing");
    r.press("UNDO");
    r.is(filter() == a, "and the one before");
    r.with("SHIFT", "UNDO");
    r.is(filter() == b, "SHIFT brings them back one by one");
    r.at("If something still waits for the bar line");
    r.press("PROJECTS");
    r.turn("ROW", 2);
    r.press("OK");
    r.press("PLAY");
    r.wait(500);
    const std::string loaded = name(r);
    r.press("UNDO");
    r.is(name(r) == loaded && r.tp.playing, "a whole song, and it plays: it asks");
    r.press("UNDO");
    r.is(name(r) != loaded && !r.tp.playing, "a second press stops and goes back");
}

// ---- Songs and the world outside

void readProjects() {
    Reader r("projects");
    r.at("is a shelf of tapes");
    r.press("PROJECTS");
    r.is(r.ui->mode() == Mode::ProjectM, "the shelf");
    r.hold("KNOBS");
    r.turn("ROW", -1);
    r.is(r.ui->slot() == kEmptyRow, "the empty song leads the new ones");
    r.turn("ROW", -1);
    r.is(r.ui->slot() == kDemoRow, "DEMO");
    for (int to : {kEmptyRow, 0, (int)kCardSlots, (int)kCardSlots}) {
        r.turn("ROW", 1);
        r.is(r.ui->slot() == to, "the new songs, yours, EXPORT: " + std::to_string(r.ui->slot()));
    }
    for (int to : {0, kEmptyRow, kDemoRow}) {
        r.turn("ROW", -1);
        r.is(r.ui->slot() == to, "and back");
    }
    r.letGo("KNOBS");
    r.at("**Load**");
    r.turn("ROW", 2);
    const uint32_t was = projectMark(*r.pj);
    r.press("OK");
    r.is(projectMark(*r.pj) != was, "loaded");
    r.press("UNDO");
    r.is(projectMark(*r.pj) == was, "UNDO brings back the song you were on");
    r.with("SHIFT", "UNDO");
    r.press("HOME");
    r.turn("TEMPO", 3);
    r.wait(3000);
    r.is(r.ui->unsaved(), "NOT SAVED");
    r.at("**Save**");
    r.press("PROJECTS");
    r.with("SHIFT", "OK");
    r.is(!r.sv.card[0].empty() && !r.ui->edited(), "saved");
    r.press("PROJECTS");
    r.press("PROJECTS");
    r.turnTo("ROW", "", 1);
    r.press("HOME");
    r.press("PROJECTS");
    r.hold("KNOBS");
    r.turn("ROW", -3);
    r.letGo("KNOBS");
    r.turn("ROW", 3);
    r.press("OK");
    r.press("PROJECTS");
    r.hold("KNOBS");
    r.turn("ROW", 1);
    r.letGo("KNOBS");
    std::vector<uint8_t> before = r.sv.card[0];
    r.with("SHIFT", "OK");
    r.is(r.ui->slot() == 0 && r.sv.card[0] == before, "over another song it asks first");
    r.wait(6000);
    r.at("**Go back to the last save**");
    {
        const int slot = 0;
        r.turn("ROW", slot - r.ui->slot());
        r.press("OK");
        r.press("PROJECTS");
        r.wait(2000);
        const std::vector<uint8_t> first = r.sv.card[slot];
        const uint16_t bpm = r.pj->bpm;
        r.pj->bpm = 77;
        r.with("SHIFT", "OK");
        r.is(r.sv.before[slot] == first, "saved again, the tape keeps the save before");
        r.wait(2000);
        r.turn("VERSION", -1);
        r.press("OK");
        r.is(r.pj->bpm == bpm, "and it opens");
        r.wait(6000);
        r.press("UNDO");
        r.wait(2000);
        before = r.sv.card[slot];
    }
    r.at("**Keep both versions**");
    r.press("HOME");
    r.press("PROJECTS");
    const auto name = [&](int slot) {
        SlotInfo si;
        return r.sv.slotInfo(slot, si) ? std::string(si.name) : std::string();
    };
    const auto rowTo = [&](int to) { r.turn("ROW", to - r.ui->slot()); };
    rowTo(0);
    r.press("OK");
    r.press("PROJECTS");
    const std::string first = name(0);
    rowTo(1);
    r.with("SHIFT", "OK");
    r.is(name(1) == first + " 2" && r.sv.card[0] == before, "both are kept, the new one numbered");
    r.at("**Copy a saved song**");
    rowTo(0);
    r.marked("COPY");
    rowTo(2);
    r.marked("PASTE");
    r.is(!r.sv.card[2].empty(), "a second one of it");
    r.at("**Delete one of yours**");
    r.marked("CLEAR");
    r.is(!r.sv.card[2].empty(), "once asks");
    r.wait(500);
    r.marked("CLEAR");
    r.is(r.sv.card[2].empty(), "again deletes");
    r.at("The next song comes in on the bar line");
    r.press("HOME");
    r.press("PLAY");
    r.wait(700);
    r.press("PROJECTS");
    const std::string old = r.pj->name, next = kStarters[2].name;
    r.hold("KNOBS");
    r.turn("ROW", -3);
    r.letGo("KNOBS");
    r.turnTo("ROW", "NEW 3");
    while (r.tp.gstep % cap::kStepsPerBar != 2) r.wait(20);   // early in a bar
    r.press("OK");
    r.is(r.tp.playing && r.pj->name == old, "the old song plays to the end of its bar");
    const auto changes = [&](const std::string& to, const char* how) {
        for (int i = 0; i < 60 && r.pj->name != to; ++i) r.wait(100);
        r.wait(200);
        r.is(r.tp.playing && r.pj->name == to, how);
    };
    changes(next, "the new one starts, playing");
    r.press("UNDO");
    changes(old, "UNDO changes back, playing");
    r.with("SHIFT", "UNDO");
    changes(next, "and the new one again");
    r.press("UNDO");
    changes(old, "(back)");
    r.press("STOP");
    r.at("**A song from one of your tapes**");
    r.press("HOME");
    r.press("PROJECTS");
    rowTo(1);
    r.press("OK");
    r.wait(3000);
    r.press("HOME");
    r.turn("TEMPO", 3);
    r.wait(3000);
    const uint32_t mine = projectMark(*r.pj);
    r.press("PROJECTS");
    rowTo(0);
    r.press("OK");
    r.wait(3000);
    r.is(projectMark(*r.pj) != mine, "another over it");
    SlotInfo si;
    r.press("PROJECTS");
    rowTo(1);
    r.is(r.ui->slotInfo(1, si) && si.left, "its tape says NOT SAVED");
    r.press("OK");
    r.is(projectMark(*r.pj) == mine && r.ui->edited(), "and loads with the changes");
    r.press("PROJECTS");
    r.press("OK");
    r.is(projectMark(*r.pj) != mine && !r.ui->edited(), "once more as saved");
    r.press("PROJECTS");
    r.press("OK");
    r.is(projectMark(*r.pj) == mine, "again with the changes");
    r.press("PROJECTS");
    r.with("SHIFT", "OK");
    r.press("OK");
    r.is(r.ui->slotInfo(1, si) && !si.left && !r.ui->edited(), "saving it keeps what you hear");
    for (const bool written : {false, true}) {
        r.press("HOME");
        r.press("PROJECTS");
        rowTo(kNewRow);
        r.press("OK");
        r.wait(3000);
        r.turn("TEMPO", 3);
        if (written) {
            r.turned("STEPS");
            r.lane(2);
            r.press("HOME");
        }
        r.wait(3000);
        const bool was = r.ui->slotInfo(2, si);
        const uint32_t song = notesMark(*r.pj);
        r.press("PROJECTS");
        rowTo(0);
        r.press("OK");
        r.wait(3000);
        r.is(!was && r.ui->slotInfo(2, si) == written,
             written ? "the first empty tape has it" : "one that was played with takes none");
        if (!written) continue;
        r.press("PROJECTS");
        rowTo(2);
        r.press("OK");
        r.is(notesMark(*r.pj) == song && !r.ui->edited(), "whole, and saved");
        r.press("PROJECTS");
        r.marked("CLEAR");
        r.wait(500);
        r.marked("CLEAR");
        r.is(!r.ui->slotInfo(2, si), "(and off it again)");
    }
    r.at("**Anything else is not kept**");
    r.press("HOME");
    r.press("PROJECTS");
    rowTo(kNewRow);
    r.press("OK");
    r.wait(3000);
    r.turn("TEMPO", 3);
    r.wait(3000);
    const uint32_t turned = projectMark(*r.pj);
    r.press("PROJECTS");
    rowTo(1);
    r.press("OK");
    r.wait(3000);
    r.is(projectMark(*r.pj) != turned, "another song");
    r.press("UNDO");
    r.is(projectMark(*r.pj) == turned, "UNDO brings it back");
}

void readSong() {
    Reader r("song");
    makeDemo(*r.pj);
    r.pj->rowLen = 0;
    r.pj->nRowEvents = 0;
    r.ui->undoing().start();
    const auto row = [&] {
        std::string s;
        for (int i = 0; i < r.pj->rowLen; ++i) s += std::to_string(r.pj->row[i].ground + 1) + " ";
        return s;
    };
    r.song();
    r.hold("HOME");
    for (int g : {1, 2, 3}) r.lane(g);
    r.letGo("HOME");
    r.press("HOME");
    r.at("opens `SONG`, where your Grounds stand in order");
    r.with("SHIFT", "HOME");
    r.is(r.ui->onSong(), "the song's page");
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.press("FACE ON");
    r.press("PLAY");
    r.wait(200);
    r.is(r.tp.songPlaying && r.tp.pat == 1, "PLAY plays from the part you picked");
    r.press("STOP");
    r.with("SHIFT", "PLAY");
    r.wait(200);
    r.is(r.tp.songPlaying && r.tp.pat == 0, "with SHIFT from the first");
    r.press("STOP");
    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    while (r.ui->rowCursor() < 1) r.press("FACE ON");
    r.at("**Write the order**");
    {
        const std::string was = row();
        for (int i = 0; i < 40 && r.pj->rowLen; ++i) r.marked("CLEAR");
        r.hold("HOME");
        for (int g : {1, 2, 3}) r.lane(g);
        r.letGo("HOME");
        r.is(row() == "1 2 3 ", "one after another: " + row());
        r.press("PLAY");
        r.is(r.tp.songPlaying && r.tp.pat == 0, "and PLAY plays them from the first");
        r.press("STOP");
        while (row() != was && r.pj->rowLen > 3) r.press("UNDO");
    }
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.press("FACE ON");
    r.is(r.ui->rowCursor() == 1, "the next part");
    r.press("FACE BACK");
    r.press("FACE ON");
    r.at("**Add one**");
    r.press("OK");
    r.is(row() == "1 2 2 3 ", "a copy after it: " + row());
    r.at("**Move or remove one**");
    r.press("FACE BACK");
    r.press("FACE ON");
    r.marked("COPY");
    r.marked("PASTE");
    r.is(row() == "1 2 2 2 3 " || r.pj->rowLen == 5, "a part taken along: " + row());
    r.press("UNDO");
    const int at = r.ui->rowCursor();
    r.marked("CLEAR");
    r.is(r.pj->rowLen == 3, "CLEAR takes it out: " + row() + std::to_string(at));
    r.at("**Let Folly write the next part**");
    for (int i = 0; i < 40 && r.pj->rowLen; ++i) r.marked("CLEAR");
    r.hold("HOME");
    r.lane(1);
    r.lane(2);
    r.is(has(toast(r), "SLOT 2 GROUND 2"), "each says its slot");
    r.lane(1);
    r.is(has(toast(r), "SLOT 3 GROUND 1"), "the third too");
    r.letGo("HOME");
    r.is(row() == "1 2 1 ", "one after another: " + row());
    r.press("PLAY");
    r.is(r.tp.songPlaying && r.tp.pat == 0, "and PLAY plays them from the first");
    r.press("STOP");

    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    while (r.ui->rowCursor() < 1) r.press("FACE ON");
    const std::string order = row();
    r.is(r.says("NEXT PART") == "CHORUS", "it rests on the first");
    r.turnTo("NEXT PART", "BREAKDOWN");
    const Ground picked = r.pj->grounds[1];
    const int was = r.pj->rowLen;
    r.press("OK");
    const int made = r.pj->row[2].ground;
    r.is(r.pj->rowLen == was + 1 && !memcmp(&picked, &r.pj->grounds[1], sizeof picked) &&
             !groundEmpty(*r.pj, r.pj->grounds[made]),
         "a place after this one, and the picked Ground as it was: " + row() + toast(r));
    r.turn("NEXT PART", -1);
    r.turnTo("NEXT PART", "BREAKDOWN");
    r.press("OK");
    r.is(r.pj->rowLen == was + 2, "another one of the same kind: " + row() + toast(r));
    r.press("UNDO");
    r.is(r.pj->rowLen == was + 1, "UNDO takes one back");
    r.press("UNDO");
    r.is(row() == order, "(and the other)");
    const Ground had = r.pj->grounds[1];
    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    while (r.knob("NEXT PART")) r.turn("NEXT PART", 1);
    r.turn("STARTER", 1);
    r.press("OK");
    r.is(memcmp(&had, &r.pj->grounds[1], sizeof had), "another beginning on it");
    r.press("UNDO");
    r.is(!memcmp(&had, &r.pj->grounds[1], sizeof had), "(and UNDO)");
    r.at("**Another kit for a slot**");
    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    while (r.ui->rowCursor() < 1) r.press("FACE ON");
    r.is(r.says("KIT") == "YOURS", "until then it plays on yours");
    const Sound yours = r.sound(0);
    for (int i = 0; i < 2; ++i) r.turn("KIT", 1);   // (the first may be the kit the song was made with)
    r.is(r.pj->row[1].kit && !r.pj->row[0].kit && !memcmp(&yours, &r.sound(0), sizeof yours),
         "the picked part, and nothing yet");
    r.press("PLAY");
    r.wait(300);
    r.is(r.tp.songPlaying && memcmp(&yours, &r.sound(0), sizeof yours), "it plays on the other kit");
    r.press("COLOUR");
    r.turn("FILTER", 9);
    r.song();
    r.bars(r.ground().bars + 1);
    r.is(r.tp.playRow == 2 && !memcmp(&yours, &r.sound(0), sizeof yours),
         "your own come back at a part that says YOURS, without the turn");
    r.press("STOP");
    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    r.press("PLAY");
    r.wait(300);
    r.press("STOP");
    r.wait(300);
    r.is(!memcmp(&yours, &r.sound(0), sizeof yours), "and when the song stops");
    {   // (the same line: the song remembers a card's kit by its name)
        r.sv.withKits();
        app::Kit kept;
        app::kitOf(*r.pj, "ATTIC", kept);
        kept.sounds[0].colour[engines::colour::LEVEL] = -12;
        *r.sv.kitBank.next() = kept;
        r.sv.kitBank.add(true);
        r.turnTo("KIT", kept.name, 1);
        r.is(r.pj->row[1].kit >= app::kSlotKitNamed && !strcmp(r.pj->rowKits[0], kept.name),
             "a kit you kept, by its name");
        r.sv.kitBank.remove(0);
        r.is(r.says("KIT") == std::string("?") + kept.name, "on a card without it the knob shows the name with a ?");
        r.press("PLAY");
        r.wait(300);
        r.is(r.tp.songPlaying && !r.tp.songKit.on && !memcmp(&yours, &r.sound(0), sizeof yours),
             "and the part plays your own sounds");
        r.press("STOP");
        r.wait(300);
        *r.sv.kitBank.next() = kept;
        r.sv.kitBank.add(true);
        r.turnTo("KIT", kept.name, 1);
        r.press("PLAY");
        r.wait(300);
        r.is(r.tp.songKit.on >= app::kSlotKitNamed && r.sound(0).colour[engines::colour::LEVEL] == -12,
             "with it on the card, it plays on it");
        r.press("STOP");
        r.wait(300);
    }
    r.turnTo("KIT", "YOURS", -1);
    r.sv.hasKits = false;
    r.at("**Lift a slot to another chord**");
    const uint8_t scale = r.pj->scale;
    r.pj->scale = 0;
    r.press("KNOBS");
    r.is(r.says("MOVE") == "-", "no steps to go without a scale");
    r.pj->scale = 1;
    const auto move = [&] { return (int)r.pj->row[r.ui->rowCursor()].move; };
    r.turn("MOVE", 3);
    r.is(r.says("MOVE") == "+3 I>IV" && move() == 3, "three up: " + r.says("MOVE"));
    r.turn("MOVE", -20);
    r.is(r.says("MOVE") == "-7", "an octave down is its own chord: " + r.says("MOVE"));
    r.turn("MOVE", 7);
    r.is(move() == 0, "and back");
    r.pj->scale = scale;
    r.press("KNOBS");
    r.at("**A tempo of its own for a Ground**");
    while (r.ui->rowCursor() > 1) r.press("FACE BACK");
    const int songs = r.pj->bpm;
    r.turnTo("TEMPO", "SONG", -1);
    r.turnTo("TEMPO", "OWN", 1);
    Ground& paced = r.pj->grounds[r.pj->row[1].ground];
    r.is(paced.bpm == songs, "what is heard now");
    paced.bpm = (uint16_t)(songs + 20);
    r.turnTo("TEMPO", "OVER 4 BARS", 1);
    r.press("PLAY");
    r.wait(300);
    r.is(r.tp.slideBpm && r.tp.slideBpm < songs + 20, "it slides in from the Ground before");
    r.press("STOP");
    r.turnTo("TEMPO", "SONG", -1);
    r.at("Press {{key:SHIFT}} + {{key:PRINT}}, on any page");
    {
        const std::string parts = row();
        const std::unique_ptr<Project> was(new Project(*r.pj));
        r.press("HOME");
        r.press("PLAY");
        r.bars(r.pj->grounds[r.tp.pat].bars + 1);
        r.with("SHIFT", "PRINT");
        r.is(has(toast(r), "KEPT") && row() == parts, "a new Ground, and the song as it was: " + row() + toast(r));
        r.press("UNDO");
        r.is(row() == parts && !memcmp(was->grounds, r.pj->grounds, sizeof was->grounds),
             "one UNDO takes all of it back");
        r.press("STOP");
    }
    r.at("To put the new Ground in the song");
    r.song();
    r.turn("GROUND", 1);
    r.turn("GROUND", -1);
    r.at("1. Put your Grounds in order");
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.press("PLAY");
    r.press("REC");
    r.is(r.ui->taking(), "a take");
    r.at("2. Perform, on any page");
    r.press("HOME");
    r.lane(2);
    r.press("MUTE");
    r.hold("FILL");
    r.wait(300);
    r.letGo("FILL");
    r.press("COLOUR");
    r.hold("TEMP");
    r.turn("FILTER", -9);
    r.letGo("TEMP");
    r.bars(1);
    r.at("ends the take");
    r.press("REC");
    r.wait(500);
    r.is(!r.ui->taking() && r.pj->nRowEvents >= 2, "what landed is in the song: " + std::to_string(r.pj->nRowEvents));
    r.press("STOP");
    r.press("UNDO");
    r.is(!r.pj->nRowEvents, "one UNDO takes the whole take out");
    r.with("SHIFT", "UNDO");
    r.is(r.pj->nRowEvents, "");
    r.song();
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.at("takes back only the last move");
    r.press("PLAY");
    r.press("REC");
    r.press("HOME");
    r.lane(2);
    r.press("MUTE");
    r.bars(1);
    r.wait(200);
    r.press("UNDO");
    r.is(r.ui->taking(), "UNDO, and the recording goes on");
    r.press("STOP");
    r.press("UNDO");
    r.song();
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.at("**Your sounds stay as you made them.**");
    const int own = r.pj->sounds[0].colour[engines::colour::LEVEL];
    const auto level = [&] { return (int)r.pj->sounds[0].colour[engines::colour::LEVEL]; };
    r.press("PLAY");
    r.press("REC");
    r.press("HOME");
    r.lane(1);
    r.press("MIX");
    r.turn("LEVEL", -5);
    r.bars(1);
    r.is(level() != own, "a knob turned in a take");
    r.press("STOP");
    r.is(level() == own && r.pj->moves.n, "goes home at STOP, and the song has it");
    r.song();
    r.press("PLAY");
    r.press("HOME");
    r.press("MIX");
    r.bars(1);
    r.is(level() != own, "the song moves it");
    r.turn("LEVEL", 9);
    const int mine = level();
    r.wait(300);
    r.is(level() == mine, "turned while it plays, it is yours until the next part");
    r.press("REC");
    r.hold("TEMP");
    r.turn("LEVEL", -9);
    r.is(level() != mine, "TEMP over it");
    r.letGo("TEMP");
    r.bars(1);
    r.is(level() == mine, "there and back");
    r.press("STOP");
    r.is(level() == own, "and at STOP all is home");
    r.song();
    r.at("**Record from an empty song page**");
    const std::unique_ptr<Project> full(new Project(*r.pj));
    r.pj->rowLen = 0;
    r.pj->nRowEvents = 0;
    r.pj->moves.n = 0;
    r.is(r.ui->onSong(), "the empty song page");
    r.press("REC");
    r.press("PLAY");
    r.is(r.ui->draft(), "a song is being made");
    r.hold("HOME");
    r.lane(2);
    r.letGo("HOME");
    r.bars(r.ground().bars + 1);
    r.is(r.tp.pat == 1, "the Ground that comes next");
    r.bars(1);
    r.press("STOP");
    r.is(r.pj->rowLen == 2 && r.pj->row[1].ground == 1, "every Ground is the next slot");

    r.at("**Mend one change**");
    rowEventAdd(*r.pj, 0, 4, core::Landing{core::LandKind::MuteSet, core::LandGrid::Step, 2, 0, 1});
    const int changes = rowSlotEvents(*r.pj, 0);
    r.song();
    while (r.ui->rowCursor() > 0) r.press("FACE BACK");
    r.press("KNOBS");
    r.is(r.ui->onChanges(), "a level under the song");
    r.turn("CHANGE", 1);
    r.is(r.ui->rowPicked().at == 0, "a change in the slot");
    const int step = r.pj->rowEvents[0].step;
    r.turn("WHEN", 1);
    r.is(r.ui->rowPicked().at >= 0 && r.pj->rowEvents[r.ui->rowPicked().at].step > step, "moves a step");
    r.marked("CLEAR");
    r.is(rowSlotEvents(*r.pj, 0) == changes - 1 && r.pj->rowLen == 2, "CLEAR takes it out, and the slot stays");
    *r.pj = *full;
    r.wait(200);
    r.press("KNOBS");
    r.at("turn {{knob:SONG/ROUND}} to a number");
    r.turn("ROUND", 3);
    const std::string before = row();
    r.press("OK");
    r.is(r.pj->rowLen > 3 && r.ui->rowRound(), "a whole song dealt: " + row());
    r.press("UNDO");
    r.is(row() == before, "UNDO brings the other back");
    r.press("HOME");
    r.press("PLAY");
    r.bars(1);
    r.song();
    r.turn("ROUND", 1);
    r.turn("ROUND", -1);
    r.press("OK");
    r.bars(2);
    r.is(r.tp.songPlaying && r.ui->rowRound(), "the Round plays");
    r.press("UNDO");
    r.bars(2);
    r.is(r.tp.playing && !r.tp.songPlaying && row() == before, "and the Ground is back, without a stop");
    r.turn("ROUND", 1);
    r.press("REC");
    r.press("OK");
    r.is(row() == before, "not into a recording");
    r.press("STOP");
    r.at("brings that one back");
    r.song();
    r.turn("ROUND", 1);
    r.press("OK");
    r.press("UNDO");
    r.is(row() == before, "the song that was there");
}

void readExport() {
    Reader r("export");
    r.at("to `EXPORT`");
    r.press("PROJECTS");
    r.hold("KNOBS");
    r.turn("ROW", 2);
    r.letGo("KNOBS");
    r.is(r.ui->projSub() == 2, "EXPORT");
    r.at("3. Press {{key:OK}}");
    r.press("OK");
    r.is(r.ui->exporting(), "it starts");
    r.press("STOP");
    r.is(r.sv.exportCancels, "it gives up");
    r.is(r.pj->rowLen || r.says("EXPORTS") == "G1", "no song row, one Ground: " + r.says("EXPORTS"));
    r.at("`TO SHARE` puts the song and your samples");
    r.sv.exportResult = EXPORT_STOPPED;
    r.wait(400);
    r.sv.lib = r.lib;
    r.turnTo("EXPORT", "TO SHARE", 1);
    r.press("OK");
    r.wait(400);
    r.is(!r.ui->exporting() && r.sv.songFiles.size() == 1, "the song is in its folder");
    char folder[64] = "", song[64] = "";
    if (r.sv.songFiles.empty()) return;
    r.is(sscanf(r.sv.songFiles.begin()->first.c_str(), "Sample/%63[^/]/%63[^/]", folder, song) == 2, "in Sample");
    r.press("SOUNDS");
    r.turnTo("ENGINE", "FILES", -1);
    r.wait(400);
    const Dig& files = r.ui->browse().dig();
    const auto into = [&](const char* name) {
        for (int i = 0; i < files.count() && strcmp(files.name(r.ui->browseIdx()), name); ++i) r.turn("SCROLL", 1);
        r.press("OK");
        r.wait(400);
    };
    into("Sample");
    into(folder);
    into(song);
    r.is(r.ui->loadedSlot() == kFileRow, "and it plays");
    r.pj->rowLen = 1;
    r.pj->row[0].kit = kSlotKitNamed;
    strcpy(r.pj->rowKits[0], "MY KIT");
    r.press("PROJECTS");
    r.hold("KNOBS");
    r.turn("ROW", 2);
    r.letGo("KNOBS");
    r.press("OK");
    r.is(!r.ui->exporting(), "a song with a card kit");
}
void readFinds() {
    Reader r("finds");
    r.at("after {{key:STOP}} the screen tells you");
    r.press("PLAY");
    r.hold("TEMP");
    r.turn("ALL FILTER", 0);
    r.letGo("TEMP");
    r.bars(1);
    r.press("STOP");
    r.with("SHIFT", "HAND");
    r.is(r.ui->onFinds(), "everybody's half of HAND");
    const std::string first = r.says("FIND");
    r.is(r.turn("FIND", 1) != first, "the next one");
    r.at("goes from the shore to four places");
    r.is(has(r.turn("PLACE", 1), "BEACH"), "the first place");
    r.is(has(r.turn("PLACE", -1), "SHORE"), "and back");
    r.press("OK");
    r.is(!has(r.says("PLACE"), "SHORE"), "and OK goes where the light is");
    r.at("plays the thing you picked");
    {
        const int at = r.ui->findsPage().picked();
        r.press("OK");
        r.is(r.ui->findsPage().inPlace() && r.ui->findsPage().picked() == at, "it moves, and nothing else changes");
    }
    r.at("goes on to `CREDITS`");
    r.press("FACE ON");
    r.is(r.ui->onCredits(), "one face on");
    r.is(has(r.turn("THANKS", 1), "RANDOMWAVES"), "the first of them");
    r.press("OK");
    r.is(r.ui->credits().out(1) || r.ui->credits().out(0), "and OK sends the next");
    r.press("HOME");
    {
        r.sv.newKnock = "NEXT\n0 2 100\n375 2 100\n750 2 100\n";
        r.ui->readControllers();
        r.at("takes you to {{key:HOME}} and does what it always does");
        r.is(r.ui->onKnock(), "the first start is on the evening shore");
        r.wait(100);
        r.sounded();
        r.wait(2500);
        {
            const int n = r.sounded();
            r.is(n == 3, "three knocks: " + std::to_string(n));
        }
        const auto steps = [&] {
            int n = 0;
            for (int l = 1; l <= cap::kLanes; ++l) n += r.hits(l);
            return n;
        };
        const int was = steps();
        r.lane(1);
        r.lane(2);
        r.lane(1);
        r.sounded();
        r.wait(5000);
        r.is(r.sounded() >= 3 && steps() == was, "and an answer to yours, and nothing in the song");
        r.press("HOME");
        r.is(r.home() && r.sv.knock == "HEARD\n", "HOME, and it does not come again");
    }
    {
        const int was = r.pj->rowLen;
        r.at("then {{key:OK}} twice");
        r.with("SHIFT", "PROJECTS");
        r.press("OK");
        r.is(!r.ui->showing(), "once only asks");
        r.press("OK");
        r.is(r.ui->showing() && r.tp.playing, "the demo plays");
        r.bars(2);
        r.press("MIX");
        r.is(!r.ui->showing() && !r.tp.playing && r.pj->rowLen == was, "the song is back");
        r.is(r.ui->mode() == Mode::Info, "and the touch opened nothing");
        r.press("UNDO");
        r.is(!r.ui->showing(), "UNDO is a key again");
    }
}

void readMidi() {
    Reader r("midi");
    const auto cc = [&](int n, int v) {
        r.ui->midiIn({midi::Type::ControlChange, 0, (uint8_t)n, (uint8_t)v});
        r.ui->midiKnobs();
    };
    r.at("and go to the first of its three pages");
    r.cables();
    r.is(r.ui->onCables() && r.knob("CLOCK IN"), "how the sockets are used");
    r.press("FACE ON");
    r.is(!r.ui->onCables() && r.knob("HEARS"), "each lane's");
    r.lane(3);
    r.is(r.ui->sel() == 2, "the lane on screen");
    r.press("HOME");
    const auto waits = [&] {
        UiFrameState f;
        r.ui->tick();
        r.ui->frame(f);
        return std::string(f.tp.waitsFor ? f.tp.waitsFor : "");
    };
    const auto setup = [&] {
        r.press("HOME");
        r.cables();
    };
    r.at("takes back your last turn");
    setup();
    r.turn("THRU", 1);
    r.press("UNDO");
    r.is(has(r.says("THRU"), "OFF"), "undo takes the turn back");
    r.turn("THRU", 1);
    r.marked("CLEAR");
    r.wait(600);
    r.is(has(r.says("THRU"), "ON"), "it asks");
    r.marked("CLEAR");
    r.is(has(r.says("THRU"), "OFF"), "every socket as on the first day");
    r.sv.dims = true;
    r.hold("KNOBS");
    r.turn("SCREEN", -1);
    r.turn("KEY LIGHTS", -1);
    r.is(has(r.says("SCREEN"), "90%") && has(r.says("KEY LIGHTS"), "DIM"), "darker, and the lights dim");
    r.is(has(r.says("PHONES"), "0 dB"), "as loud as LINE OUT's level has it, until turned");
    r.turn("PHONES", -3);
    r.is(has(r.says("PHONES"), "-3 dB"), "the headphones down");
    r.letGo("KNOBS");
    r.is(r.sv.light.screen == app::Brightness::kSteps - 1 && r.sv.light.dimKeys && r.sv.light.phones == -3,
         "the instrument has all three");
    r.sv.dims = false;
    r.at("turn {{knob:MIDI/KEYS PLAY}} to `BY CHANNEL`");
    setup();
    r.is(has(r.says("KEYS PLAY"), "LANE ON SCREEN"), "the lane on screen, from the start");
    r.is(has(r.turn("KEYS PLAY", 1), "BY CHANNEL"), "or each lane its channel");
    r.turn("KEYS PLAY", -1);
    setup();
    r.press("FACE ON");
    r.lane(3);
    r.is(has(r.says("SENDS TO"), "SAME") && !has(r.turn("SENDS TO", 1), "SAME") && has(r.turn("SENDS TO", -16), "SAME"),
         "on the channel it hears, or another");
    r.at("1. Set {{knob:MIDI/SENDS TO}}");
    r.is(!has(r.turn("SENDS TO", 2), "SAME"), "a channel of its own to send on");
    r.at("2. To hear it only there");
    r.is(has(r.turn("PLAYS", 1), "OUT ONLY"), "and not here");
    r.is(has(r.turn("PLAYS", 1), "HERE ONLY"), "or here alone");
    r.turn("PLAYS", -2);
    r.at("3. Pick its program");
    r.is(has(r.turn("PATCH", 5), "5"), "the program there");
    r.is(!has(r.turn("AS NOTE", 40), "AS PLAYED"), "one note, for a drum machine");
    r.turn("AS NOTE", -200);
    r.turn("PATCH", -200);
    r.turn("SENDS TO", -20);
    r.at("**It leads, by MIDI**");
    setup();
    r.is(has(r.turn("CLOCK IN", 1), "FOLLOW"), "a START from outside leads");
    r.press("PLAY");
    r.bars(1);
    r.is(waits().empty() && r.tp.playing, "with no clock there, it plays alone");
    r.press("STOP");
    r.is(has(r.turn("CLOCK IN", -1), "IGNORE"), "and back");
    r.at("**It leads, by pulses**");
    r.is(has(r.turn("PULSES IN", 1), "FOLLOW"), "it follows pulses");
    r.tp.clockExt = 2;   // (as Instrument does)
    r.press("PLAY");
    r.wait(5000);
    r.is(waits() == "SYNC", "it waits, and goes on saying so");
    r.press("STOP");
    r.is(waits().empty(), "stopped");
    r.press("PLAY");
    r.is(waits() == "SYNC", "PLAY first");
    r.is(has(r.says("RATE IN"), "2 A BEAT"), "two, from the start");
    r.is(has(r.turn("RATE IN", 1), "4 A BEAT"), "and more");
    r.turn("RATE IN", -1);
    r.at("**Folly leads**");
    r.press("STOP");
    r.is(has(r.turn("SENDS", 1), "CLOCK+START"), "a clock and START, no notes");
    r.turn("SENDS", -1);
    r.is(has(r.turn("RATE OUT", 1), "4 A BEAT"), "two, or more");
    r.turn("RATE OUT", -1);
    r.is(has(r.turn("PULSES OUT", 1), "ALWAYS"), "or all the time");
    r.turn("PULSES OUT", -1);
    r.press("PLAY");
    r.is(has(r.turn("CLOCK IN", -1), "IGNORE") && has(r.turn("PULSES IN", -1), "IGNORE"), "its own clock");
    r.tp.clockExt = 0;
    r.bars(1);
    r.is(waits().empty() && r.tp.playing, "it plays on");
    r.press("STOP");
    r.at("lets Folly sit in the middle of a chain");
    r.is(has(r.turn("THRU", 1), "ON"), "what comes in goes on");
    r.turn("THRU", -1);
    r.press("HOME");
    r.at("Notes on channel 16 set the chord");
    r.press("NOTES");
    r.is(r.says("PITCH") == "AUTO", "what suits the sound");
    r.is(has(r.turnTo("PITCH", "FOLLOWS CHORD", -1), "CHORD"), "with the chords");
    r.turnTo("PITCH", "AUTO");
    r.press("HOME");
    r.press("PLAY");
    r.bars(1);
    r.hold("HARMONY");
    r.is(r.ui->harmonyHeld(), "held, any keyboard sets the chord");
    r.letGo("HARMONY");
    r.press("STOP");
    setup();
    r.hold("KNOBS");
    r.is(r.says("CHORDS ON") != "", "another channel for them, or none");
    r.letGo("KNOBS");
    r.press("HOME");
    r.at("One finger is the chord built on that note");
    {
        Progression& p = r.ground().prog;
        const Progression was = p;
        const auto finger = [&](int note) {
            NoteSet down;
            r.ui->chordKeys(down);
            down.set(note);
            r.ui->midiControl({midi::Ctl::ChordKey, (uint8_t)note, 0, 0});
            r.ui->chordKeys(down);
            r.ui->chordKeys(NoteSet{});
        };
        r.open("HARMONY");
        const int fifth = 60 + r.pj->key + 7;
        finger(fifth);
        r.is(!memcmp(&was, &p, sizeof was), "stopped, you only hear it");
        const int at = r.ui->harmonyCursor();
        r.press("REC");
        finger(fifth);
        r.is(p.slots[at].degree == 4, "with REC on it is written");
        r.press("REC");
        p = was;
        r.press("HOME");
    }
    r.at("then move a knob or a pedal on your controller");
    r.press("COLOUR");
    r.lane(1);
    const auto filter = [&] { return (int)r.sound(0).colour[engines::colour::FILTER]; };
    r.hold("HARMONY");
    r.turn("FILTER", 1);
    cc(20 + 54, 64);
    r.letGo("HARMONY");
    cc(74, 100);
    cc(74, 127);
    const int far = filter();
    cc(74, 20);
    r.is(filter() != far, "the two go together");
    r.hold("HARMONY");
    r.turn("FILTER", 1);
    r.press("CLEAR");
    r.letGo("HARMONY");
    const int now = filter();
    cc(74, 90);
    r.is(filter() == now, "forgotten");
    r.at("On `TAUGHT`, move a controller");
    r.hold("HARMONY");
    r.turn("FILTER", 1);
    cc(74, 64);
    r.letGo("HARMONY");
    r.cables();
    while (!r.ui->onTaught()) r.press("FACE ON");
    cc(74, 60);
    r.is(r.ui->onTaught() && r.says("ROW") == "1/1", "its row");
    r.turn("ROW", 1);
    r.marked("CLEAR");
    r.is(r.ui->controllers().count() == 1, "it asks first");
    r.wait(500);
    r.marked("CLEAR");
    r.is(!r.ui->controllers().count(), "forgotten here too");
    r.press("UNDO");
    r.is(r.ui->controllers().count() == 1, "UNDO brings it back");
    r.wait(500);
    r.marked("CLEAR");
    r.wait(500);
    r.marked("CLEAR");
    r.press("COLOUR");
    r.lane(1);
    r.at("Now press a pedal that sends CC 89");
    const int home = filter();
    r.hold("TEMP");
    r.turn("FILTER", -20);
    const int away = filter();
    r.letGo("TEMP");
    r.wait(300);
    r.is(filter() == home, "the song goes home");
    r.ui->midiControl({midi::Ctl::Morph, 0, 127, 0});
    r.ui->midiKnobs();
    r.wait(100);
    r.is(abs(filter() - away) < abs(home - away) / 4, "the pedal down, and they travel there");
    r.ui->midiControl({midi::Ctl::Morph, 0, 0, 0});
    r.ui->midiKnobs();
    r.wait(300);
    r.is(filter() == home, "up, and home again");
    r.at("To use another pedal");
    r.hold("HARMONY");
    r.press("TEMP");
    cc(4, 60);
    r.letGo("HARMONY");
    r.is(has(toast(r), "4"), "CC 4 it is");
    r.at("To let a program change load songs");
    setup();
    r.hold("KNOBS");
    r.is(has(r.turn("SONG CHANGE", 1), "ON"), "it may load songs");
    r.turn("SONG CHANGE", -1);
    r.letGo("KNOBS");
}

void readTrouble() {
    Reader r("trouble");
    r.at("nothing sounds, Folly is waiting");
    leader(r.tp, 2);
    r.tp.clockExt = 2;
    r.press("PLAY");
    r.wait(5000);
    UiFrameState f;
    r.ui->tick();
    r.ui->frame(f);
    r.is(f.tp.waitsFor && has(f.tp.waitsFor, "SYNC"), "the screen says what it waits for");
    r.cables();
    r.is(has(r.turn("CLOCK IN", -1), "IGNORE"), "it listens to no clock");
    r.is(has(r.turn("PULSES IN", -1), "IGNORE"), "and PULSES IN is where the line says");
}

void readCard() {
    Reader r("card");
    r.sv.bank = &HostServices::chordPhrase();
    r.at("A MIDI file of chords brings its chords too");
    r.press("STEPS");
    r.turnTo("PATTERN", "PHRASE");
    r.turnTo("KIND", "CHORD");
    r.turnTo("PHRASE", "NIGHT BUS");
    r.press("OK");
    r.is(r.ground().prog.length == 4, "its chords are the Ground's");
}

void readCards() {
    Reader r("cards");
    r.at("Each is a new song on {{key:PROJECTS}}");
    r.press("PROJECTS");
    r.press("OK");
    r.is(name(r) != "", "a Starter");
}

// Every gesture is told in some chapter, or owed. The list only shrinks: a line for a gesture that is told, or that the
// instrument no longer has, comes off.
void everyGestureIsTold() {
    using namespace app::keymap;
    std::set<std::string> owed;
    std::ifstream in(DBOY_MANUAL_OWED);
    for (std::string line; std::getline(in, line);)
        if (!line.empty() && line[0] != '#') owed.insert(line);
    for (int i = 0; i < kGestureCount; ++i) {
        const Gesture& g = kGestures[i];
        const char* key = g.key == kLaneKeys ? "a lane key" : nameOf(g.key);
        if (!key)
            if (const ViewRow* v = viewOfKey(g.key)) key = v->name;
        const std::string row = std::string(key ? key : "?") + " | " + howOf(g.how) + " | " + whereOf(g.where);
        const bool owes = owed.count(row);
        if (!strncmp(g.does, "nothing", 7)) continue;   // (a key that does nothing on a page needs no line)
        if (g.built && !told().count(i))
            ok(owes,
               "no chapter of the manual plays \"" + row + "\" (" + g.does +
                   "): say it in web/manual/manual.md and play it in ManualPlay.h");
        else ok(!owes, "the manual tells \"" + row + "\" now: take its line off web/manual/owed.txt");
    }
}

void playTheManual() {
    Rig().ui->phrases();   // (a host's own bank of phrases, made on first use)
    readPlayIt();
    readFirstBeat();
    readKeep();
    readSheet();
    readPanel();
    readHome();
    readStep();
    readNotes();
    readSource();
    readWorlds();
    readEnergy();
    readHarmony();
    readSounds();
    readEngines();
    readPrism();
    readSampler();
    readRecording();
    readColour();
    readMovers();
    readMix();
    readFx();
    readPerform();
    readProjects();
    readSong();
    readExport();
    readFinds();
    readMidi();
    readCard();
    readTrouble();
    readCards();
    // (`what` shows how a key is written)
    for (const ManualChapter& c : manual())
        ok(c.played || c.lines.empty() || c.id == "what",
           "the manual's chapter " + c.id + " names keys or knobs, and nothing plays it");
    everyGestureIsTold();
}

}   // namespace
