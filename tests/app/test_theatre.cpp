// The paper theatre (gfx/scenes/Theatre.h) and the sound its ridges are (gfx/Spectrum.h, gfx/Heard.h).
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "gfx/Heard.h"
#include "gfx/WaveScratch.h"
#include "gfx/scenes/TheatrePlay.h"

namespace gfx {   // their own file is left out of this test
Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
}   // namespace gfx

using namespace gfx;

static int fails = 0;
#define CHECK(ok, ...) \
    do { \
        if (!(ok)) { \
            printf("FAIL %d: ", __LINE__); \
            printf(__VA_ARGS__); \
            printf("\n"); \
            ++fails; \
        } \
    } while (0)

static int16_t ring[spectrum::kSamples];
static void sine(float hz, float loud, int head = 0) {
    for (int i = 0; i < spectrum::kSamples; ++i)
        ring[(head + i) % spectrum::kSamples] =
            (int16_t)lrintf(32767.0f * loud * sinf(6.2831853f * hz * (float)i / spectrum::kRate));
}

static void testSpectrum() {
    uint8_t out[spectrum::kPitches];
    for (const float hz : {41.2f, 55.0f, 110.0f, 440.0f, 1000.0f, 3000.0f, 9000.0f}) {
        for (const float loud : {1.0f, 0.1f, 0.01f}) {
            const int head = (int)hz % 2048;
            sine(hz, loud, head);
            spectrum::of(ring, head, out);
            const int top = (int)(std::max_element(out, out + spectrum::kPitches) - out);
            const float at = spectrum::pitchAt((float)top), cents = 1200.0f * log2f(at / hz);
            CHECK(fabsf(cents) < (hz < 100.0f ? 250.0f : 90.0f), "%.0f Hz stands at %.0f Hz", (double)hz, (double)at);
            const float lean = std::min(19.2f, std::max(-3.2f, 3.2f * log2f(hz / 100.0f))),
                        db = (float)out[top] * 0.5f + spectrum::kFloorDb, want = 20.0f * log10f(loud) + lean;
            CHECK(fabsf(db - want) < 4.0f, "%.0f Hz at %.2f is %.1f dB, not %.1f", (double)hz, (double)loud, (double)db,
                  (double)want);
        }
    }
    memset(ring, 0, sizeof ring);
    spectrum::of(ring, 0, out);
    CHECK(*std::max_element(out, out + spectrum::kPitches) == 0, "silence is flat");
    // as loud as it gets: nothing may wrap round
    for (int i = 0; i < spectrum::kSamples; ++i) ring[i] = i & 32 ? 32767 : -32768;
    spectrum::of(ring, 0, out);
    const float first = spectrum::kRate / 64.0f;
    const int top = (int)(std::max_element(out, out + spectrum::kPitches) - out);
    CHECK(fabsf(spectrum::pitchAt((float)top) / first - 1.0f) < 0.06f, "a full square stands at %.0f Hz",
          (double)spectrum::pitchAt((float)top));
}

static void testHeard() {
    uint8_t hit[spectrum::kPitches], none[spectrum::kPitches] = {};
    for (int i = 0; i < spectrum::kPitches; ++i) hit[i] = (uint8_t)(i > 40 && i < 60 ? 160 : 60);
    uint32_t now = 100000;
    {
        const Heard h(7, now, none);
        CHECK(h.opened() && h.rest(30) > -66.0f, "a lane not heard yet has a low range");
    }
    float before = 0.0f, most = 0.0f;
    std::vector<float> went;
    for (int n = 0; n < 40; ++n) {
        now += 33;
        const Heard h(7, now, n < 2 ? hit : none);
        CHECK(!h.opened(), "the same lane goes on");
        const float at = h.now(50);
        if (n == 0) CHECK(at > -40.0f, "a hit is up in the next picture (%.1f dB)", (double)at);
        if (n > 2) most = std::max(most, before - at);
        before = at;
        went.push_back(at);
        float past[Heard::kSpan];
        if (n == 14) {
            h.past(400, past);
            CHECK(fabsf(past[25] - went[2]) < 8.0f && past[25] > past[5] + 20.0f,
                  "the echo has the hit's shape (%.1f, was %.1f)", (double)past[25], (double)went[2]);
        }
        if (n == 39) {
            h.past(400, past);
            CHECK(past[25] < -75.0f, "and goes by (%.1f)", (double)past[25]);
        }
    }
    CHECK(most < 14.0f, "it sinks softly: %.1f dB in a picture at most", (double)most);
    {   // one pitch in a lane whose others are at the floor
        uint8_t one[spectrum::kPitches] = {};
        for (int i = 60; i < 70; ++i) one[i] = 170;
        const float floor[Heard::kSpan] = {-90, -90, -90, -90, -90, -90, -90, -90, -90, -90};
        for (int n = 0; n < 30; ++n) {
            const Heard h(9, now += 33, one, floor);
            CHECK(h.rest(4) <= -89.0f, "a pitch without sound rests at %.0f dB", (double)h.rest(4));
        }
    }
    {
        const Heard h(8, now, none);
        float past[Heard::kSpan];
        h.past(400, past);
        CHECK(h.opened() && past[25] <= spectrum::kFloorDb, "another lane has no echo of the last one");
    }
}

