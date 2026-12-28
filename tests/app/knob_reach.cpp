// How far apart each knob's ends and thirds sound, alone, from several real sounds. A report, not a gate. [name]: only
// the engine or effect whose name starts so
#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "app/FxParams.h"
#include "app/KnobTravel.h"
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Sequencer.h"
#include "audio/Instrument.h"
#include "engines/ColourParams.h"
#include "engines/Drum.h"
#include "engines/Fm.h"
#include "engines/Grain.h"
#include "engines/Modal.h"
#include "engines/Prism.h"
#include "engines/Registry.h"
#include "engines/String.h"

using namespace app;
using namespace app::v10;
namespace col = engines::colour;

namespace {
constexpr double kRate = 44100.0;
// 2 s: four notes, low and high, hard and soft
constexpr int kBlock = 32, kKick = 0, kTone = 1, kSamples = 96000, kFft = 1024, kHop = 512;
constexpr int kBands = 26;   // thirds of an octave from 50 Hz
constexpr double kRange = 60.0;   // dB under the loudest band: what is heard with the rest of a song around it
constexpr double kHeard = 1.0;   // dB: the smallest change of level that is noticed
constexpr int kStops = 4;

using Picture = std::vector<float>;   // dB, [frame][side][band]

void fft(std::vector<double>& re, std::vector<double>& im) {
    const int n = (int)re.size();
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (int len = 2; len <= n; len <<= 1)
        for (int k = 0; k < len / 2; ++k) {
            const double a = -2 * M_PI * k / len, c = cos(a), s = sin(a);
            for (int i = k; i < n; i += len) {
                const int j = i + len / 2;
                const double x = re[j] * c - im[j] * s, y = re[j] * s + im[j] * c;
                re[j] = re[i] - x;
                im[j] = im[i] - y;
                re[i] += x;
                im[i] += y;
            }
        }
}

Picture picture(const std::vector<float>& l, const std::vector<float>& r) {
    static std::vector<double> win;
    if (win.empty())
        for (int i = 0; i < kFft; ++i) win.push_back(0.5 - 0.5 * cos(2 * M_PI * i / kFft));
    Picture out;
    std::vector<double> re(kFft), im(kFft);
    for (size_t at = 0; at + kFft <= l.size(); at += kHop) {
        // two real signals in one transform
        for (int i = 0; i < kFft; ++i) {
            re[i] = l[at + i] * win[i];
            im[i] = r[at + i] * win[i];
        }
        fft(re, im);
        double e[2][kBands] = {};
        for (int k = 1; k < kFft / 2; ++k) {
            const int m = kFft - k;
            const double lr = re[k] + re[m], li = im[k] - im[m], rr = im[k] + im[m], ri = re[m] - re[k];
            const int b = (int)floor(3 * log2(k * kRate / kFft / 50.0) + 0.5);
            if (b < 0 || b >= kBands) continue;
            e[0][b] += lr * lr + li * li;
            e[1][b] += rr * rr + ri * ri;
        }
        for (const auto& side : e)
            for (const double v : side) out.push_back((float)(10 * log10(v + 1e-12)));
    }
    return out;
}

// The RMS, in dB, over every moment and band either is heard in
double apart(const Picture& a, const Picture& b) {
    const double top = std::max(*std::max_element(a.begin(), a.end()), *std::max_element(b.begin(), b.end())),
                 floorDb = top - kRange;
    double sum = 0;
    int n = 0;
    for (size_t i = 0; i < a.size(); ++i) {
        const double x = std::max<double>(a[i], floorDb), y = std::max<double>(b[i], floorDb);
        if (x == floorDb && y == floorDb) continue;
        sum += (x - y) * (x - y);
        ++n;
    }
    return n ? sqrt(sum / n) : 0;
}

SampleLib& library() {
    static SampleLib lib;
    static std::vector<int16_t> store;
    if (store.empty()) {
        store.resize(kFactoryFrames);
        buildFactorySamples(lib, store.data(), store.size());
    }
    return lib;
}

Picture render(const Project& from) {
    static Project pj;
    const auto owned = std::make_unique<audio::Instrument>();
    audio::Instrument& inst = *owned;
    pj = from;
    Transport tp;
    inst.init(kRate, pj, tp, library());
    inst.setAutoDegrade(false);
    tp.playing = 1;
    tp.playGen = 1;
    std::vector<float> l(kSamples), r(kSamples);
    for (int i = 0; i + kBlock <= kSamples; i += kBlock) {
        inst.beginBlock();
        inst.render(&l[i], &r[i], kBlock);
    }
    return picture(l, r);
}

void scene(Project& pj, core::UnitId engine) {
    makeProject(pj, engines::paramsOf);
    makeSound(pj.sounds[kKick], core::unit::Drum, engines::paramsOf);
    pj.sounds[kKick].mute = 1;
    makeSound(pj.sounds[kTone], engine, engines::paramsOf);
    pj.sounds[kTone].colour[col::LEVEL] = -120;
    pj.bpm = 120;
    Ground& g = pj.grounds[0];
    static const int8_t note[] = {-12, 0, -12, 12};
    static const uint8_t vel[] = {110, 60, 60, 110};
    for (int i = 0; i < 4; ++i)
        for (const int l : {kKick, kTone}) {
            StepCore& s = stepAt(g, l, i * 4);
            setStepOn(s, true);
            s.gate = 96;   // three steps of the four
            s.vel = vel[i];
            if (l == kTone) setStepNotch(pj, g, l, i * 4, note[i]);
        }
}

struct From {
    std::string name;
    Project pj;
};
struct Knob {
    std::string where, name;
    int lo, hi;
    bool list;
    const core::ParamDef* travel;
    void (*set)(Project&, int, int);
    int index;
};

const char* only = "";
void report(const Knob& k, std::vector<From>& from) {
    std::vector<int> stops;
    const int n = k.list ? k.hi - k.lo + 1 : kStops;
    for (int i = 0; i < n; ++i)
        stops.push_back(k.list         ? k.lo + i
                            : k.travel ? travelAt(*k.travel, k.hi, (float)i / (n - 1))
                                       : k.lo + (int)lround((double)(k.hi - k.lo) * i / (n - 1)));
    std::vector<std::vector<double>> steps(n - 1);
    for (From& f : from) {
        const auto pj = std::make_unique<Project>(f.pj);
        Picture was;
        for (int i = 0; i < n; ++i) {
            k.set(*pj, k.index, stops[i]);
            Picture now = render(*pj);
            if (i) steps[i - 1].push_back(apart(was, now));
            was = std::move(now);
        }
    }
    int dead = 0, quiet = 0;
    std::string cells;
    for (auto& s : steps) {
        const int heard = (int)std::count_if(s.begin(), s.end(), [](double d) { return d >= kHeard; });
        std::sort(s.begin(), s.end());
        char c[48];
        snprintf(c, sizeof(c), "  %5.1f %5.1f %2d/%-2d", s[s.size() / 2], s.back(), heard, (int)s.size());
        cells += c;
        dead += heard == 0;
        quiet += heard * 2 < (int)s.size();
    }
    printf("%-16s %-18s %-6s%s\n", k.where.c_str(), k.name.c_str(),
           dead        ? "DEAD"
               : quiet ? "quiet"
                       : "",
           cells.c_str());
    fflush(stdout);
}

void param(Project& pj, int i, int v) { pj.sounds[kTone].params[i] = (int16_t)v; }
void samplerParam(Project& pj, int i, int v) { param(pj, lanePageIndex(i >> 8) * kParamsPerPage + (i & 0xFF), v); }
void colour(Project& pj, int i, int v) { pj.sounds[kTone].colour[i] = (int16_t)v; }
void fxValue(Project& pj, int i, int v) {
    // as the panel does
    if ((i >> 8 == FX_DELAY || i >> 8 == FX_REVERB) && (i & 0xFF) == kFxModel) setFxModel(pj.fx, i >> 8, v);
    else fxValues(pj.fx, i >> 8, kTone)[i & 0xFF] = (int16_t)v;
}

// Measured again ("+") with the knob they wait for turned to where they matter
struct Partner {
    core::UnitId unit;
    int knob, with, at;
};
const Partner kPartners[] = {
    {core::unit::Drum, engines::drum::A_TIME, engines::drum::A_BEND, 240},
    {core::unit::Drum, engines::drum::B_TIME, engines::drum::B_BEND, 240},
    {core::unit::Fm, engines::fm::RELEASE, engines::fm::SUSTAIN, 600},
    {core::unit::Grain, engines::grain::RELEASE, engines::grain::SUSTAIN, 600},
    {core::unit::Modal, engines::modal::BEND_TIME, engines::modal::BEND, 120},
    {core::unit::Modal, engines::modal::BURST, engines::modal::NOISE, 500},
    {core::unit::Modal, engines::modal::NOISE_TONE, engines::modal::NOISE, 500},
    {core::unit::String, engines::string::NOISE_TONE, engines::string::NOISE, 500},
    {core::unit::String, engines::string::BOX, engines::string::WOOD, 500},
    {core::unit::Fm, engines::fm::BEND_TIME, engines::fm::BEND, 120},
    {core::unit::String, engines::string::BURST, engines::string::NOISE, 500},
    {core::unit::Prism, engines::prism::FDECAY, engines::prism::FENV, 600},
};

void engine(const engines::EngineDesc& d) {
    if (strncmp(d.name, only, strlen(only)) != 0) return;
    std::vector<From> from;
    for (int i = 0; i < d.presets.count; ++i) {
        From f{d.presets.name(i), Project()};
        scene(f.pj, d.id);
        memcpy(f.pj.sounds[kTone].params, d.presets.values(i), d.nParams * sizeof(int16_t));
        from.push_back(std::move(f));
    }
    bool seen[3] = {};
    for (int p = 0; p < d.nPages; ++p) {
        bool& s = seen[(int)d.pages[p].group];
        if (s || d.pages[p].group == engines::Group::Colour) continue;
        s = true;
        for (const uint8_t i : d.pages[p].knob) {
            if (i == engines::kNoParam) continue;
            const core::ParamDef& q = d.params[i];
            const Knob k{std::string(d.name) + " " + d.pages[p].name,
                         q.name,
                         q.lo,
                         q.hi,
                         q.show == core::Display::List,
                         &q,
                         param,
                         i};
            // another sound's, and the card's
            if (q.show == core::Display::Bank || q.show == core::Display::Sample) continue;
            report(k, from);
            for (const Partner& w : kPartners) {
                if (w.unit != d.id || w.knob != i) continue;
                std::vector<From> with = from;
                for (From& f : with) f.pj.sounds[kTone].params[w.with] = (int16_t)w.at;
                Knob again = k;
                again.name += std::string(" +") + d.params[w.with].name;
                report(again, with);
            }
        }
    }
    for (const int i : {(int)col::FILTER, (int)col::RESO, (int)col::ENV, (int)col::DRIVE, (int)col::LEVEL,
                        (int)col::PAN, (int)col::DELAY, (int)col::REVERB}) {
        const core::ParamDef& q = col::kParamDefs[i];
        report({std::string(d.name) + " COLOUR", q.name, q.lo, q.hi, false, &q, colour, i}, from);
        if (i != col::RESO && i != col::ENV) continue;
        std::vector<From> closed = from;
        for (From& f : closed) f.pj.sounds[kTone].colour[col::FILTER] = -400;
        report({std::string(d.name) + " +FILTER", q.name, q.lo, q.hi, false, &q, colour, i}, closed);
    }
}

void sampler() {
    if (strncmp("SAMPLER", only, strlen(only)) != 0) return;
    std::vector<From> from;
    const int n = library().count;
    for (int i = 0; i < n; ++i) {
        From f{library().items[i].name, Project()};
        scene(f.pj, core::unit::Sampler);
        int16_t synth[kSynthPages][kParamsPerPage], *v = f.pj.sounds[kTone].params;
        defaultSynthPages(synth);
        defaultLanePages(reinterpret_cast<int16_t(*)[kParamsPerPage]>(v));
        memcpy(v + PG_GLOB * kParamsPerPage, synth[PG_GLOB], sizeof(synth[PG_GLOB]));
        v[0] = (int16_t)i;
        from.push_back(std::move(f));
    }
    for (const int page : {(int)PG_SMP, (int)PG_SFLT})
        for (int i = 0; i < kParamsPerPage; ++i) {
            const app::ParamDef& q = pageDef(page).p[i];
            if (q.max <= q.min) continue;
            const Knob k{std::string("SAMPLER ") + pageDef(page).title,
                         q.name,
                         q.min,
                         q.max,
                         q.list != nullptr,
                         nullptr,
                         samplerParam,
                         page << 8 | i};
            report(k, from);
            if (page != PG_SFLT || !(!strcmp(q.name, "RESO") || !strcmp(q.name, "ENV AMT"))) continue;
            std::vector<From> closed = from;
            for (From& f : closed) samplerParam(f.pj, PG_SFLT << 8 | 1, 60);
            Knob again = k;
            again.name += " +CUTOFF";
            report(again, closed);
        }
}

void effects() {
    for (const int view : {FX_DELAY, FX_REVERB, FX_CHORUS, FX_COMP, FX_AMP, FX_PUNCH}) {
        if (strncmp(fxViewName(view), only, strlen(only)) != 0) continue;
        const bool models = view == FX_DELAY || view == FX_REVERB;
        const int rows = models ? fxMax(fxDef(view, kFxModel)) + 1
            : view == FX_AMP    ? fxMax(fxDef(FX_AMP, 0))
            : view == FX_PUNCH  ? fxMax(fxDef(FX_PUNCH, kPunchModel)) + 1
                                : 1;
        for (int i = 0; i < fxValueCount(view); ++i) {
            std::vector<From> from;
            for (int m = 0; m < rows; ++m)
                for (const core::UnitId unit : {core::unit::Prism, core::unit::Drum}) {
                    From f{"", Project()};
                    scene(f.pj, unit);
                    Project& pj = f.pj;
                    int16_t* c = pj.sounds[kTone].colour;
                    if (models && i != kFxModel) {
                        setFxModel(pj.fx, view, m);
                        if (fxIgnored(pj.fx, view, i)) continue;
                    }
                    if (view == FX_DELAY) {
                        c[col::DELAY] = 600;
                        if (i == 1) pj.fx.delay[0] = 0;
                    }
                    if (view == FX_REVERB) c[col::REVERB] = 600;
                    if (view == FX_CHORUS) {
                        pj.fx.slots[0] = SLOT_CHORUS;
                        pj.fx.slots[1] = SLOT_REVERB;
                        c[col::DELAY] = 600;
                    }
                    if (view == FX_COMP) {
                        if (i < kFxParams) {
                            pj.fx.comp[0] = 1;
                            pj.fx.comp[1] = 40;
                        }   // THRESH under the sound
                        else {
                            c[col::DUCK] = 700;
                            pj.sounds[kKick].mute = 0;
                        }
                    }
                    if (view == FX_AMP && i) pj.fx.amp[kTone][0] = (int16_t)(m + 1);
                    if (view == FX_PUNCH) {
                        if (i != kPunchModel) pj.fx.punch[kPunchModel] = (int16_t)m;
                        if (i != kPunchAmount) pj.fx.punch[kPunchAmount] = 100;
                        if (i == kPunchWidth) c[col::REVERB] = 600;
                    }
                    from.push_back(std::move(f));
                }
            if (from.empty()) {
                printf("%-16s %-18s no model uses it\n", fxViewName(view), fxDef(view, i).name);
                continue;
            }
            const FxParamDef& d = fxDef(view, i);
            report({fxViewName(view), d.name, 0, fxMax(d), d.list != nullptr, nullptr, fxValue, view << 8 | i}, from);
        }
    }
}
}   // namespace

int main(int argc, char** argv) {
    if (argc > 1) only = argv[1];
    printf("a third (a list: a neighbour): median dB, most dB, sounds it is heard in (%.0f dB or more)\n", kHeard);
    for (int i = 0; i < engines::count(); ++i) engine(*engines::at(i));
    sampler();
    effects();
    return 0;
}
