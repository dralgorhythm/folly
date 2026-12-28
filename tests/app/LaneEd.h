// Short names for a lane's, a step's and a sound's edits: `auto a = laneEd(pj, 0, 0); a.n = 2; for (auto s : a.st) s.ov
// = 1;`. Lane = sound; steps and locks are the Ground's. Locks take app::lockKey(page, slot).
#pragma once
#include "app/Model.h"
#include "app/Spelling.h"
#include "audio/Sounds.h"
#include "engines/ColourParams.h"

namespace laneed {

using namespace app;

template <class Get, class Set>
struct Prop {
    Get get;
    Set set;
    operator int() const { return get(); }
    Prop& operator=(int v) {
        set(v);
        return *this;
    }
};
template <class G, class S>
Prop<G, S> prop(G g, S s) {
    return Prop<G, S>{g, s};
}

struct StepEd {
    const Project& pj;
    Ground& g;
    int lane, i;
    bool sampler;
    StepCore& c;
    uint8_t& vel;
    uint8_t& gate;
    uint8_t& prob;
    StepEd(const Project& p, Ground& g_, int l, int i_, bool smp)
        : pj(p), g(g_), lane(l), i(i_), sampler(smp), c(stepAt(g_, l, i_)), vel(c.vel), gate(c.gate), prob(c.prob) {}
    int pos() const { return stepPos(lane, i); }
    // The step's POSITION as its lane counts, never the stored number: set the lane's ROOT, PITCH and BASE, and the
    // sound's role, first.
    struct Note {
        const Project& pj;
        Ground& g;
        int lane, i;
        // a number is read from it at once: no `auto was = s.note`, no %d given the Note itself
        Note(const Note&) = delete;
        operator int() const { return stepNotch(pj, g, lane, stepAt(g, lane, i)); }
        Note& operator=(int v) {
            setStepNotch(pj, g, lane, i, v);
            return *this;
        }
    } note{pj, g, lane, i};
    struct Ov {   // 1: on as a hand does it (placeStep: a step never written rests on position 0)
        const Project& pj;
        Ground& g;
        int lane, i;
        operator int() const { return stepOn(stepAt(g, lane, i)) ? 1 : 0; }
        Ov& operator=(int v) {
            if (v) placeStep(pj, g, lane, i);
            else setStepOn(stepAt(g, lane, i), false);
            return *this;
        }
    } ov{pj, g, lane, i};
    struct Extra {
        Ground& g;
        int pos;
        LockStep e;
        operator int() const { return app::lockValue(g, pos, lockKeyOfStep(e), 0); }
        Extra& operator=(int v) {
            if (v) app::setLock(g, pos, lockKeyOfStep(e), (int16_t)v);
            else app::removeLock(g, pos, lockKeyOfStep(e));
            return *this;
        }
    };
    Extra chord{g, stepPos(lane, i), LS_CHORD}, inv{g, stepPos(lane, i), LS_INV},
        spread{g, stepPos(lane, i), LS_SPREAD}, strum{g, stepPos(lane, i), LS_STRUM};
    bool setLock(uint8_t key, int16_t value) {
        const int k = lockFromRuntime(key, sampler);
        if (k < 0) return false;
        const bool send = k == kLockColour + engines::colour::DELAY || k == kLockColour + engines::colour::REVERB;
        return app::setLock(g, pos(), (uint8_t)k, send ? sendToColour(value) : value);
    }
    void removeLock(uint8_t key) {
        const int k = lockFromRuntime(key, sampler);
        if (k >= 0) app::removeLock(g, pos(), (uint8_t)k);
    }
    int16_t lockValue(uint8_t key, int16_t otherwise) const {
        const int k = lockFromRuntime(key, sampler);
        if (k < 0) return otherwise;
        int16_t v = app::lockValue(g, pos(), (uint8_t)k, (int16_t)0x7fff);
        if (v == 0x7fff) return otherwise;
        return runtimeLock((uint8_t)k, sampler, &v) >= 0 ? v : otherwise;
    }
    bool hasLock(uint8_t key) const { return lockValue(key, (int16_t)0x7ffe) != 0x7ffe; }
    struct NLocks {   // = 0 clears them
        Ground& g;
        int pos;
        operator int() const {
            int first;
            return findLocks(g, pos, &first);
        }
        NLocks& operator=(int v) {
            if (v == 0) app::clearLocks(g, pos);
            return *this;
        }
    } nLocks{g, stepPos(lane, i)};
    void clearLocks() { app::clearLocks(g, pos()); }
};

struct Steps {
    const Project& pj;
    Ground& g;
    int lane;
    bool sampler;
    StepEd operator[](int i) const { return StepEd(pj, g, lane, i, sampler); }
    struct It {
        const Steps* s;
        int i;
        StepEd operator*() const { return (*s)[i]; }
        It& operator++() {
            ++i;
            return *this;
        }
        bool operator!=(const It& o) const { return i != o.i; }
    };
    It begin() const { return It{this, 0}; }
    It end() const { return It{this, cap::kMaxSteps}; }
};

struct LaneEd {
    Project& pj;
    Ground& g;
    int lane;
    Sound& so;
    LaneHead& h;
    uint8_t& mute;
    uint8_t& n;
    uint8_t& k;
    uint8_t& r;
    uint8_t& root;
    uint8_t& gate;
    Arp& arp;
    Steps st;
    LaneEd(Project& p, int ground, int l)
        : pj(p),
          g(p.grounds[ground]),
          lane(l),
          so(p.sounds[l]),
          h(g.lanes[l]),
          mute(so.mute),
          n(h.len),
          k(h.euK),
          r(h.euR),
          root(h.root),
          gate(h.gate),
          arp(h.arp),
          st{p, g, l, so.engine == core::unit::Sampler} {}
    struct Eu {
        LaneHead& h;
        operator int() const { return heardFrom(h) == SRC_EUCLID; }
        Eu& operator=(int v) {
            setSource(h, v ? SRC_EUCLID : SRC_STEPS);
            return *this;
        }
    } eu{h};
    struct Level {   // 0..127, stored as COLOUR LEVEL
        Sound& so;
        Level& operator=(int v) {
            so.colour[engines::colour::LEVEL] = levelToColour(127, v);
            return *this;
        }
    } level{so};
    struct Part {   // "plays part p" copies sound p into this lane
        Project& pj;
        int lane;
        operator int() const { return lane; }
        Part& operator=(int v) {
            if (v != lane) pj.sounds[lane] = pj.sounds[v];
            return *this;
        }
    } part{pj, lane};
    audio::sounds::Pages* smp = audio::sounds::pagesOf(so);
    int16_t& smpParam(int page, int i) { return so.params[lanePageIndex(page) * kParamsPerPage + i]; }
    int sample() const { return so.params[0]; }
};
inline LaneEd laneEd(Project& pj, int ground, int lane) { return LaneEd(pj, ground, lane); }

struct PartEd {
    Sound& so;
    audio::sounds::Pages* pages;
    uint8_t& voices;
    uint8_t& priority;
    int16_t& preset;
    explicit PartEd(Sound& s)
        : so(s), pages(audio::sounds::pagesOf(s)), voices(s.voices), priority(s.priority), preset(s.preset) {}
    struct Level {
        Sound& so;
        Level& operator=(int v) {
            so.colour[engines::colour::LEVEL] = levelToColour(v, 127);
            return *this;
        }
    } level{so};
    struct Type {   // 0 CATHODE, 1 the sampler
        Sound& so;
        operator int() const { return so.engine == core::unit::Sampler; }
        Type& operator=(int v) {
            so.engine = v ? core::unit::Sampler : core::unit::Cathode;
            return *this;
        }
    } type{so};
};
inline PartEd partEd(Project& pj, int sound) { return PartEd(pj.sounds[sound]); }
constexpr int PT_CATHODE = 0, PT_SAMPLER = 1;

}   // namespace laneed
