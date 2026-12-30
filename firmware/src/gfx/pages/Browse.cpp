#include "gfx/pages/Page.h"
#include "gfx/pages/Sleeve.h"
#include "gfx/scenes/Shapes.h"
#include "app/Vary.h"

namespace gfx::page {

// SOUNDS: a synth lane's sounds as a field, near ones together; samples, KITS and ALTERNATES as a crate of sleeves.

static void nameUnder(Canvas& cv, const Sleeve& s, int cx, int y, int w) {
    cv.text(F::kDisplay700_22, cx, y, s.name, kInk, Align::Center, kLs02, w);
    Text sub;
    sub.add(s.sub.c_str());
    upper(sub);
    cv.text(F::kMono400_16, cx, y + 30, sub.c_str(), kDim, Align::Center, kLs04, w);
}

static void sleeveTag(Canvas& cv, int right, int y, const char* s, uint32_t c) {
    const int tw = Canvas::measure(F::kDisplay600_16, s, kLs06) + 20;
    cv.fill(right - tw, y, tw, 26, c, 255, 3);
    cv.text(F::kDisplay600_16, right - tw / 2, y + 2, s, kDark, Align::Center, kLs06);
}

// The field: dark sounds left, bright ones right, short ones at the foot. The one on show is amber while it is only on
// trial; small squares lead back over the last few heard.
constexpr int kFieldX = 408, kFieldY = 90, kFieldW = 500, kFieldH = 304, kFieldIn = 16;
constexpr int kNoPlaceY = 428;   // sounds with no place stand in a row under it

static void drawField(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    struct At {
        int16_t x, y, id;
        uint32_t c;
    };
    const BrowseMode& b = ui.browse();
    const NearField& nf = b.field();
    const Project& pj = ui.project();
    const int n = b.count(), sel = b.idx(), here = ui.part(), apart = n - nf.count();
    int own[kSounds];
    for (int k = 0; k < kSounds; ++k)
        own[k] = !samplerOf(pj, k) && ui.browseLoaded(k) >= 0 && ui.browseOn(k, ui.browseLoaded(k)) ? ui.browseLoaded(k)
                                                                                                    : -1;

    static constexpr uint32_t kGround[] = {0x101228, 0x181a36, 0x202244};   // each a step the panel has
    constexpr int kShades = sizeof kGround / sizeof *kGround;
    for (int k = 0; k < kShades; ++k)
        cv.fill(kFieldX + kFieldW * k / kShades, kFieldY, kFieldW - kFieldW * k / kShades, kFieldH, kGround[k]);
    cv.text(F::kMono400_16, kFieldX - 14, kFieldY, "LONG", kDim, Align::Right);
    cv.text(F::kMono400_16, kFieldX - 14, kFieldY + kFieldH - 22, "SHORT", kDim, Align::Right);
    cv.text(F::kMono400_16, kFieldX, kFieldY + kFieldH + 3, "DARK", kDim);
    cv.text(F::kMono400_16, kFieldX + kFieldW, kFieldY + kFieldH + 3, "BRIGHT", kDim, Align::Right);

    // its rows come in the field's own order; the frame has no room for more dots
    constexpr int kMost = 512;
    const int skip = n / kMost + 1;
    At on{}, trail[BrowseMode::kHeard], lanes[kSounds];
    for (At& t : trail) t.id = -1;
    for (At& t : lanes) t.id = -1;
    on.id = -1;
    int spot = 0, loose = 0;
    b.eachSound([&](int row, const app::PresetRow& p) {
        const int id = p.id;
        At a;
        int w = 6, lit = 255;
        a.id = (int16_t)id;
        a.c = roleColour(p.role);
        if (spot < nf.count() && nf.at(spot).row == row) {
            const NearSpot& s = nf.at(spot++);
            a.x = (int16_t)(kFieldX + kFieldIn + (kFieldW - 2 * kFieldIn) * s.x / NearField::kSpan);
            a.y = (int16_t)(kFieldY + kFieldH - kFieldIn - (kFieldH - 2 * kFieldIn) * s.y / NearField::kSpan);
            w = 4 + 12 * s.y / NearField::kSpan;
            lit = 120 + 135 * s.x / NearField::kSpan;
        } else {
            a.x = (int16_t)(kFieldX + 4 + (kFieldW - 8) * (2 * loose++ + 1) / (2 * (apart > 0 ? apart : 1)));
            a.y = kNoPlaceY;
        }
        if (row % skip == 0) cv.fill(a.x - w / 2, a.y - 2, w, 5, a.c, lit);
        if (row == sel) on = a;
        for (int k = 0; k < BrowseMode::kHeard; ++k)
            if (b.heard(k) == id) trail[k] = a;
        for (int k = 0; k < kSounds; ++k)
            if (own[k] == id) lanes[k] = a;
    });

    if (on.id >= 0) {
        const At* from = &on;
        int lit = 230;
        for (const At& t : trail) {
            if (t.id < 0 || t.id == from->id) continue;
            const int dx = t.x - from->x, dy = t.y - from->y, far = abs(dx) > abs(dy) ? abs(dx) : abs(dy),
                      dots = far / 14 + 1;
            for (int k = 1; k < dots; ++k)
                cv.fill(from->x + dx * k / dots - 1, from->y + dy * k / dots - 1, 3, 3, kInk, lit);
            cv.stroke(t.x - 8, t.y - 8, 16, 16, 2, kInk, false, lit, 3);
            from = &t;
            lit = lit * 2 / 3;
        }
    }
    int taken[kSounds];
    for (int k = 0; k < kSounds; ++k) {
        taken[k] = 0;
        if (lanes[k].id < 0) continue;
        for (int j = 0; j < k; ++j)
            if (lanes[j].id == lanes[k].id) taken[k] += 20;
        Text num;
        num.num(k + 1);
        cv.fill(lanes[k].x - 10 + taken[k], lanes[k].y - 10, 20, 20, kPartHex[k], 255, 4);
        cv.text(F::kDisplay600_16, lanes[k].x + taken[k], lanes[k].y - 11, num.c_str(), kDark, Align::Center);
    }
    if (on.id < 0) return;
    const bool trying = ui.trying() == here, mine = own[here] == on.id;
    const uint32_t edge = trying && !mine ? kAmber : kWhite;
    const uint32_t rung = f.hitAgeMs < ui.heardAgeMs() ? f.hitAgeMs : ui.heardAgeMs();
    const float s = trying || mine ? scenes::struckFor((float)rung) : 0;
    if (s > 0) {
        // it stays off LONG and SHORT
        const int wide = 14 + (int)(16 * (1 - s) + 0.5f), most = on.x - kFieldX + 8, r = wide < most ? wide : most;
        cv.stroke(on.x - r, on.y - r, 2 * r, 2 * r, 3, edge, false, (int)(255 * s), 6);
    }
    if (!mine) cv.fill(on.x - 8, on.y - 8, 16, 16, on.c, 255, 3);
    cv.stroke(on.x - 13, on.y - 13, 26, 26, 3, edge, false, 255, 6);
}

static void drawSounds(Canvas& cv, const Ui& ui, const UiFrameState& f) {
    constexpr int kW = 190, kX = 52, kY = 98, kDiscR = 92, kDiscX = kX + kW + 14, kCx = 210, kNameW = 330;
    const BrowseMode& b = ui.browse();
    const int id = b.item(b.idx()), here = ui.part();
    drawField(cv, ui, f);
    if (id < 0) return;
    Sleeve s;
    s.role = presetRole(id);
    s.col = roleColour(s.role);
    s.name = presetName(id);
    s.seed = (uint16_t)(id * 31);
    s.sub.add(roleDesc((uint8_t)s.role).name).add("  ").add(engineName(presetEngine(id)));
    for (int k = 0; k < kSounds; ++k)
        if (!samplerOf(ui.project(), k) && ui.browseOn(k, id)) {
            s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1);
            s.on = true;
        }
    const bool trying = b.varied() || (ui.trying() == here && !ui.browseOn(here, id));
    if (b.varied()) {
        if (b.variesOwn()) {
            const Sound& own = ui.project().sounds[here];
            s.role = own.role;
            s.col = roleColour(own.role);
            s.name = "YOUR SOUND";
            s.seed = (uint16_t)(own.preset * 31);
        }
        s.sub.clear();
        s.sub.add("VARIED ").num(b.varied() * 100 / app::kVaryFull).ch('%');
    }
    drawDisc(cv, kDiscX, kY + kW / 2, kDiscR, s.col, s.on || trying ? f.tp.through(cap::kStepsPerBar) : 0.0f);
    drawSleeve(cv, kX, kY, kW, s, 255);
    if (trying) sleeveTag(cv, kX + kW + 8, kY - 2, GLYPH_OK " KEEPS IT", kAmber);
    else if (s.on) sleeveTag(cv, kX + kW + 8, kY - 2, s.tag.c_str(), kGood);
    nameUnder(cv, s, kCx, 312, kNameW);
}

