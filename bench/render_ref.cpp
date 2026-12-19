// Renders a fixed set of CATHODE patches to a raw float32 file (interleaved L/R). The same source is built against
// upstream and against the fork, in double and in float, so outputs can be compared bit-for-bit or by error.
//   render_ref out.f32   -> writes patches back to back; prints one line per patch (name, frames).
#include "render_ref_patches.h"

#include <cstdio>
#include <vector>

using namespace nemesis::dsp;

int main(int argc, char** argv) {
    if (argc < 2) return 2;
    const auto& patches = render_ref::patches();
    FILE* fp = std::fopen(argv[1], "wb");
    if (!fp) return 3;
#ifdef DSP_IS_FORK
    CathodeOscCore::setLazyMacro(false);
#endif
    for (const auto& p : patches) {
        auto* eng = new CathodeVoiceEngine;
        eng->prepare(44100.0);
        eng->setVoiceCount(5);
        for (int v = 0; v < CathodeVoiceEngine::kMaxVoices; ++v) {
            auto& stage = eng->voiceAt(v).outputStage();
            p.setup(stage.voice());
            stage.amp().setAttackMs(5.0f);
            stage.amp().setDecayMs(30.0f);
            stage.amp().setSustain(0.8f);
            stage.amp().setReleaseMs(200.0f);
        }
        eng->reset();
        for (int n : {36, 48, 55, 64, 76}) eng->noteOn(n, 0.8f);   // low to high so every octave is covered
        const int frames = 44100;                                   // one second held
        std::vector<float> buf(2 * frames);
        for (int i = 0; i < frames; ++i) { auto s = eng->processSample(); buf[2 * i] = s.left; buf[2 * i + 1] = s.right; }
        std::fwrite(buf.data(), sizeof(float), buf.size(), fp);
        std::printf("%s %d\n", p.name.c_str(), frames);
        delete eng;
    }
    std::fclose(fp);
}
