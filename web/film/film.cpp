// Films the site's lessons and demos. A script says what someone does at the panel; this plays it on the instrument and
// films the screen with its sound, so every film is made again from its script when the instrument changes, and a
// script that no longer works stops here with its line. web/tools/film.py runs this, for all of them.
//
//   film <web/www/data> <script> <out.wav> <out.json>  > frames.rgb      960 x 540, rgb24, kFps a second
//   film <web/www/data> <script>                                          play it and film nothing: does the script
//                                                                         still work?
//   film <web/www/data> <script> --lesson  > lesson.json                  the same, and write what a visitor has to do
//                                          at each step (struct Lesson)
//
// One order a line, # starts a comment:
//   title WORDS        what the film is called
//   about WORDS        a lesson's line under its title, in the list on the panel's page
//   say WORDS          a new step of the lesson, and its words; {PLAY} in them is that key's picture. The hands wait
//                      while they are read.
//                      Before the next step the hands must have pressed every key it names, and its WORDS IN CAPITALS
//                      must have been on the screen
//                      [Words in square brackets] say where a key is: a page that lights the key leaves them out
//   roll / cut         film from here / stop filming (the setting up is not filmed)
//   starter NAME       open PROJECTS, go to the Starter of that name, load it: a Starter's row changes when the packs
//                      do, its name stays
//   sound NAME         on SOUNDS, turn SCROLL to the sound of that name: the shelf grows, a name stays
//   press KEY          keys by the names the panel map gives them: PLAY, WORLD, FACE ON; LANE 1 to LANE 10
//   hold KEY / let KEY
//   turn KNOB by N     N clicks of the knob the screen calls that now
//   turn KNOB to TEXT  until it says TEXT, up first and then down
//   on PAGE            stop unless this page is open (HOME, WORLD ...)
//   world NAME         stop unless this world plays the selected lane, or the lane rides it
//   song NAME          stop unless this is the song that plays
//   shows WORDS        stop unless the message on the screen has these words
//   knob KNOB at TEXT  stop unless that knob is here and says this
//   wait SECONDS       bars N: to the Nth bar line from here
// The events (out.json) are what a drawing of the panel needs to follow the picture: keys, clicks of a knob, the lane
// keys' lights and the two bars.
#include "web_api.cpp"

#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>

#include "app/KeyMap.h"
#include "app/Starters.h"
#include "app/modes/Views.h"

namespace {
constexpr int kFps = 30, kRenderFrames = 32;
// seconds: a key down, the pause after it, one click, going to a knob; reading a word
constexpr double kPressS = 0.14, kAfterPressS = 0.22, kClickS = 0.03, kReachS = 0.25, kReadWordS = 0.24;
constexpr int kMostClicks = 420;

std::string gLine;
int gLineNo = 0;
[[noreturn]] void wrong(const std::string& why) {
    fprintf(stderr, "line %d: %s\n    %s\n", gLineNo, why.c_str(), gLine.c_str());
    exit(1);
}

std::vector<uint8_t> slurp(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        fprintf(stderr, "no %s: run web/tools/make_data.py\n", path.c_str());
        exit(1);
    }
    return {std::istreambuf_iterator<char>(f), {}};
}

// each file of a pack (web/tools/make_data.py): u8 name length, name, u16 size, bytes
template <class Take>
void eachFile(const std::vector<uint8_t>& pack, Take take) {
    for (size_t o = 0; o < pack.size();) {
        const size_t len = pack[o++];
        const std::string name((const char*)&pack[o], len);
        o += len;
        const int size = pack[o] | pack[o + 1] << 8;
        o += 2;
        take(name, &pack[o], size);
        o += (size_t)size;
    }
}

std::string quoted(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + '"';
}

struct Film {
    FILE* frames = nullptr;   // null: nothing is filmed
    bool rolling = false;
    long shot = 0;   // frames so far
    uint64_t heard = 0;   // samples filmed so far
    std::vector<int16_t> sound;
    std::string title, steps, events;
    uint32_t lights = ~0u;
    int level = -1;

