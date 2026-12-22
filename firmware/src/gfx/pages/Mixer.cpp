#include "gfx/pages/Page.h"

namespace gfx::page {

// MIX: the sounds side by side
void drawMixer(Canvas& cv, const Ui& ui, const UiFrameState& f, uint32_t acc) {
    const Project& pj = ui.project();
    const Ladder& lad = ui.ladder();
    const int lvl = f.degradeLevel;
    static const char* const kPrioLow[] = {"low", "mid", "high", "keep"};
    {   // one view since L11: the sounds' levels, voices and cost (the voices, priority and CPU views left the device)
        constexpr int kColW = kWidth / kSounds, kInW = kColW - 20;
        for (int i = 0; i < kSounds; ++i) {
            const Sound& p = pj.sounds[i];
            const bool smp = samplerOf(pj, i);
            const bool idle = (pj.idle >> i) & 1;
            const int level = p.colour[engines::colour::LEVEL];   // COLOUR LEVEL, 0.1 dB (-60 dB is off)
            const uint32_t pc = kPartHex[i];
            const int x0 = i * kColW, x = x0 + 11;
            if (i) cv.fill(x0, kMainTop, 1, kMainH, kLine);
            if (i == ui.part()) cv.fill(x0 + 1, kMainTop, kColW - 1, 4, pc);
            Str<4> no;
            no.num(i + 1);
            const int hw = cv.text(F::kDisplay700_22, x, 135, no.c_str(), pc, Align::Left, 35);
            cv.text(F::kDisplay600_16, x + hw + 6, 140, smp ? "SMP" : "SYN", kDim, Align::Left, kLs04);
            cv.text(F::kMono400_16, x, 173, idle ? "silent" : smp ? "samples" : soundName(p.engine, p.preset, p.role), kDim, Align::Left, 0, kInW);
            cv.fill(x, 208, 22, 145, kStepOff, 255, 3);
            const int fh = jr((level + 600) / 660.0 * 145);
            cv.fill(x, 353 - fh, 22, fh, pc, 255, 3);
            {   // the level in dB beside the fader, the priority under it
                Str<8> n;
                if (level <= -600) n.add("OFF"); else n.fixed(level / 10.0, 1);
                cv.text(F::kMono600_18, x + 32, 208, n.c_str(), kInk);
                cv.text(F::kMono400_16, x + 32, 232, kPrioLow[p.priority], kDim);
            }
            const int act = f.voices[i];
            const int slots = smp ? 8 : 5, vw = kInW / slots;
            for (int v = 0; v < slots; ++v) {
                const int vx = x + v * vw;
                if (v < p.voices) cv.fill(vx, 365, vw - 3, 16, v < act ? kWhite : pc, 255, 3);
                else cv.fill(vx, 365, vw - 3, 16, kMeterBg, 255, 3);
            }
            // "2 x 1.00 = 2.00 · lanes 1 2 3", and the degraded figures in red when the CPU gives things up
            const float unit = cost::voiceUnit(partDesc(pj, i), kFwCost), pc2 = partCost(pj, i);
            Text a, b;
            a.num(p.voices).add("x").fixed(unit, 2);
            if (pj.fx.amp[i][0] > 0) a.ch('+').fixed(cost::ampCost((uint8_t)pj.fx.amp[i][0]), 2);
            a.add(" =").fixed(pc2, 2);
            if (lvl > 0) {
                const cost::PartDesc e = degradedPart(pj, i, lad, lvl);
                const float ec = cost::partCost(e, kFwCost);
                if (fabsf(ec - pc2) > 0.004f) b.add(" " GLYPH_ARROW).fixed(ec, 2);
            }
            Run runs[2] = {{&F::kMono400_16, a.c_str(), kDim, 0}, {&F::kMono600_18, b.c_str(), kWarn, 0}};   // count-ok: the two text runs of this line
            drawRuns(cv, x, 392, kInW, 19, runs, 2);
        }
    }
}

}  // namespace gfx::page
