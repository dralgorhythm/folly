#include "gfx/pages/Page.h"

namespace gfx::page {

namespace {
constexpr int kFadeY = 208, kFadeH = 145;   // a fader's track
int faderAt(float tenths) { return clampi(jr((tenths + 600.0f) / 660.0f * kFadeH), 0, kFadeH); }   // 0.1 dB, -60 (off) to +6: the fader and its meter share it
}  // namespace

// MIX: the sounds side by side. A column: the lane and whether it is heard, its sound, the fader with what comes out of it now beside it, PAN, and
// how much goes to each send. (What a sound costs is on no page: D-n by the transport says when the CPU gives things up.)
void drawMixer(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    constexpr int kColW = kWidth / kSounds, kInW = kColW - 20;
    for (int i = 0; i < kSounds; ++i) {
        const Sound& p = pj.sounds[i];
        const bool smp = samplerOf(pj, i), heard = ui.laneHeard(i);
        const bool idle = !lanePlays(pj, i);
        const int level = p.colour[engines::colour::LEVEL];   // COLOUR LEVEL, 0.1 dB (-60 dB is off)
        const uint32_t pc = heard ? kPartHex[i] : mix(kPartHex[i], kScreenBg, 100);
        const int x0 = i * kColW, x = x0 + 11;
        if (i) cv.fill(x0, kMainTop, 1, kMainH, kLine);
        if (i == ui.part() || f.group >> i & 1) cv.fill(x0 + 1, kMainTop, kColW - 1, i == ui.part() ? 5 : 2, pc);   // (thin: held with it, and turned with it)
        Str<4> no;
        no.num(i + 1);
        const int hw = cv.text(F::kDisplay700_22, x, 135, no.c_str(), pc, Align::Left, 35);
        const bool solo = ui.soloed(i);
        const bool flips = f.wait.mutes >> i & 1;
        if (flips) waitMark(cv, f.wait, x0 + 4, 133, kColW - 8, 30, 5);
        cv.text(F::kDisplay600_16, x + hw + (i < 9 ? 6 : 2), 140, solo ? "SOLO" : ui.muted(i) || flips ? "MUTE" : smp ? "SMP" : "SYN", solo ? kGood : flips ? kAmber : ui.muted(i) ? kWarn : kDim, Align::Left, kLs04);
        Text name;
        if (idle) name.add("silent");
        else if (smp) sampleName(name, ui, i);
        else name.add(soundName(p.engine, p.preset, p.role));
        wrapText(cv, F::kMono400_16, x, 166, kInW, 18, 2, name.c_str(), kDim, Align::Left);   // (CLOSED HAT and RIM SHOT take two lines)
        cv.fill(x, kFadeY, 22, kFadeH, kStepOff, 255, 3);
        const int fh = faderAt((float)level);
        const int src = clampi(pj.fx.comp[kFxDuckSource], 0, kLanes - 1), duck = i == src ? 0 : p.colour[engines::colour::DUCK];
        if (duck > 0) {   // DUCK pushes the fader down at each of its source's hits and lets it back up: a mark at how far, the shadow it leaves. By DUCK's own
            // share of the height, not in the fader's dB, where a usual pump is a few pixels
            const float deep = (float)duck * 0.001f, most = deep * (float)fxReal(fxDef(FX_COMP, kFxDuckDepth), pj.fx.comp[kFxDuckDepth]) * 0.01f;
            const int now = jr((float)fh * (1.0f - deep * f.duck)), low = jr((float)fh * (1.0f - most));
            cv.fill(x, kFadeY + kFadeH - fh, 22, fh, mix(pc, kStepOff, 80), 255, 3);
            cv.fill(x, kFadeY + kFadeH - now, 22, now, pc, 255, 3);
            cv.fill(x, kFadeY + kFadeH - low - 1, 22, 2, kPartHex[src]);   // in the colour of the lane that pushes
        } else {
            cv.fill(x, kFadeY + kFadeH - fh, 22, fh, pc, 255, 3);
        }
        cv.fill(x + 25, kFadeY, 6, kFadeH, kMeterBg, 255, 2);
        const int mh = f.level[i] > 0.0f ? faderAt(200.0f * log10f(f.level[i])) : 0;
        cv.fill(x + 25, kFadeY + kFadeH - mh, 6, mh, kWhite, 255, 2);
        Str<8> db, pan;
        if (level <= -600) db.add("OFF"); else db.fixed(level / 10.0, level > -100 ? 1 : 0);   // (a column holds four characters)
        cv.text(F::kMono600_18, x + 36, kFadeY, db.c_str(), kInk);
        const int at = p.colour[engines::colour::PAN] / 10;
        if (at) pan.ch(at < 0 ? 'L' : 'R').num(at < 0 ? -at : at);
        else pan.ch('C');
        cv.text(F::kMono400_16, x + 36, kFadeY + 24, pan.c_str(), kDim);
        const int sends[] = {p.colour[engines::colour::DELAY], p.colour[engines::colour::REVERB]};   // A and B, by the first letter of what the slots hold, as the knobs above name them
        for (int s = 0; s < (int)(sizeof(sends) / sizeof(sends[0])); ++s) {
            const int y = 368 + s * 26, bx = x + 16, bw = kInW - 16;
            const char name[] = {sendName(pj, s)[0], 0};
            cv.text(F::kMono400_16, x, y - 2, name, kDim);
            cv.fill(bx, y + 4, bw, 8, kMeterBg, 255, 3);
            cv.fill(bx, y + 4, bw * clampi(sends[s], 0, 1000) / 1000, 8, pc, 255, 3);
        }
    }
}

}  // namespace gfx::page
