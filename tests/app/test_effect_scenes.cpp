// The effects' own places (gfx/scenes/EffectScenes.h): each knob moves its place at once, nothing jumps, and a place at
// rest stands still
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "../core/Check.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/EffectScenes.h"

namespace gfx {   // the pages' scratch lives beside the first page that used it, which this test leaves out
Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
}   // namespace gfx

using namespace gfx;

static uint8_t arena[kFrameArenaBytes];

struct Place {
    std::vector<uint8_t> file;
    Backdrop still;
    std::function<void(Canvas&, const Heard&, const Moves&)> draw;
    uint32_t now = 500000, key;
    Moves moves;
    size_t used = 0;
    bool alone = false;   // its scene keeps things of its own where Heard does
    bool hat = false;   // quiet and all of it high
    Place(const char* name, uint32_t k, std::function<void(Canvas&, const Heard&, const Moves&)> d)
        : draw(std::move(d)), key(k) {
        const std::string here = __FILE__;
        std::ifstream in(here.substr(0, here.rfind('/')) + "/../board/backdrops/" + name + ".nbd", std::ios::binary);
        file.assign(std::istreambuf_iterator<char>(in), {});
        CHECK(Backdrop::parse(file.data(), file.size(), still), "%s: the picture is there", name);
        moves.runMs = 1000;
        for (uint32_t& p : moves.past) p = 1u << 28;
    }
    // `tiles`: the last picture's signatures. Not `playing`: silence, and the clock of what moves by itself stands
    std::vector<uint16_t> next(bool playing, int pictures = 1, uint32_t* tiles = nullptr) {
        Canvas cv(arena, sizeof arena);
        for (int n = 0; n < pictures; ++n) {
            now += 33;
            uint8_t in[spectrum::kPitches];
            for (int i = 0; i < spectrum::kPitches; ++i)
                in[i] = hat ? (uint8_t)std::max(0, i - 80) : (uint8_t)(90.0f + 40.0f * sinf((float)i * 0.07f));
            const Waves waves = gWaves;
            const PictureVoice voice = gPictureVoice;
            const Heard heard(key, now, playing ? in : nullptr, nullptr, playing);
            if (alone) gWaves = waves, gPictureVoice = voice;
            cv.begin(still);
            draw(cv, heard, moves);
            CHECK(!cv.overflowed(), "it fits the list");
            used = std::max(used, cv.used());
            // as board/Lcd.cpp asks
            if (tiles && n == pictures - 1) cv.signatures(tiles, 32, 20, kWidth / 32, kHeight / 20);
        }
        std::vector<uint16_t> px((size_t)kWidth * kHeight);
        for (int y = 0; y < kHeight; y += 20) cv.raster(px.data() + (size_t)y * kWidth, y, 20);
        return px;
    }
};
// in art pixels; what moves goes by the screen's own, a third of one
static int differs(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    int n = 0;
    constexpr size_t kSeen = 148u * art::kPx * kWidth;   // over the page's line and capsules
    for (size_t i = 0; i < kSeen; ++i) n += a[i] != b[i];
    return (n + art::kPx * art::kPx - 1) / (art::kPx * art::kPx);
}