static std::vector<uint8_t> file;
static Backdrop still;
static uint8_t arena[kFrameArenaBytes];
static std::vector<uint16_t> picture(const Canvas& cv) {
    std::vector<uint16_t> px((size_t)kWidth * kHeight);
    for (int y = 0; y < kHeight; y += 20) cv.raster(px.data() + (size_t)y * kWidth, y, 20);
    return px;
}

// The banks of mist in a picture, by their colours, in art pixels.
struct Mist {
    // the least between two banks, the longest level edge, whether a highest bank's end is not round
    int land = 1000, straight = 0, square = 0, banks = 0;
    explicit Mist(const std::vector<uint16_t>& px) {
        const auto at = [&](int x, int y) { return px[(size_t)(y * 3 + 1) * kWidth + (size_t)x * 3 + 1]; };
        int left = theatre::kAcross, thick[theatre::kAcross] = {};
        for (int n = 1; n <= 3; ++n) {
            const uint16_t mine = rgb565(theatre::mist(n));
            int was = -1, level = 0, wide = 0;
            for (int x = 14; x < theatre::kAcross - 14; ++x) {   // between the curtain's halves
                int top = -1, last = -1;
                for (int y = 40; y < theatre::kBase; ++y)
                    if (at(x, y) == mine) {
                        if (top < 0) top = y;
                        last = y;
                    }
                wide += top >= 0;
                level = top >= 0 && top == was ? level + 1 : 0;
                straight = std::max(straight, level + 1);
                was = top;
                if (n == 3 && top >= 0) left = std::min(left, x), thick[x] = last - top + 1;
                if (last < 0) continue;
                for (int m = 1; m < n; ++m) {
                    const uint16_t theirs = rgb565(theatre::mist(m));
                    for (int y = last + 1; y < theatre::kBase; ++y)
                        if (at(x, y) == theirs) {
                            land = std::min(land, y - last - 1);
                            break;
                        }
                }
            }
            banks += wide > 40;
        }
        if (banks < 3) return;
        int full = 0;
        for (int x = left; x < std::min(left + 44, theatre::kAcross); ++x) full = std::max(full, thick[x]);
        square = left <= 14 || thick[left] * 2 > full + 1;
    }
};