    double now() const { return heard / kSr; }
    void event(const std::string& what) {
        if (!rolling) return;
        char at[32];
        snprintf(at, sizeof at, "[%.3f,", now());
        events += (events.empty() ? "" : ",\n") + std::string(at) + what + "]";
    }
    void step(const std::string& words) {
        char at[32];
        snprintf(at, sizeof at, "[%.3f,", now());
        steps += (steps.empty() ? "" : ",\n") + std::string(at) + quoted(words) + "]";
    }
    void picture() {
        static std::vector<uint8_t> rgb((size_t)gfx::kWidth * gfx::kHeight * 3);
        static uint32_t drawn = ~0u;
        if (const uint32_t r = wb_revision(); r != drawn) {
            drawn = r;
            const uint32_t* shown = wb_frame();
            for (size_t i = 0; i < rgb.size(); ++i) rgb[i] = (uint8_t)(shown[i / 3] >> i % 3 * 8);
        }
        if (frames) fwrite(rgb.data(), 1, rgb.size(), frames);
        ++shot;
    }
    void lightsNow() {
        if (const uint32_t l = wb_layer_leds(); l != lights) {
            lights = l;
            event("\"l\"," + std::to_string(l));
        }
        // the left bar, as the board lights it: twelve segments from -44 dB to -1 dB, up at once and down slowly
        static float held = 0;
        const float p = std::max(wb_peak(0), wb_peak(1));
        wb_clear_peaks();
        held = p > held ? p : held * 0.85f;
        const float db = held > 0 ? 20 * log10f(held) : -99;
        const int n = db < -44 ? 0 : std::min(12, 1 + (int)((db + 44) / 43 * 11));
        if (n != level) {
            level = n;
            event("\"v\"," + std::to_string(n));
        }
    }
};
Film gFilm;

// A lesson to play along with (web/www/app-lesson.js): each step's words, what to do for it, and how many bars to
// listen before the next. A key or a lane stands under the number the page has for it: {"key":1}, {"lane":2},
// {"knob":5,"from":0.2,"to":0.65}. "hold": it is held. "on": it means this only on that page, given as the page's mode
// and the key that opens it.
struct Lesson {
    struct Step {
        std::string words, goals;
        int bars = 0;
    };
    bool on = false;   // --lesson
    std::vector<Step> steps;
    std::string about, song, setup;   // setup: what the hands do before `roll`, for the page to do by itself
    std::vector<std::string> named;   // the keys the step's words name: only those are waited for
    bool byChord = false;             // the page was opened by two keys, so no one key goes back to it
    std::string held;                 // a key held, and nothing used with it yet

    bool taken() const { return gFilm.rolling && !steps.empty(); }
    void ready(const std::string& what) {
        if (!gFilm.rolling) setup += (setup.empty() ? "[" : ",[") + what + "]";
    }
    void step(std::string words) {
        for (size_t a; (a = words.find('[')) != std::string::npos;) words.erase(a, words.find(']', a) - a + 1);
        steps.push_back({words, "", 0});
    }
    bool names(const std::string& key) const { return std::find(named.begin(), named.end(), key) != named.end(); }
    void goal(const std::string& what) {
        if (!taken()) return;
        Step& now = steps.back();
        const std::string g = "{" + what + "}";
        now.bars = 0;
        if (now.goals.find(g) == std::string::npos) now.goals += (now.goals.empty() ? "" : ",") + g;
    }
    void listen(int bars) {
        if (taken()) steps.back().bars += bars;
    }
    void write(const std::string& title) const {
        printf("{\"title\":%s,\"about\":%s,\"song\":%s,\"setup\":[%s],\"steps\":[", quoted(title).c_str(),
               quoted(about).c_str(), quoted(song).c_str(), setup.c_str());
        for (size_t i = 0; i < steps.size(); ++i)
            printf("%s\n{\"say\":%s,\"do\":[%s],\"bars\":%d}", i ? "," : "", quoted(steps[i].words).c_str(),
                   steps[i].goals.c_str(), steps[i].bars);
        printf("\n]}\n");
    }
};
Lesson gLesson;

std::string gData;
void fetch() {
    char name[40];
    static int ids[256];
    static std::set<int> asked;
    for (int i = 0, n = wb_missing_banks(ids); i < n; ++i) {
        snprintf(name, sizeof name, "/banks/%03d.bin", ids[i]);
        const auto d = slurp(gData + name);
        wb_bank_add(ids[i], d.data(), (int)d.size());
    }
    for (int i = 0, n = wb_missing_samples(ids, 256); i < n; ++i) {
        if (!asked.insert(ids[i]).second) continue;
        snprintf(name, sizeof name, "/samples/%03d.bin", wb_sample_file(ids[i]));
        const auto d = slurp(gData + name);
        wb_sample_add(ids[i], d.data(), (int)d.size());
    }
}

