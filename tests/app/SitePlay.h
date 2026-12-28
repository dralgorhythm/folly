#pragma once
// What the site says about a key, played as the manual is (ManualPlay.h): the start page (web/guide), the line under
// the panel of Online Folly (web/www/panel.js) and the README. A line that is new, moved or gone stops here, and so
// does one the instrument no longer does.
#include <regex>
#include <sstream>

namespace {

std::string webFile(const char* path) {
    std::ifstream in(std::string(DBOY_WEB "/") + path);
    std::stringstream s;
    s << in.rdbuf();
    ok(!s.str().empty(), std::string("there is a ") + path);
    return s.str();
}
std::string between(const std::string& s, const char* from, const char* to) {
    const size_t a = s.find(from);
    ok(a != std::string::npos, std::string("the page still has ") + from);
    return a == std::string::npos ? "" : s.substr(a, s.find(to, a) - a);
}

// KEY: "words", as panel.js and words.mjs list them. panel.js has its own names for the keys with no page
void captions(const char* chapter, const std::string& list, const char* row) {
    static const std::map<std::string, std::string> kNames = {
        {"ADD", "PRINT"}, {"UP", "LANE UP"}, {"DOWN", "LANE DOWN"}, {"LEFT", "FACE BACK"}, {"RIGHT", "FACE ON"}};
    ManualChapter c{chapter, {}};
    const std::regex one(row);
    for (std::sregex_iterator m(list.begin(), list.end(), one), end; m != end; ++m) {
        const auto name = kNames.find((*m)[1]);
        if ((*m)[2].length())
            c.lines.push_back({(*m)[2], {"key:" + (name == kNames.end() ? (*m)[1].str() : name->second)}});
    }
    manual().push_back(c);
}

void readTheSite() {
    captions("Online Folly's keys", between(webFile("www/panel.js"), "const TIPS", "};"),
             "([A-Z]+): \"((?:[^\"\\\\]|\\\\.)*)\"");
    const std::string words = webFile("guide/words.mjs");
    captions("the start page's keys",
             between(words, "export const left", "\n};") + between(words, "export const right", "\n};"),
             "\"?([A-Z][A-Z ]*)\"?: \\[\"[^\"]*\", \"([^\"]*)\"");
    ManualChapter start{"the start page", {}}, readme{"the README", {}};
    std::istringstream page(webFile("guide/page.html")), front(webFile("../README.md"));
    for (std::string line; std::getline(page, line);) {
        ManualLine l{line, {}};
        for (size_t a = line.find("{{chip:"); a != std::string::npos; a = line.find("{{chip:", a + 2))
            l.names.push_back("key:" + line.substr(a + 7, line.find("}}", a) - a - 7));
        if (!l.names.empty() || line.find("Hold ") != std::string::npos) start.lines.push_back(l);
    }
    static const std::regex key("\\b(TEMP|PRINT|SHIFT|KNOBS|HAND|WORLD|FILL|SOUNDS|STEPS|NOTES|HARMONY)\\b");
    for (std::string line; std::getline(front, line);) {
        ManualLine l{line, {}};
        for (std::sregex_iterator m(line.begin(), line.end(), key), end; m != end; ++m)
            l.names.push_back("key:" + (*m)[1].str());
        if (!l.names.empty()) readme.lines.push_back(l);
    }
    manual().push_back(start);
    manual().push_back(readme);
}

int filterOf(Reader& r) { return r.snd().colour[engines::colour::FILTER]; }
void tempGoesHome(Reader& r) {   // held, turned, let go
    r.press("PLAY");
    r.press("COLOUR");
    const int was = filterOf(r);
    r.hold("TEMP");
    r.turn("FILTER", -20);
    r.is(filterOf(r) != was, "away");
    r.letGo("TEMP");
    r.bars(1);
    r.is(filterOf(r) == was, "and home");
    r.press("STOP");
    r.press("HOME");
}
void recordsATap(Reader& r) {
    r.press("CLEAR");
    r.press("CLEAR");
    r.press("PLAY");
    r.press("REC");
    r.wait(330);
    r.lane(1);
    r.wait(400);
    r.press("REC");
    r.press("STOP");
    r.is(r.hits(1) == 1, "a tap is a step");
}
void printKeeps(Reader& r) {
    r.lane(3);
    r.press("PLAY");
    r.bars(r.ground().bars + 1);
    r.press("PRINT");
    r.is(has(toast(r), "PRINTED") || has(toast(r), "ALREADY"), "steps: " + toast(r));
    r.press("STOP");
    r.lane(1);
}
void cardAndBack(Reader& r) {
    r.press("PLAY");
    r.bars(1);
    for (const bool down : {true, false}) {
        r.hold("HAND");
        r.lane(1);
        r.letGo("HAND");
        r.bars(1);
        r.is(r.tp.cards.any() == down, down ? "the card is down" : "and lifts");
    }
    r.press("STOP");
}
void clearsAKnob(Reader& r) {
    r.press("COLOUR");
    r.turn("DRIVE", 9);
    r.hold("CLEAR");
    r.turn("DRIVE", 1);
    r.letGo("CLEAR");
    r.is(!r.snd().colour[engines::colour::DRIVE], "DRIVE back where it began");
    r.press("HOME");
}
void keysTurnTo(Reader& r, const char* key, KeysAre are) {
    r.hold(key);
    r.wait(500);
    r.is(are == KeysAre::Chords ? r.ui->harmonyHeld() : r.ui->keysAre() == are, std::string(key) + " held");
    r.letGo(key);
    r.is(r.ui->keysAre() == KeysAre::Lanes, "let go: the lanes");
    r.with("SHIFT", key);
    r.is(r.ui->keysAre() == are, "with SHIFT they stay so");
    r.press("HOME");
}
void worldHeld(Reader& r) {
    r.press("WORLD");
    r.turnTo("LANE IN", "NO WORLD", -1);
    r.turn("LANE IN", 1);
    r.wait(400);
    int l = 0;
    const auto in = [&] { return heardFrom(r.ground().lanes[l]) == SRC_WORLD || rideOf(r.ground().lanes[l]); };
    while (in()) ++l;
    for (const bool goes : {true, false}) {
        r.hold("WORLD");
        r.lane(l + 1);
        r.letGo("WORLD");
        r.is(in() == goes, goes ? "a lane goes in" : "or out");
    }
    r.press("HOME");
}
void moverStarts(Reader& r) {
    r.press("COLOUR");
    r.hold("MOD");
    r.turn("FILTER", 20);
    r.letGo("MOD");
    r.is(has(toast(r), "FILTER"), "FILTER moves by itself: " + toast(r));
    r.press("HOME");
}
void bandClimbs(Reader& r) {
    r.press("PLAY");
    r.bars(1);
    const int was = r.tp.energy;
    r.hold("FILL");
    r.wait(1900);
    r.is(r.tp.energy > was, "it climbs");
    r.letGo("FILL");
    r.bars(2);
    r.is(r.tp.energy == was, "and comes home");
    r.press("STOP");
}
void golden(Reader& r, const char* key) {
    r.with("SHIFT", key);
    r.is(r.ui->wholeMix(), std::string("SHIFT and ") + key + ": the whole mix");
    r.press("HOME");
}
void borrowed(Reader& r, const char* key) {
    r.hold(key);
    r.wait(400);
    r.ui->turn(7, 1);
    r.letGo(key);
    r.is(r.home(), std::string(key) + " let go: back");
    r.wait(500);
}
void opens(Reader& r, const char* key, const char* knob) {
    r.press(key);
    r.is(r.knob(knob), std::string(key) + " has " + knob);
    r.press("HOME");
}

void playOnlineKeys() {
    Reader r("Online Folly's keys");
    makeDemo(*r.pj);
    r.sv.recOn = true;
    r.at("the square");
    r.press("PLAY");
    r.press("STOP");
    r.is(!r.tp.playing, "stopped");
    r.at("the triangle");
    r.press("PLAY");
    r.is(r.tp.playing, "it plays");
    r.press("PLAY");
    r.is(!r.tp.playing, "or stops");
    r.with("SHIFT", "HOME");
    r.press("OK");
    r.press("HOME");
    r.with("SHIFT", "PLAY");
    r.is(r.tp.playing && r.tp.songPlaying, "with SHIFT the song");
    r.press("STOP");
    r.at("the large ring");
    recordsATap(r);
    r.press("UNDO");
    r.with("SHIFT", "REC");
    r.is(r.ui->mode() == Mode::Record, "the sound recorder");
    r.press("HOME");
    r.at("what the lane just played becomes its steps");
    printKeeps(r);
    {
        const int from = r.tp.pat;
        r.press("PLAY");
        r.bars(r.ground().bars + 1);
        r.with("SHIFT", "PRINT");
        r.bars(1);
        r.is(r.tp.pat != from || r.tp.nextPat != from, "all ten: the next Ground, " + toast(r));
        r.press("STOP");
        r.press("UNDO");
    }
    r.at("the lane before");
    r.lane(2);
    r.press("LANE UP");
    r.is(!r.ui->sel(), "lane 1");
    r.at("the lane after");
    r.press("LANE DOWN");
    r.is(r.ui->sel() == 1, "lane 2");
    r.lane(1);
    r.at("asks, and again empties the lane");
    clearsAKnob(r);
    r.turned("STEPS");
    r.lane(1);
    if (!r.on(1, 1)) r.lane(1);
    r.laneDown(1);
    r.wait(500);
    r.laneUp(1);
    r.marked("CLEAR");
    r.is(!r.on(1, 1), "the step it marks");
    r.lane(1);
    r.press("HOME");
    r.press("CLEAR");
    r.is(r.hits(1), "it asks");
    r.press("CLEAR");
    r.is(!r.hits(1), "and empties");
    r.press("UNDO");
    r.at("back along what the page has");
    {
        const int g = r.tp.pat;
        r.press("FACE ON");
        r.press("FACE BACK");
        r.is(r.tp.pat == g, "the Ground before");
    }
    r.at("on along what the page has");
    {
        const int g = r.tp.pat;
        r.press("FACE ON");
        r.is(r.tp.pat == g + 1, "the next Ground");
        r.press("FACE BACK");
    }
    r.at("yes to what is marked");
    r.with("SHIFT", "OK");
    r.is(!r.sv.card[0].empty(), "saved");
    {
        r.press("SOUNDS");
        r.press("FACE ON");
        const uint32_t was = projectMark(*r.pj);
        r.press("OK");
        r.is(projectMark(*r.pj) != was, "the sound is taken");
        r.press("HOME");
    }
    r.at("C: the lane");
    r.press("COPY");
    r.is(has(toast(r), "LANE 1 COPIED"), "the lane");
    r.turned("STEPS");
    r.laneDown(1);
    r.wait(500);
    r.laneUp(1);
    r.marked("COPY");
    r.is(r.ui->clipboard().hasStep(), "the step it marks");
    r.press("HOME");
    r.with("SHIFT", "COPY");
    r.is(has(toast(r), "GROUND"), "the Ground: " + toast(r));
    r.at("P: onto the lane");
    {
        const int from = r.tp.pat;
        r.with("SHIFT", "PASTE");
        r.is(r.tp.pat != from, "the next empty Ground");
        r.press("UNDO");
        r.press("COPY");
        r.lane(2);
        r.press("PASTE");
        r.is(has(toast(r), "PASTED TO LANE 2"), "the lane: " + toast(r));
        r.lane(1);
        r.turned("STEPS");
        r.laneDown(1);
        r.wait(500);
        r.laneUp(1);
        r.marked("COPY");
        r.laneDown(4);
        r.wait(500);
        r.laneUp(4);
        r.marked("PASTE");
        r.is(r.on(1, 4) == r.on(1, 1), "the step it marks");
        r.press("HOME");
    }
    r.at("M on the left");
    r.press("MUTE");
    r.is(r.muted(1), "muted");
    r.press("MUTE");
    r.hold("MUTE");
    r.lane(2);
    r.lane(3);
    r.letGo("MUTE");
    r.is(r.muted(2) && r.muted(3), "those two");
    r.press("UNDO");
    r.press("UNDO");
    r.press("PLAY");
    r.bars(1);
    r.with("SHIFT", "MUTE");
    r.bars(1);
    r.wait(200);
    r.is(r.tp.breakOut == (1u << cap::kLanes) - 1, "all ten");
    r.press("MUTE");
    r.bars(1);
    r.press("STOP");
    r.at("F on the left");
    bandClimbs(r);
    r.press("PLAY");
    r.bars(1);
    {
        const int was = r.tp.energy;
        r.hold("SHIFT");
        r.hold("FILL");
        r.bars(1);
        r.is(r.tp.energy < was, "down");
        r.letGo("FILL");
        r.letGo("SHIFT");
    }
    r.press("STOP");
    r.at("S on the left");
    tempGoesHome(r);
    r.at("the ring with a line");
    r.hold("KNOBS");
    r.is(r.knob("SWING"), "behind TEMPO");
    r.letGo("KNOBS");
    r.wait(400);
    r.press("KNOBS");
    r.is(r.knob("SWING"), "tapped too");
    r.press("KNOBS");
    r.press("WORLD");
    r.turn("LANE IN", 1);
    r.wait(400);
    r.press("KNOBS");
    r.is(r.knob("PRESET"), "WORLD's choice");
    r.press("KNOBS");
    r.press("FX");
    r.hold("KNOBS");
    r.is(r.knob("EFFECT"), "FX's");
    r.letGo("KNOBS");
    r.press("HOME");
    r.at("F on the right");
    {
        const std::string was = name(r);
        r.press("PROJECTS");
        r.turn("ROW", -2);
        r.press("OK");
        r.wait(3000);
        r.is(name(r) != was, "another song");
        r.with("SHIFT", "PROJECTS");
        r.is(r.ui->onCables(), "the sockets");
        r.press("HOME");
    }
    r.at("tries sounds in the song");
    {
        r.press("SOUNDS");
        const uint32_t was = projectMark(*r.pj);
        r.press("FACE ON");
        r.press("OK");
        r.is(projectMark(*r.pj) != was, "kept");
        r.with("SHIFT", "SOUNDS");
        r.is(r.ui->browseKits(), "kits");
        r.press("HOME");
    }
    r.at("your cards");
    cardAndBack(r);
    r.with("SHIFT", "HAND");
    r.is(r.ui->onFinds(), "things to find");
    r.press("HOME");
    r.at("the world that plays this lane");
    worldHeld(r);
    r.at("which notes this lane plays");
    keysTurnTo(r, "NOTES", KeysAre::Notes);
    r.at("when this lane plays");
    keysTurnTo(r, "STEPS", KeysAre::Steps);
    r.at("what strikes the sound");
    r.press("EXCITE");
    r.is(r.ui->place() == Place::Excite, "EXCITE");
    r.press("HOME");
    r.at("what rings");
    r.press("BODY");
    r.is(r.ui->place() == Place::Body, "BODY");
    r.press("HOME");
    r.at("filter and grit");
    opens(r, "COLOUR", "FILTER");
    golden(r, "COLOUR");
    r.at("four movers");
    moverStarts(r);
    golden(r, "MOD");
    r.at("the lane's own effects");
    r.hold("FX");
    r.laneDown(3);
    r.is(r.ui->thrown(0) == 4, "lane 3 into the echo");
    r.laneUp(3);
    r.letGo("FX");
    golden(r, "FX");
    r.at("where this lane sits");
    opens(r, "MIX", "PAN");
    golden(r, "MIX");
    r.at("the ten lanes");
    {
        r.hold("HOME");
        r.lane(2);
        r.letGo("HOME");
        r.is(r.tp.pat == 1, "Ground 2");
        r.hold("HOME");
        r.lane(1);
        r.letGo("HOME");
        r.with("SHIFT", "HOME");
        r.is(r.ui->onSong(), "the song");
        r.press("HOME");
    }
    r.at("the key and the chords");
    keysTurnTo(r, "HARMONY", KeysAre::Chords);
    r.at("takes back the last change");
    {
        r.press("COLOUR");
        const int was = filterOf(r);
        r.turn("FILTER", 9);
        r.wait(1500);
        const int now = filterOf(r);
        r.press("UNDO");
        r.is(filterOf(r) == was, "back");
        r.with("SHIFT", "UNDO");
        r.is(filterOf(r) == now, "and again");
        r.press("HOME");
    }
    r.at("everybody");
    golden(r, "MIX");
}

void playStartKeys() {
    Reader r("the start page's keys");
    makeDemo(*r.pj);
    r.at("what you tap");
    recordsATap(r);
    r.at("into steps");
    printKeeps(r);
    r.at("hold, turn: reset");
    clearsAKnob(r);
    r.at("part before");
    {
        const int g = r.tp.pat;
        r.press("FACE ON");
        r.press("FACE BACK");
        r.is(r.tp.pat == g, "back");
    }
    r.at("yes");
    {
        r.press("SOUNDS");
        r.press("FACE ON");
        const uint32_t was = projectMark(*r.pj);
        r.press("OK");
        r.is(projectMark(*r.pj) != was, "taken");
        r.press("HOME");
    }
    r.at("next part");
    {
        const int g = r.tp.pat;
        r.press("FACE ON");
        r.is(r.tp.pat == g + 1, "on");
        r.press("FACE BACK");
    }
    r.at("hold, tap lanes");
    r.hold("MUTE");
    r.lane(2);
    r.lane(3);
    r.letGo("MUTE");
    r.is(r.muted(2) && r.muted(3), "those two");
    r.at("hold, let go");
    bandClimbs(r);
    r.at("hold: try it");
    tempGoesHome(r);
    r.at("hold: eight more");
    r.hold("KNOBS");
    r.is(r.knob("SWING") && r.knob("PAN") && !r.knob("TEMPO"), "eight more");
    r.letGo("KNOBS");
    r.at("hold: your cards");
    cardAndBack(r);
    r.at("hold, tap lanes");
    worldHeld(r);
    r.at("which notes");
    opens(r, "NOTES", "ARP");
    r.at("when it plays");
    opens(r, "STEPS", "HITS");
    r.at("what strikes it");
    r.press("EXCITE");
    r.is(r.ui->place() == Place::Excite, "EXCITE");
    r.at("what rings");
    r.press("BODY");
    r.is(r.ui->place() == Place::Body, "BODY");
    r.at("filter, grit");
    opens(r, "COLOUR", "FILTER");
    r.at("moving knobs");
    moverStarts(r);
    r.at("three a lane");
    r.press("FX");
    r.is(r.ui->faces() == 3, "three places");
    r.press("HOME");
    r.at("its place");
    opens(r, "MIX", "PAN");
    r.at("the ten lanes");
    r.press("MIX");
    r.press("HOME");
    r.is(r.home(), "HOME");
    r.at("key, chords");
    r.press("HARMONY");
    r.press("KNOBS");
    r.is(r.knob("KEY"), "the key");
    r.press("KNOBS");
    r.is(r.knob("CHORD") || r.knob("BASS"), "a chord's own");
    r.press("HOME");
    r.at("256 back");
    r.is(cap::kUndoGestures == 256, "that many");
    r.lane(1);
    r.press("MUTE");
    r.press("UNDO");
    r.is(!r.muted(1), "one of them");
    r.at("all ten lanes");
    golden(r, "MIX");
}

void playStartPage() {
    Reader r("the start page");
    makeDemo(*r.pj);
    r.at("To send a lane there");
    {
        r.lane(4);
        const LaneHead own = r.head();
        r.press("WORLD");
        r.turnTo("LANE IN", "NO WORLD", -1);
        r.turn("LANE IN", 1);
        r.wait(400);
        r.is(r.head().over && r.head().under == own.under, "in, its own rhythm underneath");
    }
    r.at("the four that every world shares");
    r.press("KNOBS");
    for (const char* k : {"CYCLE", "MISCHIEF", "QUANTIZE", "GRID"}) r.is(r.knob(k), std::string("the four: ") + k);
    r.press("KNOBS");
    r.press("HOME");
    r.at("Two keys with a curve");
    r.press("EXCITE");
    r.is(r.ui->place() == Place::Excite, "the first");
    r.press("BODY");
    r.is(r.ui->place() == Place::Body, "the second");
    r.at("Colour</h3>");
    opens(r, "COLOUR", "FILTER");
    r.at("Effects</h3>");
    r.press("FX");
    r.is(r.ui->faces() == 3, "three places");
    r.press("HOME");
    r.at("Its place in the mix");
    opens(r, "MIX", "PAN");
    r.at("The whole mix</h3>");
    golden(r, "MIX");
    r.at("the eight knobs are for everything");
    for (const char* k : {"MIX", "COLOUR", "FX"}) golden(r, k);
    r.at("A card changes one rule");
    cardAndBack(r);
    r.at("<b>Yours</b>");
    r.press("COLOUR");
    r.hold("TEMP");
    r.turn("FILTER", 30);
    r.press("HAND");
    r.press("OK");
    r.is(has(toast(r), "CARD MADE"), "a card: " + toast(r));
    r.letGo("TEMP");
    r.press("HOME");
    r.at("Hold Mix, Notes, Steps, Excite, Body or Colour");
    for (const char* k : {"MIX", "NOTES", "STEPS", "EXCITE", "BODY", "COLOUR"}) borrowed(r, k);
}

void playReadme() {
    Reader r("the README");
    r.at("**Wreck it**");
    tempGoesHome(r);
    r.at("**Keep an accident**");
    printKeeps(r);
}

void playTheSite() {
    readTheSite();
    playOnlineKeys();
    playStartKeys();
    playStartPage();
    playReadme();
}

}   // namespace