static void testStage() {
    const std::string here = __FILE__;
    std::ifstream in(here.substr(0, here.rfind('/')) + "/../board/backdrops/theatre.nbd", std::ios::binary);
    file.assign(std::istreambuf_iterator<char>(in), {});
    CHECK(Backdrop::parse(file.data(), file.size(), still), "the picture is there");
    const Backdrop* bd = theatre::inColour(&still, 0x8db45a);
    CHECK(bd && bd->hash != still.hash && bd == theatre::inColour(&still, 0x8db45a), "a curtain in the lane's colour");
    const uint32_t green = bd ? bd->hash : 0;
    CHECK(theatre::inColour(&still, 0xd9773f)->hash != green, "another lane, another curtain");
    Canvas cv(arena, sizeof arena);
    cv.begin(*bd);
    const std::vector<uint16_t> empty = picture(cv);
    theatre::High tall[theatre::kAcross], low[theatre::kAcross];
    std::fill_n(tall, theatre::kAcross, 765);
    std::fill_n(low, theatre::kAcross, 66);   // its foot lies in shade, in a darker tone
    uint8_t torn[theatre::kAcross];
    memset(torn, 22, sizeof torn);
    cv.begin(*bd);
    {
        theatre::Stage s(cv);
        s.front(low, {0x00ff00, 0x00ffff}, 0.0f);
        s.keep(1);
        s.ridge(tall, {0xff0000, 0xffff00});
        s.bank(torn, 60, 1, 0x0000ff);
    }
    CHECK(!cv.overflowed(), "it fits the list");
    const std::vector<uint16_t> full = picture(cv);
    uint16_t in_front = 0;
    const uint32_t theirs[] = {0x5a5a5a, 0x7a7a7a, 0x3a3a3a, theatre::kHem, 0xd69654, theatre::kDark};
    for (int i = 0; i < kBackdropColours; ++i)
        for (const uint32_t c : theirs)
            if (still.pal[i] == rgb565(c)) in_front |= (uint16_t)(1u << i);
    CHECK(__builtin_popcount(in_front) == 6, "the painter's colours are the scene's: %d of 6",
          __builtin_popcount(in_front));
    int covered = 0, open = 0, green_ = 0;
    for (int y = theatre::kBase - theatre::kTallest; y < kHeight / 3; ++y)
        for (int x = 0; x < theatre::kAcross; ++x) {
            const size_t at = (size_t)(y * 3) * kWidth + (size_t)x * 3;
            const bool front = in_front >> (still.px[y * 160 + x / 2] >> (x & 1) * 4 & 15) & 1;
            if (front && full[at] != empty[at]) ++covered;
            if (!front && full[at] == empty[at]) ++open;
            green_ += full[at] == rgb565(0x00ff00);
        }
    CHECK(covered == 0, "%d art pixels of curtain, cats or stage are covered", covered);
    CHECK(open < 60, "%d art pixels of sky show through a full stage", open);
    CHECK(green_ > 2500, "the front ridge stands before the one behind");
}

// ---- ten lanes at once

static constexpr int kTen = cap::kLanes;
struct Show {
    Canvas cv{arena, sizeof arena};
    theatre::Player lanes[kTen];
    theatre::Whole w;
    uint32_t now = 500000;
    int covered = 0;
    Show() {
        for (int l = 0; l < kTen; ++l)
            lanes[l].c = 0x202020u * (uint32_t)(l % 6 + 1) + 0x1000u * (uint32_t)l, lanes[l].pump = l ? 0.5f : 0.0f;
        w.lanes = lanes;
        w.picked = 4;
        w.play.pumps = lanes[0].c;
        w.play.moves.runMs = 1000;
        w.play.pump = 0.5f;
        w.lengthMs = 300.0f;
        w.play.back[0] = {theatre::Back::Echo, 0.0f, 250.0f, 0.5f};
        w.play.back[1] = {theatre::Back::Room, 0.0f, 2000.0f, 0.0f};
    }
    size_t fullest = 0;
    std::vector<uint16_t> next(bool playing = true, int pictures = 1) {
        for (int n = 0; n < pictures; ++n) {
            now += 33;
            float db[kTen];
            for (int l = 0; l < kTen; ++l) db[l] = playing && l != 9 ? -14.0f : -90.0f;   // lane 10 says nothing
            Ensemble ten(now, db, playing);
            uint8_t in[spectrum::kPitches];
            const auto sound = [&](int l) {
                for (int i = 0; i < spectrum::kPitches; ++i) {
                    // heard after its EQ
                    const float hz = spectrum::pitchAt((float)i),
                                eq = l != w.picked ? 0.0f
                        : hz < 200.0f              ? w.play.tone[0]
                        : hz > 2500.0f             ? w.play.tone[2]
                                                   : 0.0f;
                    // a little noise at every pitch
                    in[i] = (uint8_t)(std::max(76, 140 - 3 * abs(i - 12 - 15 * l)) + (int)(2.0f * eq));
                }
            };
            for (int k = 0; k < 2 && playing; ++k)
                if (const int l = ten.due(w.picked); l >= 0) {
                    sound(l);
                    ten.take(l, in);
                }
            float was[Heard::kSpan];
            theatre::openWith(ten, w.picked, was);
            if (playing) sound(w.picked), ten.take(w.picked, in);
            const Heard heard(0x7e000000u + (uint32_t)w.picked, now, playing ? in : nullptr, was, playing);
            cv.begin(*theatre::inColour(&still, w.all ? theatre::kGold : lanes[w.picked].c));
            const std::vector<uint16_t> bare = picture(cv);
            cv.begin(*theatre::inColour(&still, w.all ? theatre::kGold : lanes[w.picked].c));
            theatre::playAll(cv, heard, ten, w);
            fullest = std::max(fullest, cv.used());
            CHECK(!cv.overflowed(), "it fits the list");
            if (n + 1 < pictures) continue;
            std::vector<uint16_t> px = picture(cv);
            for (int y = 40; y < theatre::kBase; ++y)
                for (int x = 0; x < 6; ++x)
                    covered +=
                        px[(size_t)(y * 3) * kWidth + (size_t)x * 3] != bare[(size_t)(y * 3) * kWidth + (size_t)x * 3];
            return px;
        }
        return {};
    }
};
static int differs(const std::vector<uint16_t>& a, const std::vector<uint16_t>& b) {
    int n = 0;
    for (int y = 1; y < kHeight; y += 3)
        for (int x = 1; x < kWidth; x += 3) n += a[(size_t)y * kWidth + (size_t)x] != b[(size_t)y * kWidth + (size_t)x];
    return n;
}