void drawBrowse(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.browse().files()) {
        drawFiles(cv, ui, acc);
        return;
    }
    if (ui.browse().sounds() && ui.browseCount() > 0) {
        drawSounds(cv, ui, f);
        return;
    }
    const int n = ui.browseCount(), sel = ui.browseIdx();
    const bool sm = ui.browse().ofSamples();
    const Project& pj = ui.project();
    const SampleLib& lib = ui.samples();
    auto sleeveOf = [&](int idx, Sleeve& s) {
        const int it = ui.browseItem(idx);
        s.seed = (uint16_t)(it * 31 + (ui.browseKits() ? 7 : sm ? 13 : 0));
        if (ui.browseAlts()) {
            const HotSound* h = ui.browseAlt(it);
            if (!h) return false;
            s.role = h->role;
            s.name = presetName(h->id);
            s.seed = (uint16_t)(h->id * 31);
            s.sub.add(roleDesc((uint8_t)h->role).name).add("  ").add(engineName(h->sound.engine));
            if (it == ui.browseAltOn()) s.tag.add(ui.browseKitWaiting() ? "AT THE BAR" : "ON");
            s.on = it == ui.browseAltOn() && !ui.browseKitWaiting();
        } else if (ui.browse().yours()) {
            if (it < 0) return false;
            s.role = presetRole(it);
            s.name = presetName(it);
            s.sub.add(roleDesc((uint8_t)s.role).name).add("  ").add(engineName(presetEngine(it)));
            for (int k = 0; k < kSounds; ++k)
                if (ui.browseOn(k, it)) {
                    s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1);
                    s.on = true;
                }
        } else if (ui.browseKits()) {
            s.kind = 2;
            s.name = ui.browseKitName(it);
            const KitPlace at = ui.browse().kitPlace(it);
            if (ui.browse().keepRow(it)) s.sub.add("KEEP AS KIT");
            else s.sub.add(kKitGroups[at.group]).add(" ").num(at.at).ch('/').num(at.of);
            s.seed = (uint16_t)(ui.browse().kitAt(it) * 31 + 7);
            if (ui.browse().kitIsOn(it)) s.tag.add(ui.browseKitWaiting() ? "AT THE BAR" : "ON");
            s.on = ui.browse().kitIsOn(it) && !ui.browseKitWaiting();
            s.col = kPartHex[(at.group * 3) % kSounds];
            return true;
        } else if (sm) {
            // the interrupt can land a song or a kit in mid picture: the lane is a synth's now, and the row a preset's
            if (it < 0 || it >= lib.count) return false;
            s.kind = 1;
            s.role = lib.items[it].cat;
            s.name = lib.items[it].name;
            s.data = lib.items[it].data;
            s.len = lib.items[it].length;
            s.sub.add(lib.cats[lib.items[it].cat]);
            // known once the sample has been loaded
            if (lib.items[it].gone) s.sub.add("  NOT ON THE CARD");
            else if (lib.items[it].length) s.sub.add("  ").fixed(lib.seconds(it), 2).add(" s");
            for (int k = 0; k < kLanes; ++k)
                if (samplerOf(pj, k) && sampleOf(pj, k) == it) {
                    s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1);
                    s.on = true;
                }
            s.col = kPartHex[(s.role * 3 + 1) % kSounds];
            return true;
        } else return false;
        s.col = roleColour(s.role);
        return true;
    };
    constexpr int kBig = 196, kBigX = 296, kBigY = 92, kSide = 3, kDiscR = 92, kDiscX = kBigX + kBig + 30;
    static constexpr int kW[kSide] = {120, 100, 84}, kGap[kSide] = {18, 12, 10}, kShade[kSide] = {200, 150, 110};
    for (int k = kSide - 1; k >= 0; --k) {
        for (int side = -1; side <= 1; side += 2) {
            const int idx = sel + side * (k + 1);
            if (idx < 0 || idx >= n) continue;
            int x = side < 0 ? kBigX : kDiscX + kDiscR + 26;
            for (int j = 0; j <= k; ++j) x += side < 0 ? -(kGap[j] + kW[j]) : (j ? kGap[j] + kW[j - 1] : kGap[0] - 18);
            Sleeve s;
            if (!sleeveOf(idx, s)) continue;
            drawSleeve(cv, x, kBigY + kBig / 2 - kW[k] / 2, kW[k], s, kShade[k]);
            if (s.on) cv.fill(x + kW[k] / 2 - 4, kBigY + kBig / 2 + kW[k] / 2 + 8, 8, 8, kGood, 255, 4);
        }
    }
    Sleeve s;
    if (n > 0 && sleeveOf(sel, s)) {
        drawDisc(cv, kDiscX, kBigY + kBig / 2, kDiscR, s.col, s.on ? f.tp.through(cap::kStepsPerBar) : 0.0f);
        drawSleeve(cv, kBigX, kBigY, kBig, s, 255);
        nameUnder(cv, s, kWidth / 2, 304, kWidth - 2 * kBigX + 200);
        if (!s.tag.empty()) sleeveTag(cv, kBigX + kBig + 8, kBigY - 2, s.tag.c_str(), s.on ? kGood : acc);
    }
    if (n <= 0) {
        Text why, todo;
        ui.browseEmpty(why, todo);
        cv.text(F::kDisplay700_22, kWidth / 2, 176, why.c_str(), kInk, Align::Center, kLs02);
        cv.text(F::kMono400_16, kWidth / 2, 210, todo.c_str(), kDim, Align::Center, kLs04);
    }
    constexpr int kTabsX = 80, kTabsW = kWidth - 2 * kTabsX, kTabsY = 380, kTabH = 14;
    const int per = n > 0 ? kTabsW / n : 1, shown = n < kTabsW / 2 ? n : kTabsW / 2,
              tabW = per > 16 ? 14
        : per > 3             ? per - 2
                              : 1;
    for (int i = 0; i < shown; ++i) {
        const int idx = (int)((long)i * n / shown);
        Sleeve t;
        if (!sleeveOf(idx, t)) continue;
        const int x = kTabsX + (int)((long)i * kTabsW / shown);
        cv.fill(x, kTabsY, tabW, kTabH, t.col, t.on ? 255 : 150);
    }
    if (n > 0) {
        const int x = kTabsX + (int)((long)sel * kTabsW / n) + tabW / 2;
        cv.fill(x - 3, kTabsY - 10, 6, kTabH + 20, kInk, 255, 2);
    }
}

}   // namespace gfx::page