void block() {
    float l[kRenderFrames], r[kRenderFrames];
    fetch();
    wb_render(l, r, kRenderFrames);
    if (!gFilm.rolling) return;
    for (int i = 0; i < kRenderFrames; ++i)
        for (float x : {l[i], r[i]}) gFilm.sound.push_back((int16_t)lrintf(std::clamp(x, -1.0f, 1.0f) * 32767));
    gFilm.heard += kRenderFrames;
    if (gFilm.heard * kFps >= (uint64_t)(gFilm.shot * (long)kSr)) {
        gFilm.lightsNow();
        gFilm.picture();
    }
}
void run(double seconds) {
    for (long n = lrint(seconds * kSr / kRenderFrames); n > 0; --n) block();
}

// What a step's words promise: the keys they name, and the words in capitals, which are the screen's
struct Promise {
    std::set<std::string> keys, words, pressed;
    std::string seen;

    void look() {
        if (words.empty()) return;
        Cell c[8];
        W->ui->settle();
        W->ui->cells(c);
        for (const Cell& x : c) seen += std::string(" ") + x.label.c_str() + " " + x.value.c_str() + " ";
        if (const char* t = W->ui->toast()) seen += t;
        if (W->ui->waiting().ground) seen += " NEXT ";
    }
    void kept() {
        for (const std::string& k : keys)
            if (!pressed.count(k)) wrong("the step before this names {" + k + "}, and the hands never pressed it");
        for (const std::string& w : words)
            if (seen.find(w) == std::string::npos)
                wrong("the step before this says " + w + ", and the screen never did");
    }
    void hear(std::string say) {
        *this = {};
        for (size_t a; (a = say.find('{')) != std::string::npos;) {
            const size_t b = say.find('}', a);
            keys.insert(say.substr(a + 1, b - a - 1));
            say.replace(a, b - a + 1, " ");
        }
        static const std::regex capitals("[A-Z][A-Z0-9]+( [A-Z0-9]+)*");
        for (std::sregex_iterator m(say.begin(), say.end(), capitals), end; m != end; ++m) words.insert(m->str());
        look();
    }
};
Promise gPromise;

int laneOf(const std::string& key) {
    if (key.rfind("LANE ", 0) || !isdigit((unsigned char)key[5])) return -1;
    const int n = atoi(key.c_str() + 5);
    if (n < 1 || n > kLanes) wrong("lanes go from 1 to " + std::to_string(kLanes));
    return n - 1;
}
Key keyOf(const std::string& name) {
    for (int k = 0; k < (int)Key::Count; ++k) {
        const char* n = app::keymap::nameOf((Key)k);
        if (!n)
            if (const ViewRow* v = viewOfKey((Key)k)) n = v->name;
        if (n && name == n) return (Key)k;
    }
    wrong("no key is called " + name);
}
std::set<std::string> gHeld;
void key(const std::string& name, bool down) {
    if (down) gHeld.insert(name);
    else gHeld.erase(name);
    gPromise.pressed.insert(name);
    const int lane = laneOf(name);
    const int k = lane < 0 ? (int)keyOf(name) : 0;
    if (lane >= 0) wb_layer(lane, down);
    else wb_key(k, down);
    gFilm.event(std::string(lane >= 0 ? "\"p\"," : "\"k\",") + std::to_string(lane >= 0 ? lane : k) +
                (down ? ",1" : ",0"));
}

void cells(Cell (&c)[8]) {
    W->ui->settle();
    W->ui->cells(c);
}
int knobOf(const std::string& label) {
    Cell c[8];
    cells(c);
    for (int i = 0; i < 8; ++i)
        if (label == c[i].label.c_str()) return i;
    std::string have;
    for (const Cell& x : c) have += std::string(" ") + x.label.c_str() + ",";
    wrong("no knob here is called " + label + "; there are" + have);
}
std::string says(int knob) {
    Cell c[8];
    cells(c);
    return c[knob].value.c_str();
}
void click(int knob, int way) {
    W->ui->turn(knob, way);
    gFilm.event("\"n\"," + std::to_string(knob) + "," + std::to_string(way));
    run(kClickS);
    gPromise.look();
}
void turnTo(int knob, const std::string& want) {
    for (int way : {1, -1}) {
        int still = 0;
        for (int n = 0; n < kMostClicks; ++n) {
            const std::string was = says(knob);
            if (was == want) return;
            click(knob, way);
            still = says(knob) == was ? still + 1 : 0;
            if (still > 12) break;
        }
    }
    wrong("it never says " + want + "; now it says " + says(knob));
}

