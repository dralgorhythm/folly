#include "gfx/pages/FxPicture.h"

namespace gfx::page {

namespace {
constexpr int kFadeY = 228, kFadeH = 140, kFoot = kFadeY + kFadeH;   // a fader's track
int faderAt(float tenths) { return clampi(jr((tenths + 600.0f) / 660.0f * kFadeH), 0, kFadeH); }   // 0.1 dB, -60 (off) to +6: the fader and what sounds share it
constexpr int kMasterW = 80;   // the whole mix, right of the lanes
constexpr int kColW = (kWidth - kMasterW) / kSounds;

// What the whole mix does to every lane, from the bottom row: MAIN lifts and sinks what sounds, COMP is a press over all of it that comes down, holds
// the loud under it and draws the quiet up to it, PUNCH is a hit's front (+ sharpens it, - rounds it), WIDTH how far from the middle a lane stands.
struct Whole {
    float main, comp, punch, wide;
    float at;    // the press, over the foot
    int press;   // ... in whole pixels
    Whole(const Ui& ui, const UiFrameState& f) : main(f.cells[4].bar), comp(f.cells[5].bar), punch(f.cells[6].bar * 2.0f - 1.0f), wide(mixWidth(ui.project().fx.punch[kPunchWidth])) {
        if (punchAmount(ui.project().fx.punch[kPunchAmount]) == 0) punch = 0.0f;
        at = kFadeH * (1.0f - 0.5f * comp);
        press = (int)at;
    }
    int sounds(float level) const {   // how high a lane that puts out `level` (of full scale) stands after all that
        if (level <= 0.0f || main <= 0.0f) return 0;
        const int h = faderAt(200.0f * log10f(level * main));
        return h > 0 ? clampi(h + jr((at - (float)h) * comp * 0.8f), 0, press) : 0;
    }
};

constexpr float kPoint = 44.0f;   // how tall PUNCH at its most sharpens a bar
// A bar on the foot, its top the front of a hit as PUNCH has it: a point, or a dome over a wider bar
void drawBar(Canvas& cv, int cx, int w, int h, float punch, uint32_t c, int alpha = 255) {
    constexpr int kWidest = 32;
    if (punch < 0.0f) w += 2 * jr(-4.0f * punch);
    if (h <= 0) return;
    if (punch <= 0.0f) { cv.fill(cx - w / 2, kFoot - h, w, h, c, alpha, clampi(3 + jr(-13.0f * punch), 0, h / 2)); return; }
    int16_t ys[kWidest];
    const float slope = kPoint * punch / (float)(w / 2);
    for (int i = 0; i < w; ++i) ys[i] = (int16_t)(kFoot - clampi(h - jr(slope * fabsf((float)i - (float)(w - 1) * 0.5f)), 1, h));
    cv.curve(cx - w / 2, ys, w, 1, c, kFoot, c, alpha);
}

// The whole mix: the lanes heard, side by side in their colours, as far apart as WIDTH sets them (one on the other at mono), as tall as their faders
// times MAIN, and the quiet ones raised to the loudest by COMP. Playing, each is lit as high as it sounds. PUNCH's curve is under them.
void drawMaster(Canvas& cv, const Ui& ui, const UiFrameState& f, const Whole& whole, uint32_t acc) {
    constexpr int kMost = kMasterW - 16, kBar = 7;
    const Project& pj = ui.project();
    const int x0 = kWidth - kMasterW, cx = x0 + kMasterW / 2;
    cv.fill(x0, kMainTop, kMasterW, kMainH, kBox);
    cv.fill(x0, kMainTop, 1, kMainH, kLine);
    cv.text(F::kDisplay700_22, cx, 135, "MIX", acc, Align::Center);
    cv.fill(cx - kMost / 2, kFadeY, kMost, kFadeH, kStepOff, 255, 3);
    const float main = whole.main, comp = whole.comp, wide = whole.wide * 0.5f;   // (WIDTH is 1 as it was, 2 at its widest)
    int lanes[kSounds], n = 0, most = 0;
    bool sounds = false;
    for (int i = 0; i < kSounds; ++i) {
        if (!ui.laneHeard(i) || !lanePlays(pj, i)) continue;
        lanes[n++] = i;
        const int h = faderAt((float)pj.sounds[i].colour[engines::colour::LEVEL]);
        if (h > most) most = h;
        sounds = sounds || f.level[i] > 0.0f;
    }
    auto tall = [&](int h) { return clampi(jr(((float)h + (float)(most - h) * comp) * main), 0, whole.press); };
    const float pitch = n > 1 ? (float)(kMost - kBar) / (float)(n - 1) * wide : 0.0f;
    for (int k = 0; k < n; ++k) {   // from the outside in, so mono shows the middle one
        const int j = k & 1 ? n - 1 - k / 2 : k / 2, i = lanes[j];
        const int at = cx + jr(((float)j - (float)(n - 1) * 0.5f) * pitch) - kBar / 2;
        const int h = tall(faderAt((float)pj.sounds[i].colour[engines::colour::LEVEL]));
        cv.fill(at, kFoot - h, kBar, h, sounds ? mix(kPartHex[i], kStepOff, 90) : kPartHex[i], 255, 2);
        if (!sounds || f.level[i] <= 0.0f) continue;
        const int now = whole.sounds(f.level[i]);
        cv.fill(at, kFoot - now, kBar, now, kPartHex[i], 255, 2);
    }
    drawEffect(cv, ui, f, FX_PUNCH, {cx - kMost / 2, 380, kMost, 60}, acc);
}
}  // namespace

// MIX: the sounds side by side, each on its own piece of floor. A column: the lane and whether it is heard, its sound, and a bar as tall as its fader
// that stands where PAN and WIDTH put it, lit as high as it sounds now. The send to DELAY stands beside it as echoes, the one to REVERB is the light on the
// floor round its foot. Past the ten, the whole mix. (What a sound costs is on no page: D-n by the transport says when the CPU gives things up.)
void drawMixer(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    if (ui.mixPages().page() != MixPages::Theatre) { drawMixPage(cv, ui, f); return; }
    const Project& pj = ui.project();
    const Whole whole(ui, f);
    constexpr int kPadX = 6, kBarW = 24, kReach = kColW / 2 - 14, kFloor = 12;   // (the floor's light: art rows over and under the foot)
    bool sounds = false;
    for (float l : f.level) sounds = sounds || l > 0.0f;
    const auto part = [&](int i, int at) { return (float)clampi(pj.sounds[i].colour[at], 0, 1000) * 0.001f; };
    const auto colour = [&](int i) { return ui.laneHeard(i) ? kPartHex[i] : mix(kPartHex[i], kScreenBg, kOpacity75); };
    const auto stands = [&](int i) { return i * kColW + kColW / 2 + clampi(jr((float)pj.sounds[i].colour[engines::colour::PAN] * 0.001f * whole.wide * kReach), -kReach, kReach); };
    const float room = 0.7f + 0.3f * whole.wide;
    for (int i = 0; i < kSounds; ++i) {   // the floor first, under every bar: a room's light spreads past its lane, wider, deeper and brighter with REVERB, and with WIDTH and the sound in it
        const float sent = part(i, engines::colour::REVERB), hall = sent * (1.6f - 0.6f * sent), struck = (float)whole.sounds(f.level[i]) / kFadeH;
        const float tall = 3.0f + (float)(kFloor - 3) * hall * (0.8f + 0.2f * struck);
        for (int r = -kFloor; r <= kFloor; ++r) {
            const float up = (float)r / tall;
            if (up * up >= 1.0f) continue;
            const int half = jr((16.0f + 44.0f * hall) * room * sqrtf(1.0f - up * up));
            cv.fill(stands(i) - half, kFoot + r * 3, 2 * half, 3, colour(i), jr(28.0f + hall * (90.0f + 90.0f * struck)));
        }
    }
    for (int i = 0; i < kSounds; ++i) {
        const Sound& p = pj.sounds[i];
        const bool smp = samplerOf(pj, i);
        const bool idle = !lanePlays(pj, i);
        const int level = p.colour[engines::colour::LEVEL];   // COLOUR LEVEL, 0.1 dB (-60 dB is off)
        const uint32_t pc = colour(i);
        const int x0 = i * kColW, x = x0 + kPadX;
        if (i) cv.fill(x0, kMainTop, 1, kMainH, kLine);
        if (i == ui.part() || f.group >> i & 1) cv.fill(x0 + 1, kMainTop, kColW - 1, i == ui.part() ? 5 : 2, pc);   // (thin: held with it, and turned with it)
        Str<4> no;
        no.num(i + 1);
        const int hw = cv.text(F::kDisplay700_22, x, 135, no.c_str(), pc, Align::Left, i < 9 ? 35 : 0);   // (10 and MUTE just fit)
        const bool solo = ui.soloed(i);
        const bool flips = f.wait.mutes >> i & 1;
        if (flips) waitMark(cv, f.wait, x0 + 4, 133, kColW - 8, 30, 5);
        cv.text(F::kDisplay600_16, x + hw + (i < 9 ? 6 : 2), 140, solo ? "SOLO" : ui.muted(i) || flips ? "MUTE" : smp ? "SMP" : "SYN", solo ? kGood : flips ? kAmber : ui.muted(i) ? kWarn : kDim, Align::Left, i < 9 ? kLs04 : 0);
        Text name;
        if (idle) name.add("silent");
        else if (smp) sampleName(name, ui, i);
        else name.add(soundName(p.engine, p.preset, p.role));
        wrapText(cv, F::kDisplay600_16, x0 + 4, 166, kColW - 6, 18, 2, name.c_str(), kDim, Align::Left);   // (CLOSED HAT and RIM SHOT take two lines)
        const int pan = p.colour[engines::colour::PAN] / 10, mid = x0 + kColW / 2, cx = stands(i);
        const float echo = part(i, engines::colour::DELAY);
        const int fh = faderAt((float)level), now = whole.sounds(f.level[i]);
        cv.pushClip(x0 + 1, kMainTop, kColW - 1, kMainH);
        for (int e = 1; e <= 3 && echo > 0.0f; ++e)   // count-ok: three echoes a side, each lower and fainter
            for (int way = -1; way <= 1; way += 2) {
                const float fades = 1.0f - 0.18f * (float)e;
                const int h = jr((float)(sounds ? now + (fh - now) / 4 : fh) * fades * (0.3f + 0.7f * echo));
                cv.fill(cx + way * (6 + 10 * e) - 4, kFoot - h, 9, h, pc, jr((80.0f + 160.0f * echo) * fades), 2);
            }
        const int src = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1), duck = i == src ? 0 : p.colour[engines::colour::DUCK];
        int high = fh, low = 0;
        if (duck > 0) {   // DUCK pushes the fader down at each of its source's hits and lets it back up: a mark at how far, the shadow it leaves. By DUCK's own
            // share of the height, not in the fader's dB, where a usual pump is a few pixels
            const float deep = (float)duck * 0.001f, most = deep * (float)fxReal(fxDef(FX_COMP, kFxDuckDepth), pj.fx.comp[kFxDuckDepth]) * 0.01f;
            high = jr((float)fh * (1.0f - deep * f.duck));
            low = jr((float)fh * (1.0f - most));
            drawBar(cv, cx, kBarW, fh, whole.punch, mix(pc, kStepOff, 80));
        }
        drawBar(cv, cx, kBarW, high, whole.punch, sounds ? mix(pc, kStepOff, 110) : pc);
        drawBar(cv, cx, kBarW, now, whole.punch, pc);
        if (const int half = whole.punch > 0.0f ? clampi(jr((float)(fh - low) * kBarW / (2.0f * kPoint * whole.punch)), 2, kBarW / 2) : kBarW / 2; low) cv.fill(cx - half, kFoot - low - 1, 2 * half, 2, kPartHex[src]);   // in the colour of the lane that pushes
        cv.popClip();
        Str<8> db, side;
        if (level <= -600) db.add("OFF"); else db.fixed(level / 10.0, level > -100 ? 1 : 0);   // (a column holds four characters)
        cv.text(F::kMono600_18, mid, 205, db.c_str(), kInk, Align::Center, kLsVal * 2);
        if (pan) side.ch(pan < 0 ? 'L' : 'R').num(pan < 0 ? -pan : pan);
        else side.ch('C');
        cv.text(F::kMono400_16, mid, 414, side.c_str(), kDim, Align::Center);
    }
    drawMaster(cv, ui, f, whole, acc);
    if (whole.comp > 0.0f) {   // the press, across every lane
        const int y = kFoot - whole.press;
        cv.fill(0, kFadeY, kWidth, y - kFadeY, acc, 14 + jr(34.0f * whole.comp));
        cv.fill(0, y - 3, kWidth, 3, acc);
        cv.fill(0, y - 4, kWidth, 1, acc, jr(255.0f * (whole.at - (float)whole.press)));   // (so that it moves with every click)
    }
}

}  // namespace gfx::page
