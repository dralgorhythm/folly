// The paper theatre (gfx/scenes/Theatre.h) and the sound its ridges are (gfx/Spectrum.h, gfx/Heard.h): a note stands where its pitch is, as tall as it
// is loud; a hit rises at once and sinks without a jump; an echo is the same shape, later; and no ridge covers the curtain, the cats or the stage.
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
#include "gfx/scenes/Theatre.h"

namespace gfx {   // (the pages' scratch lives beside the first page that used it, which this test leaves out)
Waves gWaves;
Columns gColumns;
PictureVoice gPictureVoice;
}  // namespace gfx

using namespace gfx;

static int fails = 0;
#define CHECK(ok, ...) do { if (!(ok)) { printf("FAIL %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); ++fails; } } while (0)

static int16_t ring[spectrum::kSamples];
static void sine(float hz, float loud, int head = 0) {
    for (int i = 0; i < spectrum::kSamples; ++i) ring[(head + i) % spectrum::kSamples] = (int16_t)lrintf(32767.0f * loud * sinf(6.2831853f * hz * (float)i / spectrum::kRate));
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
            const float lean = std::min(19.2f, std::max(-3.2f, 3.2f * log2f(hz / 100.0f))), db = (float)out[top] * 0.5f + spectrum::kFloorDb, want = 20.0f * log10f(loud) + lean;
            CHECK(fabsf(db - want) < 4.0f, "%.0f Hz at %.2f is %.1f dB, not %.1f", (double)hz, (double)loud, (double)db, (double)want);
        }
    }
    memset(ring, 0, sizeof ring);
    spectrum::of(ring, 0, out);
    CHECK(*std::max_element(out, out + spectrum::kPitches) == 0, "silence is flat");
    for (int i = 0; i < spectrum::kSamples; ++i) ring[i] = i & 32 ? 32767 : -32768;   // as loud as it gets: nothing may wrap round
    spectrum::of(ring, 0, out);
    const float first = spectrum::kRate / 64.0f;
    const int top = (int)(std::max_element(out, out + spectrum::kPitches) - out);
    CHECK(fabsf(spectrum::pitchAt((float)top) / first - 1.0f) < 0.06f, "a full square stands at %.0f Hz", (double)spectrum::pitchAt((float)top));
}

static void testHeard() {
    uint8_t hit[spectrum::kPitches], none[spectrum::kPitches] = {};
    for (int i = 0; i < spectrum::kPitches; ++i) hit[i] = (uint8_t)(i > 40 && i < 60 ? 160 : 60);
    uint32_t now = 100000;
    { const Heard h(7, now, none); CHECK(h.opened() && h.rest(30) > -66.0f, "a lane not heard yet has a low range"); }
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
        if (n == 14) { h.past(400, past); CHECK(fabsf(past[25] - went[2]) < 8.0f && past[25] > past[5] + 20.0f, "the echo has the hit's shape (%.1f, was %.1f)", (double)past[25], (double)went[2]); }
        if (n == 39) { h.past(400, past); CHECK(past[25] < -75.0f, "and goes by (%.1f)", (double)past[25]); }
    }
    CHECK(most < 14.0f, "it sinks softly: %.1f dB in a picture at most", (double)most);
    { const Heard h(8, now, none); float past[Heard::kSpan]; h.past(400, past); CHECK(h.opened() && past[25] <= spectrum::kFloorDb, "another lane has no echo of the last one"); }
}

static std::vector<uint8_t> file;
static Backdrop still;
static uint8_t arena[kFrameArenaBytes];
static std::vector<uint16_t> picture(const Canvas& cv) {
    std::vector<uint16_t> px((size_t)kWidth * kHeight);
    for (int y = 0; y < kHeight; y += 20) cv.raster(px.data() + (size_t)y * kWidth, y, 20);
    return px;
}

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
    uint8_t tall[theatre::kAcross], low[theatre::kAcross];
    memset(tall, 255, sizeof tall);
    memset(low, 12, sizeof low);
    cv.begin(*bd);
    {
        theatre::Stage s(cv);
        s.front(low, {0x00ff00, 0x00ffff}, 0.0f, 54);
        s.ridge(tall, {0xff0000, 0xffff00});
        s.bank(low, 60, 1, 0, 0x0000ff);
    }
    CHECK(!cv.overflowed(), "it fits the list");
    const std::vector<uint16_t> full = picture(cv);
    uint16_t in_front = 0;
    const uint32_t theirs[] = {0x5a5a5a, 0x7a7a7a, 0x3a3a3a, theatre::kHem, 0xd69654, theatre::kDark};
    for (int i = 0; i < kBackdropColours; ++i) for (const uint32_t c : theirs) if (still.pal[i] == rgb565(c)) in_front |= (uint16_t)(1u << i);
    CHECK(__builtin_popcount(in_front) == 6, "the painter's colours are the scene's: %d of 6", __builtin_popcount(in_front));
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

int main() {
    testSpectrum();
    testHeard();
    testStage();
    if (fails) printf("%d failed\n", fails);
    else printf("the paper theatre: ok\n");
    return fails != 0;
}
