#include "app/FxParams.h"
#include "app/KnobTravel.h"
#include "engines/Prism.h"
#include "gfx/HitFace.h"
#include "gfx/PrismFace.h"
#include "gfx/WaveScratch.h"
#include "gfx/pages/ColourPicture.h"
#include "gfx/pages/FxPicture.h"
#include "gfx/pages/Page.h"
#include "gfx/pages/Slices.h"
#include "gfx/scenes/Scene.h"
#include "gfx/scenes/Shapes.h"
#include "views/WorldView.h"

namespace gfx::page {

static void silent(Canvas& cv, const SampleItem& s) {
    footer(cv,
           Text()
               .add(s.name)
               .add(s.gone      ? " IS NOT ON THE CARD"
                        : s.bad ? " CAN'T BE READ"
                                : "   (not loaded)")
               .c_str());
}

// LOOP, and SLICE while slicing is off. The sampler's other pages are scenes (gfx/scenes/Beach.cpp).
static void drawSample(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc, const int16_t* pg) {
    const SampleLib& lib = ui.samples();
    if (!lib.count) return;
    const SampleItem& smp = lib.items[clampi(pg[0], 0, lib.count - 1)];
    if (!smp.data || !smp.length) {
        silent(cv, smp);
        return;
    }
    constexpr int kStep = scenes::kPx, W = kWidth, x0 = 30, w = W - 60,
                  mid = (kMainH / 2 + 8 + kMainTop) / kStep * kStep;
    const float amp = 112.0f / 32767.0f *
        (1.0f + 0.12f * scenes::ringing(f.moves, 60.0f, 260.0f) +
         0.03f * f.moves.heard * scenes::swaying(f.moves.runMs, 1300));
    float s0 = (float)pg[1] / 127.0f, s1 = (float)pg[2] / 127.0f;
    if (s1 < s0 + 0.004f) s1 = s0 + 0.004f;
    uint32_t loopS = 0, loopE = 0;
    double loopX = 0, loopLap = 0, loopOnce = 0;
    const bool haveLoop = pg[3] == 2 &&
        ui.shownLoop(loopS, loopE, loopX, loopLap, ui.shownValue(PG_LOOP, LP_XFADE), pg[0], &loopOnce) &&
        loopE > loopS && smp.length;
    if (haveLoop) {
        s0 = (float)loopS / (float)smp.length;
        s1 = (float)loopE / (float)smp.length;
    }
    const bool rev = pg[6] == 1;
    const float once = haveLoop ? (float)loopOnce * (s1 - s0) : 0.0f, lap0 = rev ? s0 : s0 + once,
                lap1 = rev ? s1 - once : s1;
    const int T = kMainTop;
    harbour(cv);
    constexpr int kMarkY = 81, kMarkH = 207;
    const auto xAt = [&](float at) { return x0 + scenes::nearest(at * (float)w / (float)kStep) * kStep; };
    const uint32_t n = smp.length;
    int16_t *const lo16 = gColumns.a, *const hi16 = gColumns.b;
    uint8_t* const pick = gColumns.pick;
    for (int x = 0; x < w / kStep; ++x) {
        const uint32_t a = (uint32_t)((uint64_t)n * (uint32_t)x * kStep / (uint32_t)w),
                       b0 = (uint32_t)((uint64_t)n * (uint32_t)(x + 1) * kStep / (uint32_t)w),
                       b = b0 > a + 1 ? b0 : a + 1;
        int lo, hi;
        stretch(smp.data, a, b, n, lo, hi);
        const float at = (float)(x * kStep) / (float)w;
        lo16[x] = (int16_t)(mid - scenes::nearest((float)hi * amp) - kStep);
        hi16[x] = (int16_t)(mid - scenes::nearest((float)lo * amp));
        pick[x] = at >= s0 && at <= s1 ? 0 : 1;
    }
    reflect(cv, x0, mid, lo16, hi16, pick, w / kStep, acc, 0x6a6058);
    if (haveLoop && loopX > 0) {   // where the end melts into the start, by CURVE (audio/Sampler.cpp)
        const int fw = scenes::nearest((float)loopX / (float)smp.length * (float)w),
                  curve = ui.shownValue(PG_LOOP, LP_CURVE), foot = T + kMarkY + kMarkH;
        for (const bool comes : {false, true}) {
            for (int x = 0; x < fw; ++x) {
                const float t = ((float)(comes ? x : fw - 1 - x) + 0.5f) / (float)fw,
                            tall = curve == CURVE_LINEAR ? t
                    : curve == CURVE_LOG                 ? t * (2.0f - t)
                                                         : sinf(0.5f * scenes::kPi * t);
                lo16[x] = (int16_t)scenes::nearest((float)Canvas::kFine * ((float)foot - (float)kMarkH * tall));
            }
            cv.line(comes ? xAt(lap0) : xAt(lap1) - fw, lo16, fw, 3, 0x7fb8c8, foot, 0x7fb8c8, 0x38);
        }
    }
    if (const float gone = (float)f.hitAgeMs * 0.001f * (float)(smp.rate ? smp.rate : 44100) / (float)n;
        f.moves.heard > 0.0f && s1 > s0) {
        const float lap = lap1 - lap0,
                    way = haveLoop && gone > s1 - s0 ? once + (gone - once) - lap * floorf((gone - once) / lap) : gone;
        if (way < s1 - s0)
            cv.fill(xAt(rev ? s1 - way : s0 + way) - 4, mid - 130, 8, 260, kWhite,
                    scenes::nearest(150.0f * f.moves.heard), 4);
    }
    constexpr int kNameH = 24;
    const auto mark = [&](float at, int y, const char* name, int nameY, int up = 0) {
        const int x = xAt(at);
        cv.fill(x - kStep, y - up, kStep, kMarkH - kNameH + up, 0xd8805e);
        const bool left = x + 8 + Canvas::measure(F::kDisplay600_16, name) > W - 16;
        cv.text(F::kDisplay600_16, left ? x - 8 : x + 8, nameY, name, kCellText, left ? Align::Right : Align::Left);
    };
    // clear of the wave
    if (once > 0.0f) mark(rev ? lap1 : lap0, T + kMarkY + kNameH, "LOOP IN", T + kMarkY - kNameH - 4, 2 * kNameH);
    mark(s0, T + kMarkY, "START", T + kMarkY - 4);
    mark(s1, T + kMarkY + kNameH, "END", T + kMarkY + kMarkH - 17);
    Text t;
    static const char* const kModes[] = {"ONE-SHOT", "GATED", "LOOP"};
    t.add(smp.name)
        .add("   ")
        .fixed(lib.seconds(clampi(pg[0], 0, lib.count - 1)), 2)
        .add(" s   ")
        .add(kModes[clampi(pg[3], 0, 2)]);
    if (rev) t.add("   REVERSE (plays END to START)");
    if (haveLoop) t.add("   LOOP ").fixed(loopLap / (smp.rate ? smp.rate : 44100), 3).add(" s");
    if (pg[3] != 2) t.add("   SET PLAY TO LOOP");
    footer(cv, t.c_str());
}

static void drawSoundLabel(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    if (!f.tp.playing || f.sounding) return;
    if (f.heard.bench && !f.heard.bench->heard()) return;   // a LIVE lane says that first, in the same place
    if (!ui.laneHeard(ui.part())) note(cv, "MUTED");
    else if (!lanePlaysOn(ui.project(), ui.pattern(), ui.part())) note(cv, "NO NOTES");
}

// A list knob turned fast: the picture is the value it last showed (UiFrameState::late).
static void showLate(const UiFrameState& f, const engines::PageDef& pg, int16_t* v, int n) {
    if (f.late >= 0 && f.late < cap::kPageKnobs && pg.knob[f.late] < n) v[pg.knob[f.late]] = (int16_t)f.lateValue;
}
static void inRange(UnitId engine, int16_t* v, int n) {
    int nd = 0;
    const core::ParamDef* defs = engines::paramsOf(engine, &nd);
    for (int i = 0; i < n && i < nd; ++i) v[i] = v[i] < defs[i].lo ? defs[i].lo : v[i] > defs[i].hi ? defs[i].hi : v[i];
}
static Swap swapOf(const UiFrameState& f, const engines::PageDef& pg, UnitId engine) {
    if (f.swap < 0 || f.swap >= cap::kPageKnobs) return Swap{};
    int nd = 0;
    const core::ParamDef* defs = engines::paramsOf(engine, &nd);
    const int k = pg.knob[f.swap];
    return k < nd && f.lateValue >= defs[k].lo && f.lateValue <= defs[k].hi
        ? Swap{pg.knob[f.swap], f.lateValue, f.swapMs}
        : Swap{};
}
static const char* waitsFor(UnitId engine, const engines::PageDef& pg, const int16_t* v, int turning) {
    const engines::EngineDesc* const d = engines::find(engine);
    const uint8_t p = turning >= 0 && turning < cap::kPageKnobs ? pg.knob[turning] : engines::kNoParam;
    return d && d->needs && p < d->nParams ? d->needs(v, p) : nullptr;
}
// While the knob key holds the page behind, the picture stays and the knob turned is one of that page's.
static const engines::PageDef& inHand(const Ui& ui, const engines::PageDef* pages, int np,
                                      const engines::PageDef& shown) {
    const int at = enginePageOf(ui.knobsPage());
    return at >= 0 && at < np ? pages[at] : shown;
}
void drawNeeds(Canvas& cv, const char* what, uint32_t acc) {
    if (what) cv.text(F::kDisplay600_16, kWidth - 24, 95, Text().add("NEEDS ").add(what).c_str(), acc, Align::Right);
}
static void drawDescFace(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const Sound so = pj.sounds[ui.part()];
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
        inRange(so.engine, v, engines::prism::kParams);
        const int cutoff = v[engines::prism::CUTOFF];
        if (scene && pos < 0) ui.heardNow(v, engines::prism::kParams);
        inRange(so.engine, v, engines::prism::kParams);
        drawPrismFace(cv, pg,
                      PrismFaceIn{v, cutoff, f.banks, f.plays, f.sounding, f.hitAgeMs,
                                  scene ? kPartHex[ui.part()] : acc, f.turnMs, f.turnWay, f.moves, f.chase, f.chaseWay,
                                  views::backdropOf(so.engine + kCast), swapOf(f, pg, so.engine)});
        drawNeeds(cv, waitsFor(so.engine, inHand(ui, pages, np, pg), v, f.active), scene ? kPartHex[ui.part()] : acc);
        return;
    }
    const char* waits = nullptr;
    if (page >= kFaceEngine) {
        int nd = 0, np = 0;
        const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
        const engines::PageDef* pages = enginePages(so.engine, &np);
        int16_t v[cap::kSoundParams];
        shownParams(ui.pattern(), pos, so, v, nd);
        if (enginePageOf(page) < np) {
            showLate(f, pages[enginePageOf(page)], v, nd);
            inRange(so.engine, v, nd);
            waits = waitsFor(so.engine, inHand(ui, pages, np, pages[enginePageOf(page)]), v, f.active);
            const HitFaceIn in{so.engine,
                               v,
                               f.plays,
                               f.sounding,
                               f.hitAgeMs,
                               acc,
                               &ui.samples(),
                               f.turnMs,
                               f.turnWay,
                               f.moves,
                               views::backdropOf(so.engine + kCast),
                               swapOf(f, pages[enginePageOf(page)], so.engine),
                               f.heard.bench ? &f.heard : nullptr,
                               0.0f,
                               views::backdropOf(so.engine),
                               f.active,
                               f.nowMs};
            if (const SceneDraw scene = sceneOf(so.engine, pages[enginePageOf(page)])) {
                if (pos < 0) ui.heardNow(v, nd);
                inRange(so.engine, v, nd);
                for (int i = 0; i < nd; ++i) v[i] = (int16_t)travelSeen(defs[i], v[i]);
                scene(cv, in, kPartHex[ui.part()]);
                const bool picks = pages[enginePageOf(page)].group == engines::Group::Body;   // the knobs are here
                Text live;
                if (f.heard.bench && hearsLive(live, ui.project())) note(cv, live.add(picks ? "" : " ON BODY").c_str());
                else if (f.heard.bench && f.heard.bench->cancels())
                    note(cv,
                         picks ? "LEFT AND RIGHT CANCEL OUT: INPUT PICKS ONE"
                               : "LEFT AND RIGHT CANCEL OUT: BODY, INPUT PICKS ONE");
                else if (f.heard.bench && !f.heard.bench->heard()) {
                    Text t;
                    nothingFrom(t, ui.project());
                    if (!picks) t.add(": BODY PICKS WHAT LIVE HEARS");
                    note(cv, t.c_str());
                }
                drawNeeds(cv, waits, kPartHex[ui.part()]);
                return;
            }
            if (drawHitFace(cv, pages[enginePageOf(page)], in)) {
                drawNeeds(cv, waits, acc);
                return;
            }
        }
    }
    constexpr int kGridRows = 6;
    if (!views::backdropOf(so.engine))
        for (int i = 1; i < kGridRows; ++i) cv.fill(0, T + H * i / kGridRows, W, 1, 0x241e19);
    Text t;
    if (page == kFaceColour) {
        int16_t v[engines::colour::kParams];
        for (int i = 0; i < engines::colour::kParams; ++i)
            v[i] = (int16_t)(pos >= 0 ? lockValue(ui.pattern(), pos, (uint8_t)(kLockColour + i), so.colour[i])
                                      : so.colour[i]);
        namespace col = engines::colour;
        if (ui.part() == pj.fx.comp[kFxDuckSource]) v[col::DUCK] = 0;   // the source never ducks itself
        if (pos < 0) ui.easedColour(v);
        drawColour(
            cv, f, v,
            {(float)delayMs(pj.fx.delay[0], pj.fx.delay[1], bpmOf(pj, ui.pattern())),
             (float)pj.fx.comp[kFxDuckDepth] * 0.01f, kPartHex[clampi(pj.fx.comp[kFxDuckSource], 0, cap::kSounds - 1)]},
            kPartHex[ui.part()]);
        int nd = 0, np = 0;
        engines::paramsOf(so.engine, &nd);
        const engines::PageDef* const pages = enginePages(so.engine, &np);
        // the knobs behind COLOUR are the engine's own
        if (const int hand = ui.knobsPage(); hand >= kFaceEngine && enginePageOf(hand) < np) {
            int16_t own[cap::kSoundParams];
            shownParams(ui.pattern(), pos, so, own, nd);
            drawNeeds(cv, waitsFor(so.engine, pages[enginePageOf(hand)], own, f.active), kPartHex[ui.part()]);
        }
        return;
    }
    {
        int nd = 0;
        const core::ParamDef* defs = engines::paramsOf(so.engine, &nd);
        int np = 0;
        const engines::PageDef* pages = enginePages(so.engine, &np);
        const engines::PageDef* pg =
            page >= kFaceEngine && enginePageOf(page) < np ? &pages[enginePageOf(page)] : nullptr;
        for (int i = 0; i < cap::kPageKnobs && pg && defs; ++i) {
            const uint8_t idx = pg->knob[i];
            if (idx == engines::kNoParam || idx >= nd) continue;
            const core::ParamDef& d = defs[idx];
            const int val = pos >= 0 ? lockValue(ui.pattern(), pos, idx, so.params[idx]) : so.params[idx];
            const float at = (float)travelOf(d, d.hi, val);
            const int cw = W / 8, h = scenes::nearest((float)(H - 120) * at);
            cv.fill(i * cw + 14, T + H - 40 - h, cw - 28, h > 2 ? h : 2, acc);
        }
        drawNeeds(cv, waits, acc);
        const char* name = so.engine == core::unit::Cathode ? "CATHODE"
            : engines::find(so.engine)                      ? engines::find(so.engine)->name
                                                            : "NO ENGINE";
        t.add(name);
    }
    footer(cv, t.c_str());
}