// for the lesson: the page a key or a knob belongs to, and the key that opens it
std::string pageNow() {
    const Place p = W->ui->place();
    const Key opens = p == Place::Count ? Key::File : viewOf(p).key;   // (the one list a lesson goes to: SOUNDS)
    return ",\"on\":[" + std::to_string((int)W->ui->mode()) +
           (gLesson.byChord ? "" : "," + std::to_string((int)opens)) + "]";
}
std::string numbered(const std::string& name) {
    const int lane = laneOf(name);
    return lane >= 0 ? "\"lane\":" + std::to_string(lane + 1) : "\"key\":" + std::to_string((int)keyOf(name));
}
// a key held for what comes next
std::string with(const std::string& name = "") {
    for (const std::string& h : gHeld) {
        if (h == name || laneOf(h) >= 0) continue;
        gLesson.held.clear();
        return ",\"with\":" + std::to_string((int)keyOf(h));
    }
    return "";
}
void teach(const std::string& name, const char* how = "") {
    if (!gLesson.taken() || !(gLesson.names(name) || laneOf(name) >= 0)) return;
    const bool here = name == "FACE ON" || name == "FACE BACK" || (laneOf(name) >= 0 && W->ui->mode() == Mode::Step);
    const std::string held = with(name);
    if (laneOf(name) < 0) gLesson.byChord = !held.empty();
    gLesson.goal(numbered(name) + how + held + (here && held.empty() ? pageNow() : ""));
}
void teachTurn(int knob, float from, bool choice, bool named = true) {
    if (!gLesson.on) return;
    const float to = W->ui->knobPlace(knob);
    // any turn will do: no place to watch, a mover took the turn, a sound to choose, or "turn anything"
    const bool any = from < 0.0f || from == to || W->ui->mode() == Mode::Browse || (choice && !named);
    char g[64];
    if (!gFilm.rolling) {
        if (to < 0.0f) wrong("a lesson's page can't set this knob");
        snprintf(g, sizeof g, "\"knob\",%d,%.5f", knob, to);
        gLesson.ready(g);
        return;
    }
    if (any) snprintf(g, sizeof g, "\"knob\":%d", knob);
    else if (choice) snprintf(g, sizeof g, "\"knob\":%d,\"at\":%.5f", knob, to);
    else snprintf(g, sizeof g, "\"knob\":%d,\"from\":%.3f,\"to\":%.3f", knob, from, to);
    gLesson.goal(g + with() + pageNow());
}

void press(const std::string& name) {
    teach(name);
    key(name, true);
    run(kPressS);
    key(name, false);
    run(kAfterPressS);
    const int lane = laneOf(name);
    gLesson.ready(lane >= 0 ? "\"lane\"," + std::to_string(lane) : "\"key\"," + std::to_string((int)keyOf(name)));
    if (name == "OK") gLesson.ready("\"song\"," + quoted(W->pj->name));
}
void starter(const std::string& name) {
    for (int i = 0; i < kStarterCount; ++i) {
        if (name != kStarters[i].name) continue;
        press("PROJECTS");
        const int row = knobOf("ROW");
        turnTo(row, "NEW " + std::to_string(i + 1));   // as PROJECTS says its row (ProjectMode)
        if (gFilm.rolling) gLesson.goal("\"knob\":" + std::to_string(row) + pageNow());
        else teachTurn(row, 0.0f, false);
        press("OK");
        return;
    }
    wrong("no Starter is called " + name);
}

void sound(const std::string& name) {
    const BrowseMode& shelf = W->ui->browse();
    int want = -1;
    shelf.eachSound([&](int row, const PresetRow& s) {
        if (name == presetName(s.id)) want = row;
    });
    if (want < 0) wrong("no sound on the shelf here is called " + name);
    for (const int knob = knobOf("SCROLL"); shelf.idx() != want;) click(knob, shelf.idx() < want ? 1 : -1);
}

