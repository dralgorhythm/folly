#include "app/KnobTravel.h"
#include "engines/Prism.h"
#include "gfx/HitFace.h"
#include "gfx/PrismFace.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {

// SOUND: the page's picture (the mockup's drawViz)

static double waveAt(int w, double ph, int amt, int shp) {
    double d = 0.5 + (amt / 127.0) * (shp / 127.0 - 0.5);
    d = d < 0.0001 ? 0.0001 : d > 0.9999 ? 0.9999 : d;
    const double wp = w == 0 ? (ph < d ? 0.5 * ph / d : 0.5 + 0.5 * (ph - d) / (1 - d)) : ph;
    if (w == 0) return sinf(2 * M_PI * wp);
    if (w == 1) return 1 - 4 * fabs(ph - 0.5);
    if (w == 2) return 2 * ph - 1;
    return ph < 0.5 ? 1 : -1;
}

// The sample with its loop's START and END, or (`sl`) with the slices it is cut into, the selected one lit when they are being edited.
// (SAMPLE and FILTER are a scene: gfx/scenes/Beach.cpp.)
static void drawSample(Canvas& cv, const Ui& ui, uint32_t acc, const int16_t* pg, const SliceMap* sl = nullptr) {
    const SampleLib& lib = ui.samples();
    if (!lib.count) return;
    const SampleItem& smp = lib.items[clampi(pg[0], 0, lib.count - 1)];
    if (!smp.data || !smp.length) { footer(cv, (Text().add(smp.name).add("   (not loaded)")).c_str()); return; }
    const int W = kWidth, H = kMainH, x0 = 30, w = W - 60, mid = H / 2 + 8;
    const double amp = 125;
    double s0 = pg[1] / 127.0, s1 = (pg[2] / 127.0 > s0 + 0.004 ? pg[2] / 127.0 : s0 + 0.004);
    const int selSlice = sl ? clampi(ui.sliceSel(), 0, sl->count - 1) : 0;
    if (sl) {   // the whole sample, or the one slice
        s0 = 0.0;
        s1 = 1.0;
        if (ui.sliceEdit() && sl->frames) {
            s0 = (double)sl->s[selSlice].start / sl->frames;
            s1 = selSlice + 1 < sl->count ? (double)sl->s[selSlice + 1].start / sl->frames : 1.0;
        }
    }
    uint32_t loopS = 0, loopE = 0;
    double loopX = 0, loopLap = 0;
    const bool haveLoop = !sl && pg[3] == 2 && ui.shownLoop(loopS, loopE, loopX, loopLap, ui.shownValue(PG_LOOP, LP_XFADE), pg[0]) && loopE > loopS && smp.length;
    if (haveLoop) { s0 = (double)loopS / smp.length; s1 = (double)loopE / smp.length; }
    const bool loop = !sl && pg[3] == 2, rev = !sl && pg[6] == 1;
    const int T = kMainTop;
    constexpr int kMarkY = 34, kMarkH = 290;   // the lines over the wave: from under the label to over the footer
    if (loop) cv.fill(jr(x0 + s0 * w), T + kMarkY, jr((s1 - s0) * w), kMarkH, acc, 0x22);
    const uint32_t n = smp.length;
    int16_t *const lo16 = gColumns.a, *const hi16 = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    for (int x = 0; x < w; ++x) {
        const uint32_t a = (uint32_t)((double)x / w * n), b0 = (uint32_t)((double)(x + 1) / w * n), b = b0 > a + 1 ? b0 : a + 1;
        const uint32_t stride = (b - a) / 12 > 1 ? (b - a) / 12 : 1;
        double lo = 0, hi = 0;
        for (uint32_t i = a; i < b && i < n; i += stride) {
            const double v = smp.data[i] / 32767.0;
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
        const double f = (double)x / w;
        const int hh = (int)((hi - lo) * amp);
        lo16[x] = (int16_t)(T + jr(mid - hi * amp));
        hi16[x] = (int16_t)(lo16[x] + (hh > 1 ? hh : 1));
        pick[x] = f >= s0 && f <= s1 ? 0 : 1;   // dim outside the playing region
    }
    cv.columns(x0, lo16, hi16, pick, w, acc, 0x6a6058);
    if (sl && sl->frames) {
        for (int k = 0; k < sl->count; ++k) {
            const int x = jr(x0 + (double)sl->s[k].start / sl->frames * w);
            const bool on = ui.sliceEdit() && k == selSlice;
            cv.fill(x, T + kMarkY, on ? 2 : 1, kMarkH, sl->s[k].flags & SLICE_MUTED ? 0x5a5044 : 0xe2a44c, on ? 255 : 170);
            Str<8> n;
            n.num(k + 1);
            const int next = k + 1 < sl->count ? jr(x0 + (double)sl->s[k + 1].start / sl->frames * w) : x0 + w;
            if (on || (sl->count <= 16 && x + 3 + Canvas::measure(F::kDisplay600_16, n.c_str()) + 3 <= next)) {   // (a slice too thin for its number has none)
                cv.text(F::kDisplay600_16, x + 3, T + kMarkY - 3, n.c_str(), on ? kWhite : kDim);
            }
        }
        Text t;
        t.add(smp.name).add("   ").num(sl->count).add(" SLICES");
        const int beats = kSliceBeats[clampi(ui.shownValue(PG_SLC, SLC_BEATS), 0, kSliceBeatChoices - 1)];
        const float secs = lib.seconds(clampi(pg[0], 0, lib.count - 1));
        if (secs > 0) t.add("   ").num(beats).add(beats == 1 ? " BEAT = " : " BEATS = ").fixed(beats * 60.0 / secs, 1).add(" BPM");
        footer(cv, t.c_str());
        return;
    }
    if (haveLoop && loopX > 0) {   // where the end melts into the start
        const int fw = jr(loopX / smp.length * w);
        cv.fill(jr(x0 + s1 * w) - fw, T + kMarkY, fw, kMarkH, 0x7fb8c8, 0x38);
        cv.fill(jr(x0 + s0 * w), T + kMarkY, fw, kMarkH, 0x7fb8c8, 0x38);
    }
    // START is named at the top of its line and END at the foot of its own, so they stay apart however close the lines are
    constexpr int kNameH = 24;
    const auto mark = [&](double at, int y, const char* name, int nameY) {
        const int x = jr(x0 + at * w);
        cv.fill(x - 1, y, 2, kMarkH - kNameH, 0xd8805e);
        const bool left = x + 8 + Canvas::measure(F::kDisplay600_16, name) > W - 16;
        cv.text(F::kDisplay600_16, left ? x - 8 : x + 8, nameY, name, kCellText, left ? Align::Right : Align::Left);
    };
    mark(s0, T + kMarkY, "START", T + kMarkY - 4);
    mark(s1, T + kMarkY + kNameH, "END", T + kMarkY + kMarkH - 17);
    Text t;
    static const char* const kModes[] = {"ONE-SHOT", "GATED", "LOOP"};
    t.add(smp.name).add("   ").fixed(lib.seconds(clampi(pg[0], 0, lib.count - 1)), 2).add(" s   ").add(kModes[clampi(pg[3], 0, 2)]);
    if (rev) t.add("   REVERSE (plays END to START)");
    if (haveLoop) t.add("   LOOP ").fixed(loopLap / (smp.rate ? smp.rate : 44100), 3).add(" s");
    if (pg[3] != 2) t.add("   SET PLAY TO LOOP");
    footer(cv, t.c_str());
}

// the label over the picture: LANE n · the face · preset (or SAMPLER) · why it is silent, while the rest plays
static void drawSoundLabel(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    Str<4> lno;
    lno.num(ui.part() + 1);
    Text v;
    v.add(GLYPH_DOT).add(faceOf(ui.place(), pj.sounds[ui.part()].engine, ui.face()).name);
    if (samplerOf(pj, ui.part())) v.add(GLYPH_DOT "SAMPLER");
    else if (pj.sounds[ui.part()].engine == core::unit::Cathode && pj.sounds[ui.part()].preset >= 0) v.add(GLYPH_DOT).add(presetName(pj.sounds[ui.part()].preset));
    if (f.tp.playing && !f.sounding) {   // why the picture stands still
        if (!ui.laneHeard(ui.part())) v.add(GLYPH_DOT "MUTED");
        else if (!lanePlaysOn(pj, ui.pattern(), ui.part())) v.add(GLYPH_DOT "NO NOTES");
    }
    upper(v);
    auto wide = [](const char* s) { return Canvas::measure(F::kDisplay600_16, s, kLs06); };
    if (views::backdropOf(pj.sounds[ui.part()].engine)) cv.fill(15, 90, wide("LANE ") + wide(lno.c_str()) + wide(v.c_str()) + 18, 27, 0x0c0e18, 170, 6);   // a painted sky under it may be pale
    int x = 24 + cv.text(F::kDisplay600_16, 24, 95, "LANE ", kDim, Align::Left, kLs06);
    x += cv.text(F::kDisplay600_16, x, 95, lno.c_str(), acc, Align::Left, kLs06);
    cv.text(F::kDisplay600_16, x, 95, v.c_str(), kDim, Align::Left, kLs06);
}

// COLOUR: the lane's tone, low to high, as the stage plays it (engines/Colour.h). LEVEL lifts or sinks all of it, DRIVE stands on it as the harmonics
// it adds, and ENV's reach is the thin second curve: a bead rides from there back to the filter after each hit, at ENV DECAY's pace. BITS and RATE
// break the curve into steps, DRIFT shows the two furthest hits, and the dots, in the colour of the lane that pushes, are how far DUCK sinks it.
// At the right: PAN on its rail, and the two sends as columns that light on a hit.
static void drawColour(Canvas& cv, const UiFrameState& f, const int16_t* v, const Project& pj, uint32_t acc) {
    namespace col = engines::colour;
    constexpr int kCurveW = 770, kBead = 16, kFlat = kMainTop + 116, kLow = kMainTop + kMainH + 4, kHigh = kMainTop + 42, kPerDb = 4;
    constexpr int kSideX = 800, kSideRoom = 128, kPanY = kMainTop + 58, kColW = 50, kColTop = kMainTop + 100, kColH = 210;
    constexpr float kEnvOct = 5.0f, kDriftDb = 1.5f, kDriftOct = 0.25f;   // engines/Colour.h's ENV, DRIFT's bounds
    const FilterShape s(v[col::FILTER], v[col::RESO]);
    const float level = (float)v[col::LEVEL] * 0.1f, reach = kEnvOct * (float)v[col::ENV] * 0.001f, drift = (float)v[col::DRIFT] * 0.001f;
    const int stepY = 1 + v[col::BITS] * 30 / 1000, stepX = 1 + v[col::RATE] * 47 / 1000;
    int16_t* const ys = gColumns.a;
    auto yOf = [&](float db) { const int y = kFlat - jr(db * kPerDb); return y < kHigh ? kHigh : y > kLow ? kLow : y; };
    auto shape = [&](float oct, float db) {
        for (int x = 0; x < kCurveW; ++x) {
            const int y = yOf(s.db(hzAt((float)(x - x % stepX) / kCurveW), oct) + level + db);
            ys[x] = (int16_t)(y - (y - kHigh) % stepY);
        }
    };
    const uint32_t c = s.on ? acc : mix(kDim, acc, 120);
    if (drift > 0.0f) for (int way = -1; way <= 1; way += 2) {   // count-ok: the furthest either way
        shape(way * kDriftOct * drift, way * 3.0f * kDriftDb * drift);   // (the level three times over, or it is a hair)
        cv.curve(0, ys, kCurveW, 2, mix(kScreenBg, acc, 150));
    }
    if (s.on && reach != 0.0f) {
        shape(reach, 0.0f);
        cv.curve(0, ys, kCurveW, 2, mix(kScreenBg, acc, 110));
    }
    if (const float duck = (float)v[col::DUCK] * 0.001f * (float)pj.fx.comp[kFxDuckDepth] * 0.01f; duck > 0.0f) {
        constexpr float kSunk = 0.01f;   // -40 dB, under the picture's floor
        shape(0.0f, 20.0f * log10f(duck < 1.0f - kSunk ? 1.0f - duck : kSunk));
        for (int x = 6; x < kCurveW; x += 12) cv.fill(x, ys[x], 3, 3, kPartHex[clampi(pj.fx.comp[kFxDuckSource], 0, cap::kSounds - 1)]);
    }
    shape(0.0f, 0.0f);
    bristles(cv, 0, ys, kCurveW, (float)v[col::DRIVE] * 0.001f, kHigh, c);
    const bool hit = f.plays;
    cv.curve(0, ys, kCurveW, 4, c, kMainTop + kMainH, c, 0x26);
    if (const int r = hit ? jr((float)kBead * scenes::struckFor((float)f.hitAgeMs)) : 0; r > 0) {   // each hit, where the filter has it
        cv.fill(clampi(jr(acrossOf(s.hz) * kCurveW), kBead, kCurveW - kBead) - r, yOf(s.db(s.hz) + level) - r, 2 * r, 2 * r, kWhite, 230, r);
    }
    if (s.on && reach != 0.0f) {
        const float env = hit ? scenes::seenFall((float)f.hitAgeMs, (float)v[col::ENV_DECAY]) : 1.0f;
        const float at = acrossOf(s.hz) + reach * env / kOctavesShown;
        cv.fill(jr((at < 0.0f ? 0.0f : at > 1.0f ? 1.0f : at) * (kCurveW - 14)), yOf(s.db(s.hz) + level) - 7, 14, 14, kWhite, 255, 7);
    }
    // PAN: where the lane sits between the speakers
    cv.fill(kSideX, kPanY - 1, kSideRoom, 3, kTabLine);
    cv.fill(kSideX + kSideRoom / 2 - 1, kPanY - 8, 2, 16, kDim);
    cv.fill(kSideX + (kSideRoom - 20) * (v[col::PAN] + 1000) / 2000, kPanY - 10, 20, 20, acc, 255, 10);
    // the sends, in slot order: what the hit throws into each
    constexpr uint32_t kFlashMs = 140;
    const auto spill = [&](int k) { const int over = Canvas::measure(F::kDisplay600_16, sendName(pj, k), kLs02) - kColW; return over > 0 ? (over + 1) / 2 : 0; };   // how far a name reaches past its column
    cv.fill(kSideX - spill(0) - 8, kColTop + kColH + 2, kSideRoom + spill(0) + spill(1) + 16, 25, 0x0c0e18, 170, 6);   // (their names, over a scene)
    const int sends[cap::kSendSlots] = {v[col::DELAY], v[col::REVERB]};
    for (int k = 0; k < cap::kSendSlots; ++k) {
        const int x = kSideX + k * (kSideRoom - kColW), h = kColH * sends[k] / 1000;
        cv.fill(x, kColTop, kColW, kColH, kStepOff, 200, 5);
        if (h) cv.fill(x, kColTop + kColH - h, kColW, h, hit && f.hitAgeMs < kFlashMs ? mix(kWhite, acc, 120) : acc, 230, 5);
        cv.text(F::kDisplay600_16, x + kColW / 2, kColTop + kColH + 6, sendName(pj, k), kCapInk, Align::Center, kLs02);
    }
}

// A descriptor face (U02 #157). An engine's own faces are gfx/PrismFace.cpp and gfx/HitFace.cpp; an engine with no row in either draws its eight knobs as columns.
// A list knob turned fast: the picture is the value it last showed (UiFrameState::late).
static void showLate(const UiFrameState& f, const engines::PageDef& pg, int16_t* v, int n) {
    if (f.late >= 0 && f.late < cap::kPageKnobs && pg.knob[f.late] < n) v[pg.knob[f.late]] = (int16_t)f.lateValue;
}
static void drawDescFace(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const Sound& so = pj.sounds[ui.part()];
    const int W = kWidth, H = kMainH, T = kMainTop, page = ui.page(), pos = ui.lockPos();
    if (so.engine == core::unit::Prism && page >= kFaceEngine) {
        int np = 0;
        const engines::PageDef* pages = enginePages(so.engine, &np);
        int16_t v[engines::prism::kParams];
        shownParams(ui.pattern(), pos, so, v, engines::prism::kParams);
        if (enginePageOf(page) >= np) return;
        const engines::PageDef& pg = pages[enginePageOf(page)];
        const bool scene = hasScene(so.engine, pg);
        showLate(f, pg, v, engines::prism::kParams);
        const int cutoff = v[engines::prism::CUTOFF];
        if (scene && pos < 0) ui.heardNow(v, engines::prism::kParams);
        drawPrismFace(cv, pg, PrismFaceIn{v, cutoff, scene ? ui.laneMs() : 0, f.banks, f.plays, f.sounding, f.hitAgeMs, f.active, scene ? kPartHex[ui.part()] : acc, f.turnMs, f.turnWay, f.moves, f.chase, f.chaseWay, views::backdropOf(so.engine + kCast)});
        return;
    }
    if (page >= kFaceEngine) {
        int nd = 0, np = 0;
        const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
        const engines::PageDef* pages = enginePages(so.engine, &np);
        int16_t v[cap::kSoundParams];
        shownParams(ui.pattern(), pos, so, v, nd);
        if (enginePageOf(page) < np) {
            showLate(f, pages[enginePageOf(page)], v, nd);
            const HitFaceIn in{so.engine, v, f.plays, f.sounding, f.hitAgeMs, acc, &ui.samples(), f.turnMs, f.turnWay, f.moves, views::backdropOf(so.engine + kCast)};
            if (const SceneDraw scene = sceneOf(so.engine, pages[enginePageOf(page)])) {
                if (pos < 0) ui.heardNow(v, nd);
                for (int i = 0; i < nd; ++i) v[i] = (int16_t)travelSeen(defs[i], v[i]);   // (a scene shows the turn; a wave face plays the values)
                scene(cv, in, kPartHex[ui.part()]);
                return;
            }
            if (drawHitFace(cv, pages[enginePageOf(page)], in)) return;
        }
    }
    constexpr int kGridRows = 6;   // the faint rules behind the picture, as drawSound's
    if (!views::backdropOf(so.engine)) for (int i = 1; i < kGridRows; ++i) cv.fill(0, T + H * i / kGridRows, W, 1, 0x241e19);
    Text t;
    if (page == kFaceColour || page == kFaceColourDeep) {
        int16_t v[engines::colour::kParams];
        for (int i = 0; i < engines::colour::kParams; ++i) v[i] = (int16_t)(pos >= 0 ? lockValue(ui.pattern(), pos, (uint8_t)(kLockColour + i), so.colour[i]) : so.colour[i]);
        if (ui.part() == pj.fx.comp[kFxDuckSource]) v[engines::colour::DUCK] = 0;   // the source never ducks itself
        drawColour(cv, f, v, pj, acc);
        return;
    }
    {
        int nd = 0;
        const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
        int np = 0;
        const engines::PageDef* pages = enginePages(so.engine, &np);
        const engines::PageDef* pg = page >= kFaceEngine && enginePageOf(page) < np ? &pages[enginePageOf(page)] : nullptr;
        for (int i = 0; i < cap::kPageKnobs && pg && defs; ++i) {
            const uint8_t idx = pg->knob[i];
            if (idx == engines::kNoParam || idx >= nd) continue;
            const core::ParamDef& d = defs[idx];
            const int val = pos >= 0 ? lockValue(ui.pattern(), pos, idx, so.params[idx]) : so.params[idx];
            const double at = travelOf(d, d.hi, val);
            const int cw = W / 8, h = jr((H - 120) * at);
            cv.fill(i * cw + 14, T + H - 40 - h, cw - 28, h > 2 ? h : 2, acc);
        }
        const char* name = so.engine == core::unit::Cathode ? "CATHODE" : engines::find(so.engine) ? engines::find(so.engine)->name : "NO ENGINE";
        t.add(name);
    }
    footer(cv, t.c_str());
}

void drawSound(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const int W = kWidth, H = kMainH, T = kMainTop;
    const int page = ui.page();
    if (isDescFace(page)) { drawDescFace(cv, ui, f, acc); drawSoundLabel(cv, ui, f, acc); return; }
    int16_t pg[cap::kPageKnobs];
    for (int i = 0; i < cap::kPageKnobs; ++i) pg[i] = (int16_t)ui.shownValue(page, i);   // an open step lock shows in the picture too
    if (const SceneDraw scene = samplerOf(ui.project(), ui.part()) ? samplerScene(page) : nullptr) {
        const SampleLib& lib = ui.samples();
        const SampleItem* smp = page == PG_SMP && pg[0] >= 0 && pg[0] < lib.count ? &lib.items[pg[0]] : nullptr;
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        HitFaceIn in{core::unit::Sampler, pg, f.plays, f.sounding, f.hitAgeMs, acc, &lib, f.turnMs, f.turnWay, f.moves, views::backdropOf(core::unit::Sampler + kCast)};
        if (ui.shownValue(PG_MOD, 2) == 0) {   // the LFO, on CUTOFF (audio/Sampler.cpp modulate): an octave each way at full DEPTH
            constexpr scenes::Lfo kOf[] = {scenes::Lfo::Sine, scenes::Lfo::Tri, scenes::Lfo::Saw, scenes::Lfo::Square};   // app::kWaves
            in.cut = (float)ui.shownValue(PG_MOD, 1) / 127.0f * scenes::swung(f.moves, kOf[ui.shownValue(PG_MOD, 3) & 3], 0.2f + (float)ui.shownValue(PG_MOD, 0) * 12.0f / 127.0f);
        }
        scene(cv, in, kPartHex[ui.part()]);
        if (smp && (!smp->data || !smp->length)) footer(cv, (Text().add(smp->name).add("   (not loaded)")).c_str());
        drawSoundLabel(cv, ui, f, acc);
        return;
    }
    // grid
    if (!views::backdropOf(ui.project().sounds[ui.part()].engine)) for (int i = 1; i < 6; ++i) cv.fill(0, T + H * i / 6, W, 1, 0x241e19);   // count-ok: the curve view's six grid bands
    const int mid = H / 2 + 10;
    const double amp = 120;
    int16_t* const ys = gColumns.a;
    auto path = [&](auto fn, int thickness = 3) {
        for (int x = 0; x <= W; ++x) ys[x] = (int16_t)(T + jr(fn((double)x / W)));
        cv.curve(0, ys, kWidth + 1, thickness, acc);
    };
    Text t;
    if (page == PG_LOOP) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        drawSample(cv, ui, acc, sp);
    } else if (page == PG_SLC) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        const SliceMap* sl = ui.shownSlices();
        if (sl && sl->sample != sp[0]) sl = nullptr;   // a step lock shows another sample, not this one's cuts
        if (sl) drawSample(cv, ui, acc, sp, sl);
        else if (pg[SLC_MODE] == SLICE_OFF) footer(cv, "SLICING IS OFF: TURN MODE TO STEP OR SYNC");
        else footer(cv, "CUTTING THE SAMPLE");
    } else if (page == PG_SAMP) {
        const double A = envMs(pg[0]), D = envMs(pg[1]), Su = pg[2] / 127.0, R = envMs(pg[3]), tot = A + D + 400 + R, sc = (W - 60) / tot;
        // a segment is drawn at least 10 px wide (a 2 ms attack on a scale of a second is a vertical jag, not a shape); the sustain plateau gives the room back
        auto seg = [&](double ms) { const double w = ms * sc; return w < 10 ? 10.0 : w; };
        const double wA = seg(A), wD = seg(D), wR = seg(R), wS = (W - 60) - wA - wD - wR > 60 ? (W - 60) - wA - wD - wR : 60;
        const double px[5] = {30, 30 + wA, 30 + wA + wD, 30 + wA + wD + wS, 30 + wA + wD + wS + wR};   // count-ok: an ADSR has five corners
        const double py[5] = {(double)H - 40, 50, 50 + (1 - Su) * (H - 90), 50 + (1 - Su) * (H - 90), (double)H - 40};   // count-ok: the same five
        const int xa = 30, xb = jr(px[4]);
        int n = 0;
        for (int x = xa; x <= xb && n < kWidth; ++x, ++n) {
            int s = 0;
            while (s < 3 && x > px[s + 1]) ++s;
            const double f = px[s + 1] > px[s] ? (x - px[s]) / (px[s + 1] - px[s]) : 1.0;
            ys[n] = (int16_t)(T + jr(py[s] + (py[s + 1] - py[s]) * (f > 1 ? 1 : f)));
        }
        for (int k = 1; k < 4; ++k) {   // count-ok: a corner closer than a column to the next one would be skipped: put it on its column
            const int col = jr(px[k]) - xa;
            if (col > 0 && col < n) ys[col] = (int16_t)(T + jr(py[k]));
        }
        cv.curve(xa, ys, n, 3, acc);
        t.add("A ").num(jr(A)).add(" ms   D ").num(jr(D)).add(" ms   S ").num(jr(Su * 100)).add("%   R ").num(jr(R)).add(" ms");
        caption(cv, t.c_str());
    } else if (page == PG_GRIT) {
        const int bits = pg[0];
        const double lv = powf(2, bits - 1);
        const double drift = pg[3] / 127.0;
        if (drift > 0) for (int way = -1; way <= 1; way += 2) {   // count-ok: the furthest hit either way: later and lower, or higher and louder
            // DRIFT gives each hit its own pitch, level and start (audio/Instrument driftHit): drawn several times over, or they are a hair
            for (int x = 0; x <= W; ++x) {
                const double tt = (double)x / W, w = sinf(2 * M_PI * (tt * 2 * (1 + way * 0.06 * drift) - (way < 0 ? 0.08 * drift : 0)));
                ys[x] = (int16_t)(T + jr(mid - amp * (1 + way * 0.25 * drift) * (floor(w * lv + 0.5) / lv)));
            }
            cv.curve(0, ys, kWidth + 1, 2, mix(kScreenBg, acc, 150));
        }
        path([&](double tt) { const double s = sinf(2 * M_PI * tt * 2); return mid - amp * (floor(s * lv + 0.5) / lv); });
        t.num(bits).add(" BIT  ").add(pg[1] > 0 ? "COMPANDED" : "LINEAR");
        if (drift > 0) t.add("   EACH HIT DRIFTS ").num(jr(drift * 100)).ch('%');
        caption(cv, t.c_str());
    } else if (page == PG_MOD) {
        const int sh = pg[3];
        const double d = pg[1] / 127.0;
        path([&](double tt) { return mid - amp * d * waveAt(sh, fmod(tt * (1 + pg[0] / 40.0), 1.0), 0, 0); });
        t.add("LFO ").add(kWaves[sh]).add(" > ").add(pageDef(PG_MOD).p[2].list[pg[2]]).add("   depth ").num(jr(d * 100)).ch('%');
        caption(cv, t.c_str());
    }
    drawSoundLabel(cv, ui, f, acc);
}

}  // namespace gfx::page