struct Knob {
    const char* name;
    float* v;
    float from, to;
    bool octaves = false;
};
static void turnAll(Place& p, std::initializer_list<Knob> knobs) {
    // pictures of a whole turn; art pixels, of 57,600
    constexpr int kTurn = 24, kLeast = 20, kGood = 150, kMost = 24000;
    for (const char* const sound : {"playing", "a hat", "stopped"}) {
        const bool playing = strcmp(sound, "stopped") != 0;
        p.hat = !strcmp(sound, "a hat");
        const std::vector<uint16_t> rests = p.next(playing, 300);
        CHECK(differs(rests, p.next(playing)) == 0, "%s: it moves by itself, %d art pixels", sound,
              differs(rests, p.next(playing)));
        for (const Knob& k : knobs) {
            const float was = *k.v;
            *k.v = k.from;
            std::vector<uint16_t> last = p.next(playing, 60);
            const std::vector<uint16_t> at = last;
            int still = 0, most = 0;
            for (int i = 1; i <= kTurn; ++i) {
                *k.v = k.octaves ? k.from * powf(k.to / k.from, (float)i / (float)kTurn)
                                 : k.from + (k.to - k.from) * (float)i / (float)kTurn;
                const std::vector<uint16_t> now = p.next(playing);
                const int moved = differs(last, now);
                still += moved < kLeast;
                if (getenv("SEE")) printf("%s %d: %d\n", k.name, i, moved);
                most = std::max(most, moved);
                last = now;
                if (i == kTurn / 4)
                    CHECK(differs(at, now) >= kGood, "%s, %s: a quarter turn moves %d art pixels", k.name, sound,
                          differs(at, now));
            }
            // a quiet hill is low and has fewer steps to change
            CHECK(still <= (playing && !p.hat ? 2 : 4), "%s, %s: %d of %d pictures of a turn stand still", k.name,
                  sound, still, kTurn);
            CHECK(most <= kMost, "%s, %s: %d art pixels in one picture", k.name, sound, most);
            *k.v = was;
            p.next(playing, 60);
        }
    }
}