void bars(int n) {
    const Transport& tp = W->tp;
    if (!tp.playing) wrong("nothing plays, so no bar comes");
    const int to = (tp.gstep / cap::kStepsPerBar + n) * cap::kStepsPerBar;
    while (tp.playing && tp.gstep < to) block();
}

void obey(const std::string& line) {
    std::istringstream in(line);
    std::string verb, rest;
    in >> verb;
    std::getline(in >> std::ws, rest);
    if (verb == "title") gFilm.title = rest;
    else if (verb == "about") gLesson.about = rest;
    else if (verb == "say") {
        gPromise.kept();
        if (!gLesson.held.empty()) gLesson.goal(numbered(gLesson.held));   // held on into the next step
        gLesson.held.clear();
        gLesson.named.clear();
        for (size_t a = rest.find('{'), b; a != std::string::npos; a = rest.find('{', b)) {
            b = rest.find('}', a);
            if (b == std::string::npos) wrong("a { with no }");
            gLesson.named.push_back(rest.substr(a + 1, b - a - 1));
            if (const std::string& name = gLesson.named.back(); laneOf(name) < 0) keyOf(name);
        }
        if (std::count(rest.begin(), rest.end(), '[') != std::count(rest.begin(), rest.end(), ']'))
            wrong("a [ with no ]");
        std::string light = rest;
        for (size_t a = light.find('{'); a != std::string::npos; a = light.find('{', a + 1)) {
            const size_t b = light.find('}', a);
            const std::string name = light.substr(a + 1, b - a - 1);
            const int lane = laneOf(name);
            light.replace(a + 1, b - a - 1,
                          lane >= 0 ? "lane " + std::to_string(lane + 1) : "key " + std::to_string((int)keyOf(name)));
        }
        gLesson.step(light);
        gPromise.hear(rest);
        rest.erase(std::remove_if(rest.begin(), rest.end(), [](char c) { return c == '[' || c == ']'; }), rest.end());
        gFilm.step(rest);
        run(kReadWordS * (1 + std::count(rest.begin(), rest.end(), ' ')));
    } else if (verb == "roll") {
        gFilm.rolling = true;
        gLesson.song = W->pj->name;
    } else if (verb == "cut") {
        gPromise.kept();
        gFilm.rolling = false;
    } else if (verb == "press") {
        press(rest);
    } else if (verb == "starter") starter(rest);
    else if (verb == "sound") sound(rest);
    else if (verb == "hold") {
        if (gLesson.on && !gFilm.rolling) wrong("a lesson's page holds no key before `roll`");
        if (gLesson.names(rest) || laneOf(rest) >= 0) gLesson.held = rest;
        key(rest, true);
        run(kPressS);
    } else if (verb == "let") {
        key(rest, false);
        if (gLesson.held == rest) {
            gLesson.held.clear();
            teach(rest, ",\"hold\":true");
        }
        run(kAfterPressS);
    } else if (verb == "wait") run(atof(rest.c_str()));
    else if (verb == "bars") {
        bars(atoi(rest.c_str()));
        gLesson.listen(atoi(rest.c_str()));
    } else if (verb == "on") {
        const Place p = W->ui->place();
        const std::string here = p == Place::Count ? "a list" : viewOf(p).name;
        if (here != rest) wrong("the page is " + here);
    } else if (verb == "song") {
        if (rest != W->pj->name) wrong(std::string("the song is ") + W->pj->name);
    } else if (verb == "shows") {
        const char* t = W->ui->toast();
        if (!t || !strstr(t, rest.c_str())) wrong(std::string("the screen says ") + (t ? t : "nothing"));
    } else if (verb == "knob") {
        const size_t at = rest.rfind(" at ");
        if (at == std::string::npos) wrong("knob KNOB at TEXT");
        if (const std::string v = says(knobOf(rest.substr(0, at))); v != rest.substr(at + 4)) wrong("it says " + v);
    } else if (verb == "world") {
        const Ground& ground = W->ui->pattern();
        const LaneHead& lane = ground.lanes[W->ui->sel()];
        // the one it is played by, or rides
        const int slot = heardFrom(lane) == SRC_WORLD ? lane.world : (int)rideOf(lane) - 1;
        const worlds::WorldDesc* d = slot >= 0 ? worlds::find(ground.worlds[slot].type) : nullptr;
        if (!d || rest != d->name)
            wrong(d ? std::string("the lane is played by ") + d->name : "no world plays this lane, and it rides none");
    } else if (verb == "turn") {
        const size_t by = rest.rfind(" by "), to = rest.rfind(" to ");
        if (by == std::string::npos && to == std::string::npos) wrong("turn KNOB by N, or turn KNOB to TEXT");
        const bool count = by != std::string::npos;
        const int knob = knobOf(rest.substr(0, count ? by : to));
        const std::string goal = rest.substr((count ? by : to) + 4);
        run(kReachS);
        const float from = W->ui->knobPlace(knob);
        if (!count) turnTo(knob, goal);
        else {
            const int n = atoi(goal.c_str());
            const std::string was = says(knob);
            for (int i = 0; i < abs(n); ++i) click(knob, n < 0 ? -1 : 1);
            // with MOD held a mover takes the turn, and the knob stays
            if (n && says(knob) == was && !gHeld.count("MOD")) wrong("the knob does nothing: it still says " + was);
        }
        teachTurn(knob, from, !count && isalpha((unsigned char)goal[0]), gPromise.words.count(rest.substr(0, count ? by : to)));
        run(kReachS);
    } else wrong("no order is called " + verb);
    gPromise.look();
}

