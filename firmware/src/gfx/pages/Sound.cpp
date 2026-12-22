#include "app/KnobTravel.h"
#include "engines/Prism.h"
#include "gfx/HitFace.h"
#include "gfx/PrismFace.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/ColourPicture.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Page.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {

// SOUND: the page's picture (the mockup's drawViz)

// The sample with its loop's START and END, or (`sl`) with the slices it is cut into, the selected one lit when they are being edited.
// (SAMPLE and FILTER are a scene: gfx/scenes/Beach.cpp.)
static void drawSample(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, const int16_t* pg, const SliceMap* sl = nullptr) {
    const SampleLib& lib = ui.samples();
    if (!lib.count) return;
    const SampleItem& smp = lib.items[clampi(pg[0], 0, lib.count - 1)];
    if (!smp.data || !smp.length) { footer(cv, (Text().add(smp.name).add("   (not loaded)")).c_str()); return; }
    const int W = kWidth, H = kMainH, x0 = 30, w = W - 60, mid = H / 2 + 8;
    const double amp = 112.0f * (1.0f + 0.12f * scenes::ringing(f.moves, 60.0f, 260.0f) + 0.03f * f.moves.heard * scenes::swaying(f.moves.runMs, 1300));   // a hit swells it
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
        const double at = (double)x / w;
        const int hh = (int)((hi - lo) * amp);
        lo16[x] = (int16_t)(T + jr(mid - hi * amp));
        hi16[x] = (int16_t)(lo16[x] + (hh > 1 ? hh : 1));
        pick[x] = at >= s0 && at <= s1 ? 0 : 1;   // dim outside the playing region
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
    if (const double gone = f.hitAgeMs * 0.001 * (double)(smp.rate ? smp.rate : 44100) / (double)n; f.moves.heard > 0.0f && s1 > s0) {   // the light that goes over it, at the sample's own pitch
        const double way = haveLoop ? gone - (s1 - s0) * floor(gone / (s1 - s0)) : gone;
        if (way < s1 - s0) cv.fill(jr(x0 + (rev ? s1 - way : s0 + way) * w) - 4, T + mid - 130, 8, 260, kWhite, jr(150.0f * f.moves.heard), 4);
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
        namespace col = engines::colour;
        if (ui.part() == pj.fx.comp[kFxDuckSource]) v[col::DUCK] = 0;   // the source never ducks itself
        if (pos < 0) ui.easedColour(v);
        drawColour(cv, f, v, {(float)delayMs(pj.fx.delay[0], pj.fx.delay[1], bpmOf(pj, ui.pattern())), (float)pj.fx.comp[kFxDuckDepth] * 0.01f, kPartHex[clampi(pj.fx.comp[kFxDuckSource], 0, cap::kSounds - 1)]}, acc);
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

constexpr scenes::Lfo kLfoOf[] = {scenes::Lfo::Sine, scenes::Lfo::Tri, scenes::Lfo::Saw, scenes::Lfo::Square};   // app::kWaves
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
            in.cut = (float)ui.shownValue(PG_MOD, 1) / 127.0f * scenes::swung(f.moves, kLfoOf[ui.shownValue(PG_MOD, 3) & 3], 0.2f + (float)ui.shownValue(PG_MOD, 0) * 12.0f / 127.0f);
        }
        scene(cv, in, kPartHex[ui.part()]);
        if (smp && (!smp->data || !smp->length)) footer(cv, (Text().add(smp->name).add("   (not loaded)")).c_str());
        drawSoundLabel(cv, ui, f, acc);
        return;
    }
    // grid
    if (!views::backdropOf(ui.project().sounds[ui.part()].engine)) for (int i = 1; i < 6; ++i) cv.fill(0, T + H * i / 6, W, 1, 0x241e19);   // count-ok: the curve view's six grid bands
    const int mid = H / 2 + 10;
    int16_t* const ys = gColumns.a;
    Text t;
    if (page == PG_LOOP) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        drawSample(cv, ui, f, acc, sp);
    } else if (page == PG_SLC) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        const SliceMap* sl = ui.shownSlices();
        if (sl && sl->sample != sp[0]) sl = nullptr;   // a step lock shows another sample, not this one's cuts
        if (sl) drawSample(cv, ui, f, acc, sp, sl);
        else if (pg[SLC_MODE] == SLICE_OFF) { drawSample(cv, ui, f, 0x6a6058, sp); caption(cv, "SLICING IS OFF: TURN MODE TO STEP OR SYNC"); }
        else footer(cv, "CUTTING THE SAMPLE");
    } else if (page == PG_SAMP) {
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        drawSampAmp(cv, ui, f, pg, acc);
    } else if (page == PG_GRIT) {
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        drawGrit(cv, f, pg, ui.shownValue(PG_SMP, 3) == 2, acc);
    } else if (page == PG_MOD) {
        constexpr float kTall = 120.0f;
        const int sh = pg[3];
        const float d = (float)pg[1] / 127.0f, laps = 1.0f + (float)pg[0] / 40.0f;
        for (int x = 0; x <= W; ++x) ys[x] = (int16_t)(T + mid - scenes::nearest(kTall * d * scenes::lfoWave(kLfoOf[sh & 3], laps * (float)x / (float)W)));
        cv.curve(0, ys, kWidth + 1, 3, acc);
        t.add("LFO ").add(kWaves[sh]).add(" > ").add(pageDef(PG_MOD).p[2].list[pg[2]]).add("   depth ").num(jr(d * 100)).ch('%');
        caption(cv, t.c_str());
    }
    drawSoundLabel(cv, ui, f, acc);
}

}  // namespace gfx::page