int main() {
    {
        scenes::Crush c;
        c.coarse = 0.6f;
        c.held = 4.0f;
        const Place cast("television_cast", 0, nullptr);
        Place p("television", 1, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::television(cv, &cast.still, 0xe06e3c, h, c, m);
        });
        turnAll(p,
                {{"BITS", &c.coarse, 0.0f, 1.0f},
                 {"RATE", &c.held, 1.0f, 64.0f, true},
                 {"DRIVE", &c.drive, 0.0f, 1.0f},
                 {"TONE", &c.corner, 20000.0f, 700.0f, true},
                 {"WET", &c.wet, 0.0f, 1.0f},
                 {"CRUSH-CUT", &c.lowCut, 20.0f, 1200.0f, true}});
        constexpr int kTw = 32, kTh = 20, kTx = kWidth / kTw, kTy = kHeight / kTh;
        uint32_t was[kTx * kTy], is[kTx * kTy];
        std::vector<uint16_t> before = p.next(true, 60, was);
        int sent = 0, missed = 0;
        for (int n = 0; n < 30; ++n) {
            p.moves.runMs += 33;
            const std::vector<uint16_t> after = p.next(true, 1, is);
            for (int t = 0; t < kTx * kTy; ++t) {
                bool moved = false;
                for (int y = 0; y < kTh; ++y) {
                    const size_t at = (size_t)(t / kTx * kTh + y) * kWidth + (size_t)(t % kTx * kTw);
                    moved |= memcmp(&before[at], &after[at], kTw * sizeof(uint16_t)) != 0;
                }
                sent += was[t] != is[t];
                missed += moved && was[t] == is[t];
            }
            before = after;
            memcpy(was, is, sizeof was);
        }
        CHECK(!missed, "CRUSH: %d tiles changed and were not sent", missed);
        CHECK(sent > 30 && sent < 30 * 120, "CRUSH: %d tiles in 30 pictures", sent);
        CHECK(p.used < 34u * 1024u, "CRUSH leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Amp a;
        a.drive = a.presence = 0.5f;
        const Place cast("forge_cast", 0, nullptr);
        Place p("forge", 2, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::forge(cv, &p.still, &cast.still, 0xd85c70, h, a, m);
        });
        turnAll(p,
                {{"DRIVE", &a.drive, 0.0f, 1.0f},
                 {"BASS", &a.tone[0], -12.0f, 12.0f},
                 {"MID", &a.tone[1], -12.0f, 12.0f},
                 {"TREBLE", &a.tone[2], -12.0f, 12.0f},
                 {"PRESENCE", &a.presence, 0.0f, 1.0f},
                 {"CAB", &a.cab, 0.0f, 1.0f},
                 {"LEVEL", &a.levelDb, -12.0f, 12.0f},
                 {"WET", &a.wet, 0.0f, 1.0f}});
        CHECK(p.used < 24u * 1024u, "AMP leaves the page's own things %zu B of the list", sizeof arena - p.used);
        const std::vector<uint16_t> up = p.next(true, 60);
        p.moves.past[0] = 0;
        const std::vector<uint16_t> down = p.next(true);
        CHECK(differs(up, down) > 1000, "a hit moves %d art pixels", differs(up, down));
    }
    {
        scenes::Comp c;
        c.threshDb = -20.0f;
        c.ratio = 4.0f;
        c.levelDb = -12.0f;
        c.takenDb = 6.0f;
        const Place cast("ciderpress_cast", 0, nullptr);
        Place p("ciderpress", 3, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::ciderPress(cv, &cast.still, c, m, h.dtMs(), h.opened());
        });
        turnAll(p,
                {{"THRESH", &c.threshDb, 0.0f, -40.0f},
                 {"RATIO", &c.ratio, 1.0f, 20.0f, true},
                 {"ATTACK", &c.attackMs, 0.1f, 100.0f, true},
                 {"RELEASE", &c.releaseMs, 10.0f, 1000.0f, true},
                 {"LOW CUT", &c.lowCutHz, 20.0f, 300.0f, true},
                 {"MAKE-UP", &c.makeupDb, 0.0f, 24.0f},
                 {"MIX", &c.mix, 1.0f, 0.0f}});
        c.levelDb = -40.0f;
        c.takenDb = 0.0f;
        const std::vector<uint16_t> low = p.next(true, 60);
        c.levelDb = -4.0f;
        c.takenDb = 12.0f;
        const int moved = differs(low, p.next(true));
        CHECK(moved > 1000, "a hit moves %d art pixels", moved);
    }
    {
        float lane[cap::kLanes];
        uint32_t colours[cap::kLanes];
        for (int l = 0; l < cap::kLanes; ++l) lane[l] = 0.1f * (float)l, colours[l] = 0xe06e3c + (uint32_t)l * 0x0c1408;
        scenes::Pump u;
        u.lane = lane;
        u.colours = colours;
        u.shown = 7;
        u.pushDb = -20.0f;
        const Place cast("sunfield_cast", 0, nullptr);
        Place p("sunfield", 4, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::sunField(cv, &cast.still, u, m, h.dtMs(), h.opened());
        });
        turnAll(p,
                {{"LENGTH", &u.lengthMs, 20.0f, 1000.0f, true},
                 {"FOLLOW", &u.follow, 0.0f, 1.0f},
                 {"LANE", &lane[7], 0.0f, 1.0f}});
        CHECK(p.used < 34u * 1024u, "PUMP leaves the page's own things %zu B of the list", sizeof arena - p.used);
        const std::vector<uint16_t> up = p.next(true, 60);
        u.dip = 1.0f;
        const int hit = differs(up, p.next(true, 3));
        CHECK(hit > 2000, "a hit moves %d art pixels", hit);
        u.dip = 0.0f;
        p.next(true, 60);
        u.by = 3;   // the sun is another lane, its flower goes and the old one's comes
        const int first = differs(up, p.next(true)), later = differs(up, p.next(true, 60));
        CHECK(first > 150 && later > 1000, "PUSHED BY moves %d art pixels, then %d", first, later);
    }
    {
        theatre::Player lanes[cap::kLanes];
        for (int l = 0; l < cap::kLanes; ++l) lanes[l].c = 0xe06e3c + (uint32_t)l * 0x0c1408;
        scenes::Eq e;
        e.lanes = lanes;
        e.shown = 7;
        uint32_t at = 900000;
        Place p("fountains", 5, [&](Canvas& cv, const Heard& h, const Moves& m) {
            float db[cap::kLanes];
            uint8_t sp[spectrum::kPitches];
            for (int i = 0; i < spectrum::kPitches; ++i) sp[i] = (uint8_t)(80.0f + 30.0f * cosf((float)i * 0.05f));
            for (float& d : db) d = h.loud() ? -20.0f : -90.0f;
            Ensemble ten(at += 33, db, h.loud());
            for (int l = 0; l < cap::kLanes; ++l) ten.take(l, sp);
            scenes::fountains(cv, h, ten, e, m);
        });
        turnAll(p,
                {{"EQ-LOW", &e.lane[0], -15.0f, 15.0f},
                 {"EQ-MID", &e.lane[1], -15.0f, 15.0f},
                 {"EQ-HIGH", &e.lane[2], -15.0f, 15.0f},
                 {"ALL-LOW", &e.all[0], -15.0f, 15.0f},
                 {"ALL-MID", &e.all[1], -15.0f, 15.0f},
                 {"ALL-HIGH", &e.all[2], -15.0f, 15.0f}});
        CHECK(p.used < 34u * 1024u, "EQ leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Phaser f;
        const Place cast("lavender_cast", 0, nullptr);
        Place p("lavender", 6, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::lavender(cv, p.still, &cast.still, h, f, m);
        });
        for (const float place : {0.5f, 0.8f}) {
            f.place = place;
            turnAll(p,
                    {{"RATE", &f.rateHz, 0.05f, 6.0f, true},
                     {"DEPTH", &f.depth, 0.0f, 1.0f},
                     {"CENTRE", &f.centreHz, 200.0f, 4000.0f, true},
                     {"PH-FEEDBACK", &f.feedback, 0.0f, 1.0f},
                     {"PH-WIDTH", &f.width, 0.0f, 1.0f},
                     {"PH-TONE", &f.corner, 20000.0f, 700.0f, true},
                     {"PH-WET", &f.wet, 0.0f, 1.0f}});
        }
        CHECK(p.used < 34u * 1024u, "PHASER leaves the page's own things %zu B of the list", sizeof arena - p.used);
        const std::vector<uint16_t> low = p.next(true, 60);
        f.place = 0.3f;
        const int moved = differs(low, p.next(true, 3));
        CHECK(moved > 2000, "the sweep moves %d art pixels", moved);
    }
    {
        scenes::Stutter t;
        const Place cast("orchard_cast", 0, nullptr);
        uint32_t at = 700000;
        bool goes = false;
        Place p("orchard", 7, [&](Canvas& cv, const Heard&, const Moves&) {
            t.playing = goes;
            if (goes) t.beat = fmodf(t.beat + 33.0f * t.bpm / 60000.0f, 16.0f);
            const float in = fmodf(t.beat, t.every) - (t.every - t.length);
            t.share = goes && in > 0.0f ? in / t.length : 0.0f;
            t.peakDb = goes ? -8.0f - 20.0f * fmodf(4.0f * t.beat, 1.0f) : -90.0f;
            scenes::orchard(cv, &cast.still, 7, 0x68c8a8, at += 33, t);
        });
        p.alone = true;
        for (int i = 0; i < 2; ++i) {
            float speed = 0.0f;
            const auto draw = p.draw;
            p.draw = [&](Canvas& cv, const Heard& h, const Moves& m) {
                t.speed = (int)(speed + 0.5f);
                draw(cv, h, m);
            };
            const std::vector<uint16_t> rests = p.next(false, 60);
            CHECK(differs(rests, p.next(false)) == 0, "the record stands still while nothing plays");
            const auto turned = [&](const char* name, auto& v, auto to) {
                const auto was = v;
                t.turning = true;
                const std::vector<uint16_t> before = p.next(false, 30);
                v = to;
                const std::vector<uint16_t> first = p.next(false);
                CHECK(differs(before, first) > 20, "%s moves %d art pixels in the next picture", name,
                      differs(before, first));
                const int moved = differs(before, p.next(false, 20));
                CHECK(moved >= 150, "%s moves %d art pixels", name, moved);
                if (getenv("SEE")) printf("%s: %d, at last %d\n", name, differs(before, first), moved);
                v = was;
                t.turning = false;
                p.next(false, 60);
            };
            turned("SIZE", t.size, 0.125f);
            turned("SIZE to a 64th", t.size, 0.0625f);
            turned("EVERY", t.every, 2.0f);
            turned("LENGTH", t.length, 2.0f);
            turned("SPEED", speed, 1.0f);
            turned("FADE", t.fade, 0.25f);
            turned("STUTTER-TONE", t.corner, 7000.0f);
            turned("STUTTER-WET", t.wet, 0.75f);
            p.draw = draw;
            goes = true;
            p.next(true, 4 * 73);
            goes = false;
        }
        CHECK(p.used < 24u * 1024u, "STUTTER leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Sill t;
        const Place cast("sill_cast", 0, nullptr);
        Place p("sill", 8, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::windowSill(cv, &cast.still, 0x68c8a8, h.opened(), h.dtMs(), t, m);
        });
        const auto turned = [&](const char* name, auto& v, auto to) {
            const auto was = v;
            const std::vector<uint16_t> before = p.next(false, 40);
            CHECK(differs(before, p.next(false)) == 0, "the window stands still while nothing plays");
            v = to;
            const std::vector<uint16_t> first = p.next(false);
            CHECK(differs(before, first) > 20, "%s moves %d art pixels in the next picture", name,
                  differs(before, first));
            const int moved = differs(before, p.next(false, 20));
            CHECK(moved >= 150, "%s moves %d art pixels", name, moved);
            if (getenv("SEE")) printf("%s: %d, at last %d\n", name, differs(before, first), moved);
            v = was;
        };
        for (const float sings : {0.0f, 0.7f}) {
            for (float& l : t.level) l = sings;
            turned("NOTE", t.note, 0.5f);
            turned("CHORD", t.up[2], 14);
            turned("RING", t.ring, 0.75f);
            turned("RESONATOR-TONE", t.tone, 0.55f);
            turned("WIDTH", t.width, 0.75f);
            turned("RESONATOR-LOW CUT", t.lowCut, 0.25f);
            turned("RESONATOR-WET", t.wet, 0.25f);
            turned("PIPES", t.pipes, true);
        }
        const std::vector<uint16_t> four = p.next(true, 30);
        t.level[1] = 0.0f;
        CHECK(differs(four, p.next(true, 30)) > 300, "a note that ends takes its light with it");
        CHECK(p.used < 24u * 1024u, "RESONATOR leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::BadLine b;
        const Place cast("wharf_cast", 0, nullptr);
        Place p("wharf", 9,
                [&](Canvas& cv, const Heard& h, const Moves& m) { scenes::wharf(cv, &cast.still, 0xd8a83c, h, b, m); });
        b.stuck[4] = 1.0f;
        turnAll(p,
                {{"LOSS", &b.loss, 0.0f, 1.0f},
                 {"REPEAT", &b.repeat, 0.0f, 1.0f},
                 {"PIECE", &b.piece, 0.0f, 1.0f},
                 {"TOGETHER", &b.together, 0.0f, 1.0f},
                 {"SWIRL", &b.swirl, 0.0f, 1.0f},
                 {"BAD LINE-TONE", &b.tone, 0.0f, 1.0f},
                 {"BAD LINE-WET", &b.wet, 0.0f, 1.0f}});
        const std::vector<uint16_t> whole = p.next(true, 30);
        b.through[2] = 0.0f;
        const std::vector<uint16_t> first = p.next(true);
        CHECK(differs(whole, first) > 300, "a lost piece moves %d art pixels in the next picture",
              differs(whole, first));
        CHECK(differs(whole, p.next(true, 20)) > 1500, "a lost piece is behind its squall");
        for (float& t : b.through) t = 1.0f;
        const std::vector<uint16_t> dealt = p.next(false, 60);
        b.luck = 1.0f;
        b.through[7] = 0.0f;
        CHECK(differs(dealt, p.next(false, 3)) > 150, "LUCK's gust sets off");
        const std::vector<uint16_t> after = p.next(false, 60);
        CHECK(differs(after, p.next(false)) == 0 && differs(dealt, after) > 1000,
              "... and is over, with other houses gone: %d art pixels", differs(dealt, after));
        for (float& t : b.through) t = 0.0f;
        b.loss = b.swirl = b.piece = 1.0f;
        p.next(true, 30);
        CHECK(p.used < 34u * 1024u, "BAD LINE leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Ice c;
        c.echo = 0.5f;
        const Place cast("iceship_cast", 0, nullptr);
        Place p("iceship", 10, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::iceShip(cv, &cast.still, 0xd85c70, h.opened(), h.dtMs(), c, m);
        });
        turnAll(p,
                {{"DISTANCE", &c.far, 0.0f, 1.0f},
                 {"BEND", &c.bend, 0.0f, 1.0f},
                 {"ECHO", &c.echo, 0.0f, 1.0f},
                 {"SHORE", &c.shore, 0.0f, 1.0f},
                 {"ICE-WIDTH", &c.width, 0.0f, 1.0f},
                 {"KEEP LOW", &c.keepLow, 0.0f, 1.0f},
                 {"ICE-WET", &c.wet, 0.0f, 1.0f}});
        CHECK(p.used < 24u * 1024u, "ICE leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Crease c;
        c.now = 0.8f;
        Place p("foldcliff", 11, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::foldCliff(cv, 0xd85c70, h.opened(), h.dtMs(), c, m);
        });
        turnAll(p,
                {{"FOLD", &c.folds, 1.0f, 8.0f},
                 {"LEAN", &c.lean, -1.0f, 1.0f},
                 {"EDGE", &c.edge, 0.0f, 1.0f},
                 {"CREASE-KEEP LOW", &c.keepLow, 0.0f, 1.0f},
                 {"CREASE-TONE", &c.tone, 1.0f, 0.0f},
                 {"CREASE-WET", &c.wet, 0.0f, 1.0f},
                 {"HALF", &c.half, 0.0f, 1.0f},
                 {"how folded it is", &c.now, 0.0f, 1.0f}});
        CHECK(p.used < 8u * 1024u, "CREASE leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Lamp c;
        c.sweep = 0.12f;
        const Place smithy("forge_cast", 0, nullptr);
        Place p("lamproom", 12, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::lampRoom(cv, &smithy.still, h.opened(), h.dtMs(), c, m);
        });
        turnAll(p,
                {{"WEIGHT", &c.weight, 0.0f, 1.0f},
                 {"LAMP-BEND", &c.bend, 0.0f, 1.0f},
                 {"DEPTH", &c.depth, 0.0f, 1.0f},
                 {"LAMP-WIDTH", &c.width, 0.0f, 1.0f},
                 {"LAMP-DRIVE", &c.drive, 0.0f, 1.0f},
                 {"LOW TURN", &c.low, 0.0f, 1.0f},
                 {"LAMP-WET", &c.wet, 0.0f, 1.0f},
                 {"the lens", &c.sweep, 0.0f, 0.98f}});
        // the sound's sweep stands while the lane sleeps, then is where it would have been
        c.speed = 1.2f;
        c.sweep = 0.0f;
        float went = 0.0f;
        p.next(true, 30);
        std::vector<uint16_t> was = p.next(true);
        for (int n = 0; n < 240; ++n) {
            went += 0.0396f;
            if (n % 40 < 24) c.sweep = went - floorf(went);
            const std::vector<uint16_t> now = p.next(true);
            CHECK(differs(was, now) > 100, "the lens stands in picture %d", n);
            was = now;
        }
        CHECK(p.used < 8u * 1024u, "LAMP leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        scenes::Singer c;
        c.loud = 0.8f;
        c.voices = 1.0f;
        const Place singers("chapel_cast", 0, nullptr);
        Place p("chapel", 13, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::chapel(cv, &singers.still, h.opened(), h.dtMs(), c, m);
        });
        turnAll(p,
                {{"a voice's note", &c.high[1], 0.0f, 1.0f},
                 {"VOWEL", &c.vowel, 0.0f, 0.8f},
                 {"OPEN", &c.open, 0.0f, 1.0f},
                 {"BREATH", &c.breath, 0.0f, 1.0f},
                 {"SINGER-WET", &c.wet, 0.0f, 1.0f},
                 {"VOICES", &c.voices, 0.0f, 1.0f}});
        c.voices = 0.0f;
        turnAll(p, {{"VOWEL, Fern alone", &c.vowel, 0.0f, 0.8f}, {"OPEN, Fern alone", &c.open, 0.0f, 1.0f}});
        CHECK(p.used < 8u * 1024u, "SINGER leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    {
        using Set = scenes::Shortwave;
        Set c;
        for (int k = 0; k < Set::kValves; ++k) c.loud[k] = 0.2f + 0.02f * (float)(k * 5 % Set::kValves);
        const Place listener("wireless_cast", 0, nullptr);
        Place p("wireless", 14, [&](Canvas& cv, const Heard& h, const Moves& m) {
            scenes::wireless(cv, &listener.still, 0xe0a040, h.opened(), h.dtMs(), c, m);
        });
        turnAll(p,
                {{"STATIC", &c.rain, 0.0f, 1.0f},
                 {"AFTERGLOW", &c.ember, 0.0f, 1.0f},
                 {"SHORTWAVE-WET", &c.wet, 0.0f, 1.0f}});
        for (const bool playing : {true, false}) {
            // each click of a knob with few settings, one at a time; the valves are lit, then dark
            for (const bool lit : {true, false}) {
                const Set was = c;
                for (float& l : c.loud) l = lit ? l : 0.0f;
                for (c.in = 3; c.in < Set::kValves; ++c.in) {
                    const std::vector<uint16_t> before = p.next(playing, 60);
                    ++c.in;
                    const int moved = differs(before, p.next(playing, 60));
                    --c.in;
                    CHECK(moved >= 60, "VALVES %d to %d moves %d art pixels", c.in, c.in + 1, moved);
                }
                for (c.mouth = -2.0f; c.mouth < 2.0f; c.mouth += 1.0f) {
                    const std::vector<uint16_t> before = p.next(playing, 60);
                    c.mouth += 1.0f;
                    const int moved = differs(before, p.next(playing, 60));
                    c.mouth -= 1.0f;
                    CHECK(moved >= 150, "VOICE %.0f, a click moves %d art pixels", (double)c.mouth, moved);
                }
                c = was;
            }
        }
        const std::vector<uint16_t> songs = p.next(true, 60);
        c.own = true;
        CHECK(differs(songs, p.next(true, 60)) >= 100, "CHORD: the pointers take the lane's colour");
        // a word, then nothing: every valve goes dark, though the effect sleeps with a little left in it
        const std::vector<uint16_t> sung = p.next(true, 60);
        for (float& l : c.loud) l = 0.001f;
        const std::vector<uint16_t> over = p.next(true, 6), later = p.next(true, 900);
        CHECK(differs(sung, over) > 3000 && differs(over, later) == 0, "the valves go out: %d, then %d",
              differs(sung, over), differs(over, later));
        CHECK(p.used < 14u * 1024u, "SHORTWAVE leaves the page's own things %zu B of the list", sizeof arena - p.used);
    }
    // a place that stood still while uncovered glides to the sound of now
    for (const bool arrives : {true, false}) {
        uint8_t low[spectrum::kPitches], high[spectrum::kPitches];
        for (int i = 0; i < spectrum::kPitches; ++i) low[i] = 60, high[i] = 120;
        uint32_t at = 5000;
        const uint32_t key = 90 + arrives;
        for (int n = 0; n < 60; ++n) Heard(key, at += 33, low, nullptr, true);
        const float was = Heard(key, at += 33, low, nullptr, true).now(40), to = was + 30.0f;
        const float first = Heard(key, at += 200, high, nullptr, true, arrives).now(40);
        if (arrives)
            CHECK(first > was + 5.0f && first < was + 15.0f,
                  "the first picture after goes part of the way: %.1f of 30 dB", first - was);
        else CHECK(first > to - 3.0f, "a hit is there at once: %.1f of 30 dB", first - was);
    }
    if (fails) printf("%d failed\n", fails);
    else printf("the effects' places: ok\n");
    return fails != 0;
}