static void testAll() {
    Show s;
    s.next(true, 40);
    for (const bool all : {false, true}) {
        struct Knob {
            const char* name;
            bool all;
            float* v;
            float by;
        };
        const Knob knobs[] = {{"LEVEL", false, &s.lanes[4].gain, -9.0f},
                              {"PAN", false, &s.lanes[4].pan, 0.5f},
                              {"LOW", false, &s.w.play.tone[0], 6.0f},
                              {"HIGH", false, &s.w.play.tone[2], 6.0f},
                              {"COMP", false, &s.w.play.comp, 0.25f},
                              {"DELAY", false, &s.w.play.back[0].amount, 0.25f},
                              {"REVERB", false, &s.w.play.back[1].amount, 0.25f},
                              {"FILTER down", true, &s.w.filter, -0.25f},
                              {"FILTER up", true, &s.w.filter, 0.25f},
                              {"REPEAT up", true, &s.w.repeat, 0.25f},
                              {"REPEAT down", true, &s.w.repeat, -0.25f},
                              {"TAPE stops", true, &s.w.tape, -0.25f},
                              {"TAPE wobbles", true, &s.w.tape, 0.25f},
                              {"WIDTH", true, &s.w.width, -0.5f},
                              {"LOW", true, &s.w.tone[0], 6.0f},
                              {"HIGH", true, &s.w.tone[2], 6.0f},
                              {"COMP", true, &s.w.comp, 0.25f},
                              {"LENGTH", true, &s.w.lengthMs, 100.0f},
                              {"INTO REVERB", true, &s.w.into, 0.25f},
                              {"MAIN", true, &s.w.main, -0.25f}};
        s.w.all = all;
        for (const bool playing : {true, false}) {
            std::vector<uint16_t> before = s.next(playing, 30);
            for (const Knob& k : knobs) {
                if (k.all != all) continue;
                const float was = *k.v;
                *k.v += k.by;
                const std::vector<uint16_t> at = s.next(playing), end = s.next(playing, 20);
                // LENGTH's sun is down again by then
                const int first = differs(before, at), then = k.v == &s.w.lengthMs ? 150 : differs(before, end);
                CHECK(first >= 40, "%s%s, %s: %d art pixels in the next picture", all ? "everything: " : "", k.name,
                      playing ? "playing" : "stopped", first);
                CHECK(then >= 150, "%s%s, %s: a quarter turn moves %d art pixels", all ? "everything: " : "", k.name,
                      playing ? "playing" : "stopped", then);
                *k.v = was;
                before = s.next(playing, 40);
            }
        }
        s.next(true, 30);
    }
    s.next(true, 40);
    for (const bool all : {false, true}) {
        struct Knob {
            const char* name;
            bool all;
            float* v;
        };
        const Knob knobs[] = {{"DELAY", false, &s.w.play.back[0].amount},
                              {"REVERB", false, &s.w.play.back[1].amount},
                              {"PUMP", false, &s.w.play.pump},
                              {"INTO REVERB", true, &s.w.into},
                              {"MAIN", true, &s.w.main},
                              {"COMP", true, &s.w.comp}};
        s.w.all = all;
        for (const Knob& k : knobs) {
            if (k.all != all) continue;
            const float was = *k.v;
            *k.v = 0.0f;
            s.w.duck = k.v == &s.w.play.pump ? 1.0f : 0.0f;
            s.lanes[s.w.picked].gain = k.v == &s.w.play.back[1].amount ? -12.0f : 0.0f;   // a quiet lane's reverb
            std::vector<uint16_t> last = s.next(false, 60), quarter = last;
            int same = 0, least = 1 << 30;
            for (int i = 1; i <= 100; ++i) {
                *k.v = 0.01f * (float)i;
                if (k.v == &s.w.play.pump) s.lanes[s.w.picked].pump = *k.v;
                const std::vector<uint16_t> now = s.next(false, 6);
                same += differs(last, now) == 0;
                last = now;
                if (i % 25 == 0) least = std::min(least, differs(quarter, now)), quarter = now;
            }
            if (getenv("SEE")) printf("%s: %d clicks unseen, a quarter at least %d\n", k.name, same, least);
            CHECK(same <= 10 && least >= 150, "%s%s: %d of 100 clicks change nothing, a quarter of it %d art pixels",
                  all ? "everything: " : "", k.name, same, least);
            *k.v = was;
            s.w.duck = s.lanes[s.w.picked].gain = 0.0f;
        }
    }
    s.lanes[s.w.picked].pump = 0.5f;
    // REVERB's mist
    for (const bool all : {false, true}) {
        s.w.all = all;
        float& v = all ? s.w.into : s.w.play.back[1].amount;
        const float was = v;
        int land = 1000, straight = 0, square = 0, seen = 0;
        for (int i = 1; i <= 20; ++i) {
            v = 0.05f * (float)i;
            for (const bool playing : {false, true}) {
                const Mist m(s.next(playing, playing ? 7 : 40));
                land = std::min(land, m.land), straight = std::max(straight, m.straight), square += m.square,
                seen += m.banks == 3;
            }
        }
        if (getenv("SEE"))
            printf("mist: land %d, straight %d, square %d, all three seen %d\n", land, straight, square, seen);
        CHECK(
            seen >= 16 && land >= 6 && straight <= 40 && square == 0,
            "%sREVERB: %d rows of land between two banks, an edge straight for %d, %d square ends, three banks in %d pictures",
            all ? "everything: INTO " : "", land, straight, square, seen);
        v = was;
    }
    {
        s.w.picked = 6;
        const std::vector<uint16_t> once = s.next();
        s.now -= 33;
        CHECK(differs(once, s.next()) == 0, "drawn again, %d art pixels are others", differs(once, s.next()));
        s.w.picked = 4;
    }
    if (getenv("SEE")) printf("the fullest list: %d bytes\n", (int)s.fullest);
    CHECK(s.fullest < sizeof arena - 6 * 1024, "its list takes %d bytes: the page round it needs 6 KB", (int)s.fullest);
    CHECK(s.covered == 0, "the curtain hangs before it all: %d art pixels are covered", s.covered);
    // Nine dots + MIX changes everything in one picture, and only one
    s.w.all = false;
    const std::vector<uint16_t> lane = s.next(true, 30);
    s.w.all = true;
    const std::vector<uint16_t> gold = s.next(), later = s.next();
    CHECK(differs(lane, gold) > 5000 && differs(gold, later) < 600, "SHIFT: %d art pixels, then %d",
          differs(lane, gold), differs(gold, later));
    float loud[kTen], none[kTen];
    for (int l = 0; l < kTen; ++l) loud[l] = -14.0f, none[l] = -90.0f;
    const auto high = [&](const Ensemble& e) {
        float most = -200.0f;
        for (int i = 0; i < Ensemble::kSpan; ++i) most = std::max(most, e.at(3, i));
        return most;
    };
    for (int n = 0; n < 60; ++n) Ensemble(s.now += 33, loud, true);
    const float up = high(Ensemble(s.now += 33, loud, true));
    for (int n = 0; n < 300; ++n) Ensemble(s.now += 33, none, false);
    CHECK(high(Ensemble(s.now += 33, none, false)) > up - 12.0f, "stopped, the ranges stand");
    for (int n = 0; n < 300; ++n) Ensemble(s.now += 33, none, true);
    CHECK(high(Ensemble(s.now += 33, none, true)) < -66.0f, "a lane that is silent for ten seconds is gone");
}

int main() {
    testSpectrum();
    testHeard();
    testStage();
    testAll();
    if (fails) printf("%d failed\n", fails);
    else printf("the paper theatre: ok\n");
    return fails != 0;
}