void wav(const std::string& path) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path.c_str());
        exit(1);
    }
    const uint32_t bytes = (uint32_t)(gFilm.sound.size() * 2), rate = (uint32_t)kSr;
    auto u32 = [&](uint32_t v) { fwrite(&v, 4, 1, f); };
    auto u16 = [&](uint16_t v) { fwrite(&v, 2, 1, f); };
    fwrite("RIFF", 1, 4, f);
    u32(36 + bytes);
    fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);
    u16(2);
    u32(rate);
    u32(rate * 4);
    u16(4);
    u16(16);
    fwrite("data", 1, 4, f);
    u32(bytes);
    fwrite(gFilm.sound.data(), 2, gFilm.sound.size(), f);
    fclose(f);
}
}   // namespace

int main(int argc, char** argv) {
    const bool lesson = argc == 4 && !strcmp(argv[3], "--lesson");
    if (argc != 3 && argc != 5 && !lesson) {
        fprintf(stderr, "usage: film <data> <script> [<out.wav> <out.json> > frames.rgb | --lesson > lesson.json]\n");
        return 2;
    }
    gData = argv[1];
    gLesson.on = lesson;
    if (argc == 5) gFilm.frames = stdout;
    wb_init();
    // the card, in the order the page gives it (web/www/engine-worker.js): a kit names its samples
    auto index = slurp(gData + "/banks/index.bin");
    wb_banks_index(index.data(), (int)index.size());
    index = slurp(gData + "/samples/index.bin");
    wb_samples_index(index.data(), (int)index.size());
    eachFile(slurp(gData + "/prs.bin"),
             [](const std::string& name, const uint8_t* data, int size) { wb_preset_add(name.c_str(), data, size); });
    wb_presets_ready();
    eachFile(slurp(gData + "/kits.bin"), [](const std::string& name, const uint8_t* data, int size) {
        if (!(name == "ALTS.TXT" ? wb_kit_alts(data, size) : wb_kit_add(data, size))) {
            fprintf(stderr, "kits.bin: %s does not read\n", name.c_str());
            exit(1);
        }
    });
    run(0.5);

    std::ifstream script(argv[2]);
    if (!script) {
        fprintf(stderr, "no script %s\n", argv[2]);
        return 2;
    }
    while (std::getline(script, gLine)) {
        ++gLineNo;
        const std::string line = gLine.substr(0, gLine.find('#'));
        if (line.find_first_not_of(" \t\r") != std::string::npos)
            obey(line.substr(0, line.find_last_not_of(" \t\r") + 1));
    }
    if (argc == 5) {
        wav(argv[3]);
        std::ofstream out(argv[4]);
        out << "{\"title\":" << quoted(gFilm.title) << ",\"fps\":" << kFps << ",\"seconds\":" << gFilm.now()
            << ",\n\"steps\":[" << gFilm.steps << "],\n\"events\":[" << gFilm.events << "]}\n";
    }
    if (lesson) gLesson.write(gFilm.title);
    fprintf(stderr, "%s: %.1f s, %ld pictures\n", argv[2], gFilm.now(), gFilm.shot);
    return 0;
}
