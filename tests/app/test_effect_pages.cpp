// BAD LINE, ICE, CHORUS's COMB, LAMP, SINGER, CREASE, SHORTWAVE and VOICE TUNE: every knob moves the page's picture,
// playing and standing still. An argument names a folder for the pictures.
#include "../core/Check.h"
#include "ScreenStates.h"

using namespace app;
namespace {

using Shot = std::vector<uint16_t>;
Shot shot(Rig& r, int at = 29) {
    static uint8_t arena[gfx::kFrameArenaBytes];
    Shot px((size_t)gfx::kWidth * gfx::kHeight);
    for (int i = 0; i <= at; ++i) {   // a second, so what glides is there
        r.sv.now += 33;
        r.ui->tick();
        gfx::Canvas cv(arena, sizeof(arena));
        r.ui->settle();
        gfx::drawScreen(cv, *r.ui);
        CHECK(!cv.overflowed(), "the page fits its list");
        if (i == at)
            for (int y = 0; y < gfx::kHeight; y += 20) cv.raster(&px[(size_t)y * gfx::kWidth], y, 20);
    }
    return px;
}
int differ(const Shot& a, const Shot& b) {   // art pixels of the scene, between the page's line and its capsules
    int n = 0;
    for (int y = 96; y < 444; ++y)
        for (int x = 0; x < gfx::kWidth; ++x) n += a[(size_t)y * gfx::kWidth + x] != b[(size_t)y * gfx::kWidth + x];
    return n / 9;
}
// `knob`: the one just turned, a click short of there
Shot page(core::UnitId effect, int value, int to, bool playing, float level = 0.0f, int model = 0, int knob = -1) {
    Rig r;
    r.holds(0, 0, effect);
    r.pj->sounds[0].slots.rec[0].v[fx::lane::MODEL] = (int16_t)model;
    constexpr int kHarmony = 5, kEachSide = 3;   // LEVEL and WIDTH are the other voices'
    if (effect == core::unit::LaneVoiceTune) r.pj->sounds[0].slots.rec[0].v[kHarmony] = kEachSide;
    if (value >= 0) r.pj->sounds[0].slots.rec[0].v[value] = (int16_t)to;
    r.sv.levelNow = level;
    r.key(Key::ModK);
    r.tp.playing = playing;
    r.sv.laneNow[0] = playing ? 0.5f : 0.0f;
    if (knob >= 0) r.key(Key::Spare), r.ui->turn(knob, to > fx::lane::find(effect)->params[value].lo ? -1 : 1);
    return shot(r, knob >= 0 ? 19 : 29);
}
void write(const std::string& path, const Shot& px) {
    std::ofstream f(path, std::ios::binary);
    f << "P6\n" << gfx::kWidth << " " << gfx::kHeight << "\n255\n";
    for (const uint16_t p : px) {
        f.put((char)((p >> 11) * 255 / 31));
        f.put((char)((p >> 5 & 63) * 255 / 63));
        f.put((char)((p & 31) * 255 / 31));
    }
}
}   // namespace

int main(int argc, char** argv) {
    constexpr int kSeen = 100;
    constexpr int kComb = 2, kFeedback = 5;   // CHORUS's
    for (const core::UnitId id : {
             core::unit::LaneBadLine,
             core::unit::LaneIce,
             core::unit::LaneChorus,
             core::unit::LaneLamp,
             core::unit::LaneSinger,
             core::unit::LaneCrease,
             core::unit::LaneShortwave,
             core::unit::LaneVoiceTune,
         }) {
        const int model = id == core::unit::LaneChorus ? kComb : 0;
        // their scenes go by the sound's own levels
        const bool own = id == core::unit::LaneLamp || id == core::unit::LaneSinger || id == core::unit::LaneCrease;
        const auto levelAt = [&](bool playing) { return own && playing ? 0.3f : 0.0f; };
        const fx::lane::EffectDesc* const d = fx::lane::find(id);
        CHECK(d, "effect %d is in this build", (int)id);
        if (!d) return 1;
        for (const bool playing : {false, true}) {
            for (int k = 0; k < cap::kPageKnobs; ++k) {
                const int at = d->pages[model][k];
                if (at == fx::lane::kNoValue) continue;
                const std::string knob = d->params[at].name;
                // the sound itself says what these do
                if (own && playing &&
                    (knob == "TIME" || knob == "UNFOLD" || knob == "VOWEL" || knob == "SAY" || knob == "HOLD"))
                    continue;
                const int moved = differ(page(id, at, d->params[at].lo, playing, levelAt(playing), model, k),
                                         page(id, at, d->params[at].hi, playing, levelAt(playing), model, k));
                CHECK(moved > kSeen, "%s %s, %s: from end to end %d art pixels", d->name, d->params[at].name,
                      playing ? "playing" : "standing still", moved);
            }
            if (argc > 1)
                write(std::string(argv[1]) + "/" + d->name + (playing ? "_playing.ppm" : "_still.ppm"),
                      page(id, -1, 0, playing, levelAt(playing), model));
        }
    }
    CHECK(differ(page(core::unit::LaneBadLine, -1, 0, true, 0.0f), page(core::unit::LaneBadLine, -1, 0, true, 1.0f)) >
              kSeen,
          "BAD LINE's houses go by what the sound says");
    for (const int fb : {-800, 800}) {
        const Shot comb = page(core::unit::LaneChorus, kFeedback, fb, true, 0.0f, kComb);
        CHECK(differ(comb, page(core::unit::LaneChorus, kFeedback, -fb, true, 0.0f, kComb)) > kSeen,
              "COMB hollow has every other blade alone");
        CHECK(differ(comb, page(core::unit::LaneChorus, kFeedback, fb, true)) > kSeen, "COMB is not CHORUS's shoals");
        if (argc > 1) write(std::string(argv[1]) + (fb < 0 ? "/COMB_hollow.ppm" : "/COMB_bright.ppm"), comb);
    }
    return done();
}
