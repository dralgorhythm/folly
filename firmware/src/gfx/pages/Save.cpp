#include "gfx/pages/Page.h"
#include "app/OldAmp.h"
#include "gfx/pages/Sleeve.h"

namespace gfx::page {

// SAVE PRESET: the sleeve it is about to press (its role's colour and picture; the print follows the name as it is typed, so each name its
// own sleeve, as BROWSE will show it) and its label: what it saves as, the name in type, the role, voices, lane and effects.
void drawSave(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const int part = ui.part();
    cv.text(F::kDisplay700_22, 32, 99, "SAVE PRESET", acc, Align::Left, 35);
    const char* name = ui.saveName();
    Sleeve s;
    s.role = ui.saveCategory();
    s.col = roleColour(s.role);
    uint32_t h = 2166136261u;
    for (int i = 0; i < 20 && name[i]; ++i) h = (h ^ (uint8_t)name[i]) * 16777619u;   // count-ok: the name's twenty places
    s.seed = (uint16_t)(h ^ (h >> 16));
    constexpr int kSw = 220, kSx = 44, kSy = 146;
    drawDisc(cv, kSx + kSw + 4, kSy + kSw / 2, 100, s.col, f.tp.through(cap::kStepsPerBar));   // (the lane's own sound: it plays)
    drawSleeve(cv, kSx, kSy, kSw, s, 255);
    // the label
    const int lx = 404, ly = 146, lw = 524, lh = 214;
    cv.fill(lx + 4, ly + 5, lw, lh, 0x000000, 110, 4);
    cv.fill(lx, ly, lw, lh, kCardInk, 255, 4);
    cv.fill(lx + 3, ly + 3, lw - 6, lh - 6, kCardStock, 255, 2);
    cv.fill(lx + 6, ly + 6, lw - 12, 30, s.col, 255, 1);
    Text a, b, c;
    const int id = ui.saveTargetId();
    if (ui.saveReplaces()) a.add("REPLACES ").add(presetName(ui.saveSource())).add(" ID ").num(ui.saveSource());
    else if (id >= 0) a.add("NEW PRESET" GLYPH_DOT "ID ").num(id);
    else a.add("NO ROOM FOR A NEW PRESET");
    cv.text(F::kDisplay600_16, lx + 18, ly + 12, a.c_str(), kCardInk, Align::Left, kLs06);
    // the name: twenty places in type, the cursor's a block
    const int cw = Canvas::measure(F::kMono600_18, "M", 0) + 6, nx = lx + (lw - 20 * cw) / 2, ny = ly + 62;
    for (int i = 0; i < 20; ++i) {   // count-ok: the name's twenty places
        const int x = nx + i * cw;
        const bool cur = i == ui.saveCursor();
        if (cur) cv.fill(x - 2, ny - 6, cw, 36, acc, 255, 3);
        else cv.fill(x + 2, ny + 27, cw - 8, 2, kCardShade);
        char ch[2] = {name[i] ? name[i] : ' ', 0};
        if (ch[0] != ' ') cv.text(F::kMono600_18, x + 1, ny, ch, cur ? kDark : kCardInk, Align::Left, 0);
    }
    cv.fill(lx + lw / 2 - 30, ly + 116, 60, 2, kCardLine);
    b.add("ROLE ").add(roleDesc((uint8_t)ui.saveCategory()).name).add("   VOICES ").num(pj.sounds[part].voices).add("   LANE ").num(part + 1);
    c.add("EFFECTS");
    bool any = false;
    static const char* const kSendName[3] = {"DELAY", "REVERB", "CHORUS"};   // count-ok: the three effects a lane sends to
    for (int e = 0; e < 3; ++e)   // count-ok: the three sends
        if (app::sendOf(pj, part, e) > 0) { c.ch(' ').add(kSendName[e]); any = true; }
    if (pj.fx.amp[part][0] != 0 || app::soundsAmp(pj.sounds[part].slots) >= 0) { c.add(" AMP"); any = true; }
    if (!any) c.add(" NONE");
    cv.text(F::kMono400_16, lx + lw / 2, ly + 134, b.c_str(), kCardLine, Align::Center, 0, lw - 40);
    cv.text(F::kMono400_16, lx + lw / 2, ly + 160, c.c_str(), kCardLine, Align::Center, 0, lw - 40);
    cv.text(F::kMono400_16, 56, 404, "CURSOR AND CHARACTER EDIT THE NAME (KEYS AROUND " GLYPH_OK " TOO)   " GLYPH_OK " SAVES   L CANCELS", kDim, Align::Left, 0, 848);
}

}  // namespace gfx::page
