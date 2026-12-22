#include "gfx/pages/Page.h"
#include "gfx/pages/Sleeve.h"

namespace gfx::page {

// SOUNDS: the crate of sleeves.

void drawBrowse(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const int n = ui.browseCount(), sel = ui.browseIdx();
    const bool sm = ui.isSamplerPart(ui.part());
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
        } else if (ui.browseKits()) {
            s.kind = 2;
            s.name = ui.browseKitName(it);
            s.sub.add(ui.browseKitOnCard(it) ? "ON THE CARD" : "FACTORY KIT");
            if (it == ui.browseKitOn()) s.tag.add(ui.browseKitWaiting() ? "AT THE BAR" : "ON");
            s.on = it == ui.browseKitOn() && !ui.browseKitWaiting();
            s.col = kPartHex[(it * 3) % kSounds];
            return true;
        } else if (sm) {
            s.kind = 1;
            s.role = lib.items[it].cat;
            s.name = lib.items[it].name;
            s.data = lib.items[it].data;
            s.len = lib.items[it].length;
            s.sub.add(lib.cats[lib.items[it].cat]);
            if (lib.items[it].length) s.sub.add("  ").fixed(lib.seconds(it), 2).add(" s");   // known once the sample has been loaded
            for (int k = 0; k < kLanes; ++k)
                if (samplerOf(pj, k) && sampleOf(pj, k) == it) { s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1); s.on = true; }
            s.col = kPartHex[(s.role * 3 + 1) % kSounds];
            return true;
        } else {
            s.role = presetRole(it);
            s.name = presetName(it);
            s.sub.add(roleDesc((uint8_t)s.role).name);
            if (presetEngine(it) != core::unit::Cathode) s.sub.add("  ").add(engineName(presetEngine(it)));   // (CATHODE's go unmarked)
            for (int k = 0; k < kSounds; ++k)
                if (ui.browseLoaded(k) == it && !samplerOf(pj, k)) { s.tag.add(s.tag.empty() ? "ON L" : " L").num(k + 1); s.on = true; }
        }
        s.col = roleColour(s.role);
        return true;
    };
    constexpr int kBig = 196, kBigX = 296, kBigY = 92, kSide = 3, kDiscR = 92, kDiscX = kBigX + kBig + 30;
    static constexpr int kW[kSide] = {120, 100, 84}, kGap[kSide] = {18, 12, 10}, kShade[kSide] = {200, 150, 110};
    // the far ones first, so the near ones lie over them
    for (int k = kSide - 1; k >= 0; --k) {
        for (int side = -1; side <= 1; side += 2) {
            const int idx = sel + side * (k + 1);
            if (idx < 0 || idx >= n) continue;
            int x = side < 0 ? kBigX : kDiscX + kDiscR + 26;   // right of the big sleeve: past its record
            for (int j = 0; j <= k; ++j) x += side < 0 ? -(kGap[j] + kW[j]) : (j ? kGap[j] + kW[j - 1] : kGap[0] - 18);
            Sleeve s;
            if (!sleeveOf(idx, s)) continue;
            drawSleeve(cv, x, kBigY + kBig / 2 - kW[k] / 2, kW[k], s, kShade[k]);
            if (s.on) cv.fill(x + kW[k] / 2 - 4, kBigY + kBig / 2 + kW[k] / 2 + 8, 8, 8, kGood, 255, 4);
        }
    }
    Sleeve s;
    if (n > 0 && sleeveOf(sel, s)) {
        drawDisc(cv, kDiscX, kBigY + kBig / 2, kDiscR, s.col, s.on && f.tp.playing && f.tp.shownStep >= 0 ? f.tp.shownStep / 2 : -1);
        drawSleeve(cv, kBigX, kBigY, kBig, s, 255);
        cv.text(F::kDisplay700_22, kWidth / 2, 304, s.name, kInk, Align::Center, kLs02);
        Text sub;
        sub.add(s.sub.c_str());
        upper(sub);
        cv.text(F::kMono400_16, kWidth / 2, 334, sub.c_str(), kDim, Align::Center, kLs04);
        if (!s.tag.empty()) {
            const int tw = Canvas::measure(F::kDisplay600_16, s.tag.c_str(), kLs06) + 20;
            cv.fill(kBigX + kBig - tw + 8, kBigY - 10, tw, 26, s.on ? kGood : acc, 255, 3);
            cv.text(F::kDisplay600_16, kBigX + kBig - tw / 2 + 8, kBigY - 8, s.tag.c_str(), kDark, Align::Center, kLs06);
        }
    }
    if (n <= 0) {   // never a blank page: what is missing, and the knob that helps
        Text why, todo;
        ui.browseEmpty(why, todo);
        cv.text(F::kDisplay700_22, kWidth / 2, 176, why.c_str(), kInk, Align::Center, kLs02);
        cv.text(F::kMono400_16, kWidth / 2, 210, todo.c_str(), kDim, Align::Center, kLs04);
    }
    // the crate's tabs: every item, in its colour; the cursor's tall
    constexpr int kTabsX = 80, kTabsW = kWidth - 2 * kTabsX, kTabsY = 380, kTabH = 14;
    const int per = n > 0 ? kTabsW / n : 1, shown = n < kTabsW / 2 ? n : kTabsW / 2, tabW = per > 16 ? 14 : per > 3 ? per - 2 : 1;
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

}  // namespace gfx::page
