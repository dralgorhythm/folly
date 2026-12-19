// The CATHODE patches bench/render_ref renders, shared with the audio render goldens (tests/audio/test_audio_golden.cpp) so the two
// cannot drift: a patch added here is rendered by both and pinned by the goldens.
#ifndef BENCH_RENDER_REF_PATCHES_H
#define BENCH_RENDER_REF_PATCHES_H

#include <nemesis/dsp/CathodeVoiceEngine.h>

#include <functional>
#include <string>
#include <vector>

namespace render_ref {
using namespace nemesis::dsp;
using OM = CathodeVoiceStage::OscMode;
using FM = CathodeVoiceStage::FilterMode;
using ME = MacroOscillator::Engine;

inline void common(CathodeVoiceStage& t, FM f, float cutoff = 2000.0f, float q = 3.0f) {
    t.setLevel(0, 0.5f);   // the voice has per-slot levels now (was a single osc mix)
    t.setLevel(1, 0.5f);
    t.setFilterMode(f);
    t.setCutoff(cutoff, q);
}
inline void pd(CathodeVoiceStage& t, FM f, float cutoff = 2000.0f, float q = 3.0f) {
    for (int s = 0; s < 2; ++s) {
        t.setOscMode(s, OM::PhaseDistortion);
        t.setPdShape(s, 0.3f + 0.2f * s);
        t.setPdAmount(s, 0.6f);
    }
    t.setSemitones(1, 7);
    common(t, f, cutoff, q);
}
inline void macro(CathodeVoiceStage& t, ME e, FM f) {
    for (int s = 0; s < 2; ++s) {
        t.setOscMode(s, OM::Macro);
        t.setMacroEngine(s, e);
    }
    t.setSemitones(1, 7);
    common(t, f);
}
inline void mask(CathodeVoiceStage& t, FM f) {
    for (int s = 0; s < 2; ++s) {
        t.setOscMode(s, OM::Bitmask);
        t.setMask(s, 77 + 100 * s);
    }
    common(t, f);
}
inline void crush(CathodeVoiceStage& t) {   // converter / companding / drift: the nonlinear and libm-heavy parts
    pd(t, FM::LowPass);
    t.setBitDepth(10.0f);
    t.setCompanding(0.5f);
    t.setDrift(0.6f);
}
struct Patch { std::string name; std::function<void(CathodeVoiceStage&)> setup; };

inline const std::vector<Patch>& patches() {
    static const std::vector<Patch> list = {
        {"pd-lowpass", [](auto& t) { pd(t, FM::LowPass); }},
        {"pd-bandpass", [](auto& t) { pd(t, FM::BandPass); }},
        {"pd-highpass", [](auto& t) { pd(t, FM::HighPass); }},
        {"pd-notch", [](auto& t) { pd(t, FM::Notch); }},
        {"pd-formant", [](auto& t) { pd(t, FM::Formant); }},
        {"pd-comb", [](auto& t) { pd(t, FM::Comb); }},
        {"pd-ladder24", [](auto& t) { pd(t, FM::Ladder24); }},
        {"pd-ladder12", [](auto& t) { pd(t, FM::Ladder12); }},
        {"pd-screamlp", [](auto& t) { pd(t, FM::ScreamLp); }},
        {"pd-acid", [](auto& t) { pd(t, FM::Acid); }},
        {"pd-sovietlp", [](auto& t) { pd(t, FM::SovietLp); }},
        {"pd-classiclp24", [](auto& t) { pd(t, FM::ClassicLp24); }},
        {"pd-reedlp", [](auto& t) { pd(t, FM::ReedLp); }},
        {"pd-statelp", [](auto& t) { pd(t, FM::StateLp); }},
        {"pd-lowcutoff", [](auto& t) { pd(t, FM::Ladder24, 40.0f, 6.0f); }},
        {"pd-highq", [](auto& t) { pd(t, FM::LowPass, 800.0f, 12.0f); }},
        {"crush", [](auto& t) { crush(t); }},
        {"mask-lowpass", [](auto& t) { mask(t, FM::LowPass); }},
        {"macro-analog", [](auto& t) { macro(t, ME::Analog, FM::LowPass); }},
        {"macro-swarm", [](auto& t) { macro(t, ME::Swarm, FM::LowPass); }},
        {"macro-modal", [](auto& t) { macro(t, ME::Modal, FM::Ladder24); }},
        {"macro-chords", [](auto& t) { macro(t, ME::Chords, FM::Formant); }},
    };
    return list;
}
}  // namespace render_ref

#endif
