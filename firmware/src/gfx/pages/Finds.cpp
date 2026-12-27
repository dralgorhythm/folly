#include "core/PictureId.h"
#include "gfx/pages/FindsPlace.h"

// FINDS, INFO's third face (app/Finds.h, app/modes/FindsMode.h): a place at dusk, and in it what the player has turned up. What has not turned up yet is
// there as a shape a step darker than what is behind it; the one FIND has picked has an outline, and the plate beside the knobs says how to find it.
//   PLACE   the shore, then the places
//   FIND    the thing: its hint, or the song it was found in
//   1 to 8  the things, in the order of the lamps: a press moves one. On the shore: 1 to 4 open a place
#include "gfx/KnockFace.h"
#include "views/WorldView.h"

namespace gfx::page {

using art::kPx;
using scenes::nearest;

namespace {

constexpr const FindScene* kPlaces[] = {&kFindsBeach, &kFindsVillage, &kFindsWoods, &kFindsLake};   // in the order of app::FindPlace
static_assert(sizeof(kPlaces) / sizeof(kPlaces[0]) == (size_t)FindPlace::Count, "a scene for each place");

int placeOf(const Ui& ui) { return (int)kFindRows[ui.findsPage().picked()].place; }

}  // namespace

const Look& Thing::look() const { return in.looks[i]; }

int wanders(float at, float far, bool& back) {
    const float u = at - floorf(at / (2.0f * far)) * 2.0f * far;
    back = u > far;
    return nearest(back ? 2.0f * far - u : u);
}

void glow(Canvas& cv, float cx, float cy, float rx, float ry, uint32_t c, float strong) {
    for (const float q : {1.0f, 0.62f, 0.32f}) {
        const float h = ry * q;
        for (int y = (int)floorf(cy - h); y <= (int)(cy + h); ++y) {
            const float dy = ((float)y + 0.5f - cy) / h, in = 1.0f - dy * dy;
            if (in <= 0.0f) continue;
            const int w = nearest(rx * q * sqrtf(in));
            if (w > 0) cv.fill((nearest(cx) - w) * kPx, y * kPx, 2 * w * kPx, kPx, c, nearest(strong * 0.36f * 255.0f));
        }
    }
}

void put(const Thing& a, const Figure& f, int x, int y, uint32_t c, int alpha, int flip) { a.cv.figure(x, y, f.w, f.h, a.sheet, f.x, f.y, c, c, flip, alpha); }

void ink(const Thing& a, const Pose& p, Spot off) {
    a.cv.figure(p.x * kPx + off.x, p.y * kPx + off.y, p.ink.w, p.ink.h, a.sheet, p.ink.x, p.ink.y, a.look().own, a.look().ownLit, a.s.flip, nearest(255.0f * a.g));
}

void missing(const Thing& a, uint32_t poses) {
    constexpr uint32_t kPale = 0xd0d8e8;
    constexpr int kPaleA = 26, kLineA = 235;
    const Look& l = a.look();
    for (const Pose* p = l.poses; poses; ++p, poses >>= 1) {
        if (!(poses & 1)) continue;
        put(a, p->flat, p->x * kPx, p->y * kPx, a.in.unfound, a.in.unfoundA);
        if (a.picked) put(a, p->flat, p->x * kPx, p->y * kPx, kPale, kPaleA);
    }
    if (a.picked) put(a, l.outline.f, l.outline.x * kPx, l.outline.y * kPx, kFindHalo, kLineA);
}

void shadow(const Thing& a) {
    const Part& p = a.look().shadow;
    if (p.f.w) put(a, p.f, p.x * kPx + a.s.off.x, p.y * kPx + a.s.off.y, a.in.shade, nearest((float)a.in.shadeA * a.g), a.s.flip);
}

void stands(const Thing& a) {
    const int x = a.s.pose.x * kPx + a.s.off.x, y = a.s.pose.y * kPx + a.s.off.y;
    if (a.picked && a.g >= 1.0f)
        for (const int d : {-kPx, kPx}) { put(a, a.s.pose.flat, x + d, y, kFindHalo, 255, a.s.flip); put(a, a.s.pose.flat, x, y + d, kFindHalo, 255, a.s.flip); }
    ink(a, a.s.pose, a.s.off);
}

void hangs(const Thing& a, const Pose& p, float swing, float far, float curl, bool rim) {
    constexpr int kRows = 2;
    if (!rim && a.picked && a.g >= 1.0f) hangs(a, p, swing, far, curl, true);
    for (int y = 0; y < p.ink.h; y += kRows) {
        const int h = p.ink.h - y < 2 * kRows ? p.ink.h - y : kRows;   // (the last strip takes the odd row)
        const float u = (float)(y + h) / (float)p.ink.h;
        const int off = nearest(far * u * sinf(swing - curl * u));
        if (!rim) ink(a, {{p.ink.x, (int16_t)(p.ink.y + y), p.ink.w, (int16_t)h}, {}, p.x, (int16_t)(p.y + y)}, {off, 0});
        else {
            const Figure strip{p.flat.x, (int16_t)(p.flat.y + y), p.flat.w, (int16_t)h};
            for (const Spot d : {Spot{-kPx, 0}, {kPx, 0}, {0, kPx}}) put(a, strip, p.x * kPx + off + d.x, (p.y + y) * kPx + d.y, kFindHalo, 255);
        }
        if (h > kRows) break;
    }
}

const Backdrop* findsBackdrop(const Ui& ui) {
    if (ui.findsPage().onPorch()) return views::backdropOf(core::unit::Porch);
    if (!ui.findsPage().onShore()) return views::backdropOf(kPlaces[placeOf(ui)]->art);
    int n = 0;
    for (int p = 0; p < (int)FindPlace::Count; ++p) n += ui.finds().foundIn((FindPlace)p);
    return evening(views::backdropOf(core::unit::Evening), n * kEveningSteps / kShoreLights);
}

static void shore(Canvas& cv, const Ui& ui) {
    ShoreScene s;
    s.cast = views::backdropOf(core::unit::Evening + kCast);
    s.ms = ui.nowMs();
    s.picked = ui.findsPage().picked();
    for (int i = 0; i < kFinds; ++i) {
        s.found |= (uint32_t)ui.finds().found(i) << i;
        s.fresh[i] = ui.findsPage().fresh(i, s.ms);
    }
    drawShore(cv, s);
}

void drawFinds(Canvas& cv, const Ui& ui, uint32_t acc) {
    const FindsMode& page = ui.findsPage();
    const int picked = page.picked(), place = placeOf(ui), first = place * kFindsAPlace;
    const uint32_t now = ui.nowMs();
    const FindScene& in = *kPlaces[place];
    if (page.onPorch()) {
        PorchScene s;
        ui.porchScene(s);
        s.cast = views::backdropOf(core::unit::Porch + kCast);
        drawPorch(cv, s);
        return;
    }
    if (ui.lastEvening()) {
        KnockScene s;
        ui.knockScene(s);
        s.cast = views::backdropOf(core::unit::Evening + kCast);
        drawKnock(cv, s);
        return;
    }
    if (page.onShore()) shore(cv, ui);
    else if (const Backdrop* const sheet = views::backdropOf(in.art + kCast)) {
        constexpr uint32_t kShimmer = 0xd08478;
        glints(cv, in.glint, kGlints, (float)(now % 628319u) * 0.001f, 0, kShimmer, kShimmer);
        uint8_t there = 0;
        for (int i = 0; i < kFindsAPlace; ++i) there = (uint8_t)(there | ui.finds().found(first + i) << i);
        for (const bool standing : {false, true})
            for (int k = 0; k < kFindsAPlace; ++k) {
                const int i = in.backToFront[k], row = first + i;
                const bool found = there >> i & 1;
                if (standing && !found) continue;
                Thing a{cv, *sheet, in, i, there, row == picked, found ? page.clockOf(row, now) : 0.0f, found ? page.shown(row, now) : 1.0f, {in.looks[i].poses[0], {0, 0}, 0}};
                if (found) a.s = in.seen(a);
                (standing ? in.stands : found ? in.around : in.missing)(a);
            }
    }
    // the plate: how to find it, and where; or the song it turned up in
    const FindRow& row = kFindRows[picked];
    const int x = capX(2), w = capX(3) + kCapW - x;   // count-ok: where the third and fourth knobs' capsules would be
    capsule(cv, x, kCapTopY, w, kCapH);
    cv.text(F::kMono400_16, x + 12, kCapTopY + 6, row.hint, kCapInk);
    Text where;
    const bool got = ui.finds().found(picked);
    if (got) where.add("FOUND IN ").add(ui.finds().song(picked));
    else if (row.page) where.add("ON ").add(row.page);
    else where.add("ANY PAGE");
    cv.text(F::kDisplay600_16, x + 12, kCapTopY + 26, where.c_str(), got ? kFindHalo : kCapMute, Align::Left, kLs04, w - 24);
    (void)acc;
}

void findLamp(Canvas& cv, const Ui& ui, int key, int cx, int cy, uint32_t acc) {
    constexpr int kSize = 12, kLit = 26;
    const bool boats = ui.onCredits();   // CREDITS: a boat, and whether it is out
    if (!boats && ui.findsPage().onShore()) {   // a place: a ring, a dot in it once something is found there, full with all eight
        const int n = ui.finds().foundIn((FindPlace)key);
        if (key == placeOf(ui)) cv.fill(cx - kLit / 2, kPillY + 3, kLit, kPillH - 6, mix(acc, 0x100d0a, 60), 255, 4);
        if (n < kFindsAPlace) cv.stroke(cx - kSize / 2, cy - kSize / 2, kSize, kSize, 2, n ? kFindHalo : kCapMute, false, n ? 255 : 150, kSize / 2);
        const int dot = n == kFindsAPlace ? kSize : n ? kSize / 2 : 0;
        if (dot) cv.fill(cx - dot / 2, cy - dot / 2, dot, dot, kFindHalo, 255, dot / 2);
        return;
    }
    const int i = placeOf(ui) * kFindsAPlace + key;
    if (boats ? key == ui.credits().who() : i == ui.findsPage().picked()) cv.fill(cx - kLit / 2, kPillY + 3, kLit, kPillH - 6, mix(acc, 0x100d0a, 60), 255, 4);
    if (boats ? ui.credits().out(key) : ui.finds().found(i)) cv.fill(cx - kSize / 2, cy - kSize / 2, kSize, kSize, kFindHalo, 255, kSize / 2);
    else cv.stroke(cx - kSize / 2, cy - kSize / 2, kSize, kSize, 2, kCapMute, false, 150, kSize / 2);
}

}  // namespace gfx::page