void drawSound(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const int W = kWidth, H = kMainH, T = kMainTop;
    const int page = ui.page();
    if (isDescFace(page)) {
        drawDescFace(cv, ui, f, acc);
        drawSoundLabel(cv, ui, f);
        return;
    }
    int16_t pg[cap::kPageKnobs];
    for (int i = 0; i < cap::kPageKnobs; ++i) {
        const PageKnob k = pageKnob(page, i);
        pg[i] = (int16_t)ui.shownValue(k.page, k.param);
    }
    if (const SceneDraw scene = samplerOf(ui.project(), ui.part()) ? samplerScene(page) : nullptr) {
        const SampleLib& lib = ui.samples();
        const SampleItem* smp = page == PG_SMP && pg[0] >= 0 && pg[0] < lib.count ? &lib.items[pg[0]] : nullptr;
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        HitFaceIn in{core::unit::Sampler,
                     pg,
                     f.plays,
                     f.sounding,
                     f.hitAgeMs,
                     acc,
                     &lib,
                     f.turnMs,
                     f.turnWay,
                     f.moves,
                     views::backdropOf(core::unit::Sampler + kCast)};
        in.loopIn = (float)ui.shownValue(PG_LOOP, LP_IN) * (1.0f / 127.0f);
        scene(cv, in, kPartHex[ui.part()]);
        if (smp && (!smp->data || !smp->length)) silent(cv, *smp);
        drawSoundLabel(cv, ui, f);
        return;
    }
    if (!views::backdropOf(ui.project().sounds[ui.part()].engine))
        for (int i = 1; i < 6; ++i) cv.fill(0, T + H * i / 6, W, 1, 0x241e19);
    Text t;
    if (page == PG_LOOP) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        drawSample(cv, ui, f, acc, sp);
    } else if (page == PG_SLC) {
        int16_t sp[cap::kPageKnobs];
        for (int i = 0; i < cap::kPageKnobs; ++i) sp[i] = (int16_t)ui.shownValue(PG_SMP, i);
        const SliceMap* sl = ui.shownSlices();
        if (sl && sl->sample != sp[0]) sl = nullptr;
        const SampleItem* smp = sl && sl->count && sl->frames && sp[0] >= 0 && sp[0] < ui.samples().count
            ? &ui.samples().items[sp[0]]
            : nullptr;
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        if (smp && smp->data && smp->length)
            drawSlices(cv, ui, f, acc, *smp, *sl, pg, (float)bpmOf(ui.project(), ui.pattern()));
        else if (pg[SLC_MODE] == SLICE_OFF) {
            drawSample(cv, ui, f, 0x6a6058, sp);
            caption(cv, "SLICING IS OFF: TURN MODE TO STEP OR SYNC");
        } else if (const SampleItem* s =
                       sp[0] >= 0 && sp[0] < ui.samples().count ? &ui.samples().items[sp[0]] : nullptr;
                   s && (s->gone || s->bad))
            silent(cv, *s);
        else footer(cv, "CUTTING THE SAMPLE");
    } else if (page == PG_SAMP) {
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        drawSampAmp(cv, ui, f, pg, kPartHex[ui.part()]);
    } else if (page == PG_GRIT) {
        if (ui.lockPos() < 0) ui.easedPage(pg, page);
        drawGrit(cv, f, pg, ui.shownValue(PG_SMP, 3) == 2, kPartHex[ui.part()]);
    }
    drawSoundLabel(cv, ui, f);
}

}   // namespace gfx::page
