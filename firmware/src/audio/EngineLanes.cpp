#include "core/capacity/Voices.h"
#include "audio/EngineLanes.h"

#include "lean/LeanDsp.h"
#include "lean/Mix.h"

#include <string.h>

#include "core/Cold.h"
#include "core/Random.h"
#include "engines/Registry.h"
#include "memory/FirstFast.h"

namespace audio {

using engines::EngineDesc;
namespace colour = engines::colour;

#ifdef NEMESIS_FORK_FAST_DATA
alignas(EngineLanes) NEMESIS_FORK_FAST_DATA static uint8_t room[sizeof(EngineLanes)];
#else
constexpr uint8_t* room = nullptr;
#endif
static memory::FirstFast first{room, sizeof(EngineLanes), alignof(EngineLanes)};
DBOY_COLD void* EngineLanes::operator new(size_t bytes) { return first.take(bytes); }
DBOY_COLD void EngineLanes::operator delete(void* p) { first.give(p); }

DBOY_ONCE void EngineLanes::init(float sampleRate, VoicePool* pool, const app::SampleLib* samples) {
    sr_ = sampleRate;
    pool_ = pool;
    (void)lean::pdTables();   // built here: the first PRISM PD note would compute 2,049 sines in the audio interrupt
    uint32_t arena = 0;   // SDRAM per lane, the most any registered engine asks for (C3: taken in init only)
    for (int i = 0; i < engines::count(); ++i)
        if (engines::at(i)->arenaBytes > arena) arena = engines::at(i)->arenaBytes;
    for (int i = 0; i < cap::kLanes; ++i) {
        Lane& L = lanes_[i];
        L.host = this;
        L.index = i;
        delete[] static_cast<unsigned char*>(L.arena);   // a second init (a host test) replaces it
        L.arena = arena ? new unsigned char[arena] : nullptr;
        arenaBytes_ = arena;
        L.ctx = engines::HitCtx{sampleRate, samples, L.arena, banks_};
        colour::reset(L.cs);
        endFade(L);
        L.heard = false;
    }
    for (Lane& L : lanes_) L.shared = -1;
    for (Locked& k : locked_) k.lane = -1;
}

void EngineLanes::bind(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues, int voices,
                       uint32_t gen) {
    Lane& L = lanes_[lane];
    // unchanged
    if (!L.d && L.id == engine && L.compiled && L.gen == gen) {
        L.values = values;
        L.colourValues = colourValues;
        return;
    }
    const EngineDesc* d = engines::find(engine);
    if (!d) {
        bindSilent(lane, engine, values, colourValues, gen);
        return;
    }
    bind(lane, d, values, colourValues, voices, gen);
}

void EngineLanes::bindSilent(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues,
                             uint32_t gen) {
    // the id is kept, so binding it again changes nothing; COLOUR still compiles (a tail may ring)
    Lane& L = lanes_[lane];
    if (L.id != engine || L.d) {
        stopAll(lane);
        L.id = engine;
        L.d = nullptr;
        L.compiled = false;
    }
    L.values = values;
    L.colourValues = colourValues;
    if (L.gen != gen || !L.compiled) {
        L.gen = gen;
        compile(L);
    }
}

void EngineLanes::bind(int lane, const EngineDesc* d, const int16_t* values, const int16_t* colourValues, int voices,
                       uint32_t gen) {
    Lane& L = lanes_[lane];
    if (d->arenaBytes > arenaBytes_) {
        bindSilent(lane, d->id, values, colourValues, gen);
        return;
    }
    const core::UnitId engine = d->id;
    if (engine != L.id || L.d != d || !L.compiled) {
        if (engine != L.id || L.d != d) stopAll(lane);
        L.id = engine;
        L.d = d;
        if (L.d && L.d->init) L.d->init(L.d->arenaBytes ? L.arena : nullptr, L.ctx);
        L.compiled = false;
    }
    L.cap = voices < 1 ? 1 : voices > cap::kLaneVoices ? cap::kLaneVoices : voices;
    L.values = values;
    L.colourValues = colourValues;
    if (L.compiled && gen == L.gen) return;
    L.gen = gen;
    compile(L);
}

// Call before a change of COLOUR's patch: a heard lane keeps the old one in a free fade, if there is one.
colour::Fade* EngineLanes::keepColour(Lane& L) {
    if (!L.heard || L.fade >= 0 || (L.d && !sounding(L.index))) return nullptr;
    for (colour::Fade& f : fade_)
        if (!f.left) {
            f.was = L.cp;
            f.pan = L.pan();
            return &f;
        }
    return nullptr;
}

void EngineLanes::fadeColour(Lane& L, colour::Fade* f) {
    if (!f || colour::same(f->was, f->pan, L.cp, L.pan())) return;
    if (!L.d && !f->was.parts && !L.cp.parts) return;   // a sampler lane's plain gain: its host glides it
    L.fade = (int8_t)(f - fade_);
    colour::begin(*f, L.cs, L.cp);
}

void EngineLanes::fading(Lane& L, const float* inL, const float* inR, float* l, float* r, int n) {
    colour::Fade& f = fade_[L.fade];
    if (inL)
        colour::processFade(f, L.cs, L.cp, !L.colourValues || faderOutside_ ? L.gain : 1.0f, sr_, inL, inR, l, r, n);
    else {
        f.left = 0;
        colour::process(L.cs, L.cp, sr_, nullptr, nullptr, l, r, n);
    }
    if (!f.left) L.fade = -1;
}

void EngineLanes::compile(Lane& L) {
    colour::Fade* const kept = keepColour(L);
    changes_ += kChangeUnits;
    L.stale = L.d && L.values;
    if (L.stale) {
        if (!(L.d->flags & engines::kDearCompile)) freshen(L);
        else if (!L.compiled) memset(L.base.b, 0, L.d->patchBytes);   // cost() may be asked first
    }
    if (L.colourValues) {
        layColour(L, ~0u);
    } else {
        L.cp = colour::Patch{};
        L.cp.gainL = L.cp.gainR = L.gain;
    }
    fadeColour(L, kept);
    L.compiled = true;
}

void EngineLanes::layColour(Lane& L, uint32_t moved) {
    if (faderOutside_) {   // LEVEL is the instrument's fader, after the amp
        int16_t v[colour::kParams];
        for (int i = 0; i < colour::kParams; ++i) v[i] = L.colourValues[i];
        v[colour::LEVEL] = 0;
        if (L.swayed) v[colour::PAN] = 0;
        L.cp.gainL = L.panL;
        L.cp.gainR = L.panR;
        colour::lay(v, moved, sr_, L.cp);
        L.panL = L.cp.gainL;
        L.panR = L.cp.gainR;
        L.cp.gainL = L.panL * L.gain;
        L.cp.gainR = L.panR * L.gain;
    } else colour::lay(L.colourValues, moved, sr_, L.cp);
    if (L.shedColour) colour::shed(L.cp, L.shedColour);
    if (L.swept) colour::open(L.cp);
}

DBOY_COLD void EngineLanes::moveTo(Lane& L, float filter, float level, float pan) {
    if (!L.compiled || !L.colourValues) return;
    // at most kSweepStep a block: a filter thrown further spits out what it held
    const float to = filter * colour::kSweepOct,
                next = L.cs.sweep + lean::fclamp((to - L.cs.sweep) * 0.5f, -kSweepStep, kSweepStep);
    L.cs.sweep = to == 0.0f && fabsf(next) < 0.01f ? 0.0f : next;
    const bool swept = to != 0.0f || L.cs.sweep != 0.0f;
    if (swept != L.swept) {
        colour::Fade* const kept = keepColour(L);
        L.swept = swept;
        layColour(L, 0);
        fadeColour(L, kept);
    }
    // COLOUR hands its pan to these gains until they rest on the knob. Never during a cross-fade, whose old patch has
    // its own pan
    const float knob = (float)L.colourValues[colour::PAN] * 0.001f, at = lean::fclamp(knob + pan, -1.0f, 1.0f),
                g = 1.0f + level;
    const float toL = g * (at > 0.0f ? 1.0f - at : 1.0f), toR = g * (at < 0.0f ? 1.0f + at : 1.0f);
    const bool home = level == 0.0f && pan == 0.0f && !L.outside;
    if (!L.swayed) {
        if (home || L.fade >= 0) return;
        L.swayed = true;
        L.swayL = L.swayToL = knob > 0.0f ? 1.0f - knob : 1.0f;
        L.swayR = L.swayToR = knob < 0.0f ? 1.0f + knob : 1.0f;
        L.swayLeft = 0;
        layColour(L, 1u << colour::PAN);
    } else if (home && !L.swayLeft && L.swayL == toL && L.swayR == toR && L.fade < 0) {
        L.swayed = false;
        layColour(L, 1u << colour::PAN);
        return;
    }
    if (toL != L.swayToL || toR != L.swayToR) {
        L.swayToL = toL;
        L.swayToR = toR;
        L.swayLeft = kSway;
    }
}

DBOY_COLD void EngineLanes::ring(Lane& L, float reso) {
    const float next = 0.5f * (L.cs.ring + lean::fastExp2(4.0f * reso));   // four octaves of Q
    L.cs.ring = reso == 0.0f && fabsf(next - 1.0f) < 0.01f ? 1.0f : next;
}

bool EngineLanes::fader(int lane, int n, bool silent, fx::lane::Pan& p) {
    Lane& L = lanes_[lane];
    if (!L.outside || !L.swayed) return false;
    if (silent) {
        L.swayL = L.swayToL;
        L.swayR = L.swayToR;
        L.swayLeft = 0;
        return false;
    }
    p.l = L.swayL;
    p.r = L.swayR;
    const float k = n < L.swayLeft ? (float)n / (float)L.swayLeft : 1.0f;
    L.swayLeft = n < L.swayLeft ? L.swayLeft - n : 0;
    p.toL = L.swayL = L.swayLeft ? L.swayL + (L.swayToL - L.swayL) * k : L.swayToL;
    p.toR = L.swayR = L.swayLeft ? L.swayR + (L.swayToR - L.swayR) * k : L.swayToR;
    return p.l != 1.0f || p.r != 1.0f || p.toL != 1.0f || p.toR != 1.0f;
}

void EngineLanes::sway(Lane& L, const float* inL, const float* inR, float* l, float* r, int n) {
    if (L.outside) return plain(L, inL, inR, l, r, n);
    const bool bare = inL && L.fade < 0 && colour::bare(L.cp);
    if (!inL && L.fade < 0 && !colour::ringing(L.cs)) {
        L.swayL = L.swayToL;
        L.swayR = L.swayToR;
        L.swayLeft = 0;
        return;
    }
    for (int off = 0; off < n; off += kSeg) {
        const int m = n - off < kSeg ? n - off : kSeg;
        float tl[kSeg], tr[kSeg];
        const float *xl = tl, *xr = tr;
        float cut = 1.0f;
        if (bare) {
            xl = inL + off;
            xr = inR ? inR + off : xl;
            cut = L.cp.gainL;
        } else {
            for (int i = 0; i < m; ++i) tl[i] = tr[i] = 0.0f;
            plain(L, inL ? inL + off : nullptr, inR ? inR + off : nullptr, tl, tr, m);
        }
        const int glide = L.swayLeft < m ? L.swayLeft : m;
        float gl = L.swayL * cut, gr = L.swayR * cut;
        if (glide) {
            const float k = 1.0f / (float)L.swayLeft, dl = (L.swayToL - L.swayL) * k, dr = (L.swayToR - L.swayR) * k,
                        cl = dl * cut, cr = dr * cut;
            lean::glide(l + off, r + off, xl, xr, gl, gr, cl, cr, glide);
            L.swayLeft -= glide;
            L.swayL = L.swayLeft ? L.swayL + dl * (float)glide : L.swayToL;
            L.swayR = L.swayLeft ? L.swayR + dr * (float)glide : L.swayToR;
            gl = L.swayL * cut;
            gr = L.swayR * cut;
        }
        if (glide < m) lean::add(l + off + glide, r + off + glide, xl + glide, xr + glide, gl, gr, m - glide);
    }
}

void EngineLanes::freshen(Lane& L) {
    if (!L.stale) return;
    L.stale = false;
    changes_ += compileUnits(L);
    L.d->compile(L.values, L.ctx, L.base.b);
    if (L.shedEngine && L.d->shed) L.d->shed(L.base.b, L.shedEngine);
}

float EngineLanes::settleChanges() {
    // enough for this block; never two in a row, or a steady movement keeps them waiting
    paused_ = !paused_ && changes_ > 2.0f * kChangeUnits;
    for (int i = 0; !paused_ && i < cap::kLanes; ++i) {
        turn_ = turn_ + 1 < cap::kLanes ? turn_ + 1 : 0;
        if (lanes_[turn_].stale) {
            freshen(lanes_[turn_]);
            break;
        }
    }
    const float u = changes_;
    changes_ = 0.0f;
    return u;
}

void EngineLanes::recolour(int lane, const int16_t* colourValues, uint32_t moved) {
    Lane& L = lanes_[lane];
    L.colourValues = colourValues;
    if (!L.compiled || !colourValues || !moved) return;
    colour::Fade* const kept = keepColour(L);
    layColour(L, moved);
    fadeColour(L, kept);
}

void EngineLanes::shed(int lane, uint16_t engineMask, uint16_t colourMask) {
    Lane& L = lanes_[lane];
    if (engineMask == L.shedEngine && colourMask == L.shedColour) return;
    L.shedEngine = engineMask;
    L.shedColour = colourMask;
    compile(L);   // from the values, so a rung given back comes back
}

int EngineLanes::freeLocked() const {
    for (int k = 0; k < cap::kVoices; ++k)
        if (locked_[k].lane < 0) return k;
    return -1;
}

void EngineLanes::unlock(Lane& L, Slot& s) {
    const int8_t k = s.patch;
    if (k < 0) return;
    s.patch = -1;
    for (const Slot& o : L.slots)
        if (o.v && o.patch == k) return;
    if (L.own.patch == k) return;
    locked_[k].lane = -1;
    if (L.shared == k) L.shared = -1;
}

DBOY_COLD void EngineLanes::keepPatch(int lane) {
    Lane& L = lanes_[lane];
    if (!L.d || !L.compiled) return;
    int k = -1;
    for (Slot& s : L.slots) {
        if (!s.v || s.patch >= 0) continue;
        if (k < 0) {
            k = freeLocked();
            if (k < 0) return;   // can't happen: this voice holds no patch
            locked_[k].p = L.base;
            locked_[k].lane = (int8_t)lane;
            locked_[k].gen = L.gen;
        }
        s.patch = (int8_t)k;
    }
}

void EngineLanes::drop(int lane, int slot, bool giveBack) {
    Slot& s = lanes_[lane].slots[slot];
    if (!s.v) return;
    if (giveBack) pool_->release(s.v);
    unlock(lanes_[lane], s);
    s = Slot();
    lanes_[lane].taken &= ~(1u << slot);
    --lanes_[lane].voices;
}

void EngineLanes::stopAll(int lane) {
    Lane& L = lanes_[lane];
    for (int j = 0; j < cap::kLaneVoices; ++j) drop(lane, j, true);
    unlock(L, L.own);
    L.own = Slot();
    L.open = false;
}

DBOY_COLD void EngineLanes::leave(int lane, float l, float r) {
    Lane& L = lanes_[lane];
    stopAll(lane);
    endFade(L);
    colour::reset(L.cs);
    L.heard = false;
    L.restL = l;
    L.restR = r;
    L.rest = l != 0.0f || r != 0.0f ? kRest : 0;
}

// Without this an engine whose filter broke (no number, or 60 dB over full scale) would ring for good: some keep what
// rings for the next note. It shows in the block's last sample, so render() looks at that one. The voices go back to
// the pool, which zeroes them, and the block is silent before COLOUR hears it.
__attribute__((noinline)) void EngineLanes::endGone(Lane& L, float* l, float* r) {
    ++goneEnded_;
    stopAll(L.index);
    memset(l, 0, kSeg * sizeof(float));
    if (r) memset(r, 0, kSeg * sizeof(float));
}

// Before the lane's LEVEL and COLOUR, as the voice was.
__attribute__((noinline)) void EngineLanes::playFades(const Lane& L, float* l, float* r, int n) {
    float none[kSeg] = {};
    pool_->playFades(&L, l, r ? r : none, n);
}

__attribute__((noinline)) void EngineLanes::playRest(Lane& L, float* l, float* r, int n) {
    if (L.after < kTailWorth) {
        L.rest = 0;
        return;
    }
    const float k = 1.0f / ((float)kRest * L.after);   // the new sound's fader is on already
    for (int i = 0; i < n && L.rest > 0; ++i) {
        const float g = (float)--L.rest * k;
        l[i] += L.restL * g;
        r[i] += L.restR * g;
    }
}

void EngineLanes::endAll(int lane) {
    for (int j = 0; j < cap::kLaneVoices; ++j) {
        void* v = lanes_[lane].slots[j].v;
        if (v && !pool_->end(v)) drop(lane, j, true);   // every fade busy: it stops dead
    }
}

const engines::EngineDesc* EngineLanes::compileSpare(int lane, const int16_t* values) {
    Lane& L = lanes_[lane];
    L.shared = -1;
    const engines::EngineDesc* d = L.d;   // read once: the interrupt may rebind the lane meanwhile
    if (d) d->compile(values, L.ctx, spare_[lane].b);
    return d;
}

// By StealRank; -1: none sounds; n: how many sound.
int EngineLanes::firstToLose(const Lane& L, int& n) const {
    int pick = -1;
    n = 0;
    StealRank best{};
    const bool falls = (L.d->flags & engines::kDecaysHeld) != 0;
    for (int j = 0; j < cap::kLaneVoices; ++j) {
        const Slot& s = L.slots[j];
        if (!s.v) continue;
        ++n;
        if (L.d->flags & engines::kOneObject) return j;
        const StealRank k = StealRank::of(s.held, falls, L.d->level ? L.d->level(s.v) : 1.0f, s.order);
        if (pick < 0 || k.before(best)) {
            pick = j;
            best = k;
        }
    }
    return pick;
}

// Lets a chord lane's released note ring on in a voice no lane needs, over VOICES. Not in a lane of one (it stays
// mono), under kTailWorth, or more than a chord over. kSpareVoices stay free; a block's tails cost at most
// setTailRoom's units.
bool EngineLanes::lendTail(const Lane& L, int pick, int sounding) {
    const Slot& s = L.slots[pick];
    if (L.cap < 2 || (L.d->flags & engines::kOneObject) || s.held || L.voiceLevel(s.v) < kTailWorth) return false;
    const float units = L.voiceCost(s.v);
    if (units > tailRoom_ || sounding >= 2 * L.cap || pool_->size() - pool_->inUse() <= kSpareVoices) return false;
    tailRoom_ -= units;
    return true;
}

bool EngineLanes::trimOne() {
    for (Lane& L : lanes_) {
        if (!L.d) continue;
        int n = 0;
        const int pick = firstToLose(L, n);
        if (n > L.cap) return pool_->end(L.slots[pick].v);
    }
    return false;
}

// A note's own patch, an index into locked_; -1: it plays the lane's, also when none is free.
__attribute__((always_inline)) inline int8_t EngineLanes::patchFor(Lane& L, const int16_t* locked, bool spare) {
    if (!locked && !spare) return -1;
    // copied by an earlier note of the chord
    if (spare && L.shared >= 0 && L.sharedShed == L.shedEngine) return L.shared;
    const int k = freeLocked();
    if (k < 0) return -1;
    if (spare) {
        memcpy(locked_[k].p.b, spare_[L.index].b, L.d->patchBytes);
        L.shared = (int8_t)k;
        L.sharedShed = L.shedEngine;
    } else L.d->compile(locked, L.ctx, locked_[k].p.b);
    if (L.shedEngine && L.d->shed) L.d->shed(locked_[k].p.b, L.shedEngine);
    locked_[k].lane = (int8_t)L.index;
    locked_[k].gen = L.gen;
    return (int8_t)k;
}

// `patch` as patchFor() gives it.
DBOY_COLD void EngineLanes::turnOpen(Lane& L, int8_t patch) {
    if (L.own.patch != patch) unlock(L, L.own);
    L.own.patch = patch;
    L.own.order = ++order_;
    if (patch < 0) freshen(L);
    L.d->open(L.own.v, patchOf(L, L.own));
}

// Whether a hit turns the open sound; if not, it plays on top.
DBOY_COLD bool EngineLanes::turnsOpen(Lane& L, const core::NoteEvent& ev, const int16_t* locked, bool spare) {
    Slot made;
    made.patch = patchFor(L, locked, spare);
    if (L.d->opens(made.patch < 0 ? L.base.b : locked_[made.patch].p.b) != engines::Open::Moves) {
        unlock(L, made);
        return false;
    }
    turnOpen(L, made.patch);
    endFade(L);
    colour::hit(L.cs, L.cp, (float)ev.vel / 127.0f);
    return true;
}

DBOY_COLD bool EngineLanes::keepOpen(int lane, bool heard, int tonic) {
    Lane& L = lanes_[lane];
    L.ctx.tonic = (int16_t)tonic;
    L.began = L.clock;
    const bool stays = L.d && L.d->opens && L.compiled && L.d->opens(L.base.b) != engines::Open::No;
    if (heard && stays) {
        if (!L.own.v) {
            L.own.v = L.arena;
            memset(L.own.v, 0, L.d->voiceBytes);   // C3
        }
        L.open = true;
        L.d->open(L.own.v, patchOf(L, L.own));   // the lane's values may have moved
    } else if (L.open) {
        L.open = false;
        L.d->release(L.own.v);
    }
    return stays;
}

// ... and what every voice of such a lane reads
__attribute__((noinline)) void EngineLanes::playOpen(Lane& L, float* l, float* r, int n) {
    const uint32_t in = L.clock - L.began;
    L.mod.at = now_.at + in;
    L.mod.bar = now_.bar;
    L.mod.intoBar = now_.intoBar < 0.0f ? -1.0f : now_.intoBar + (float)in;
    if (!L.own.v) return;
    void* const v = L.own.v;
    if (L.d->render(&v, 1, patchOf(L, L.own), L.mod, l, r, n) || L.open) return;
    unlock(L, L.own);
    L.own = Slot();
}

int32_t EngineLanes::start(int lane, const core::NoteEvent& ev, const int16_t* locked, bool spare) {
    Lane& L = lanes_[lane];
    if (!L.d) return kNoVoice;
    if (L.open && !ev.value && turnsOpen(L, ev, locked, spare))
        return (int32_t)((uint32_t)kOpenSlot << 24 | (L.own.order & 0xFFFFFFu));
    // a kOneObject engine re-strikes its one slot; at VOICES the first to lose is taken in place
    int n = 0, pick = firstToLose(L, n);
    bool restrike = pick >= 0 && ((L.d->flags & engines::kOneObject) || n >= L.cap);
    if (restrike && lendTail(L, pick, n)) restrike = false;
    if (!restrike) {
        pick = -1;
        for (int j = 0; j < cap::kLaneVoices && pick < 0; ++j)
            if (!L.slots[j].v) pick = j;
        if (pick < 0) return kNoVoice;
        void* v = pool_->acquire(&L, pick);
        int own = -1;
        if (!v) {
            v = pool_->victim(&L, own);
            if (!v) return kNoVoice;
            if (own >= 0) pick = own;
            else pool_->give(v, &L, pick);
        }
        if (own < 0) {
            memset(v, 0, L.d->voiceBytes);   // C3
            L.slots[pick].v = v;
            L.taken |= 1u << pick;
            ++L.voices;
        }
    }
    Slot& s = L.slots[pick];
    unlock(L, s);
    s.patch = patchFor(L, locked, spare);
    if (s.patch < 0) freshen(L);
    s.held = true;
    s.order = ++order_;
    s.at = (int8_t)pool_->index(s.v);
    memset(moves_[s.at].apart, 0, sizeof moves_[s.at].apart);
    slides_[s.at] = Slide();
    pool_->touch(s.v);
    // DRIFT is drawn around the engine, never inside it.
    core::NoteEvent e = ev;
    colour::Drift dr;
    if (L.cp.drift > 0.0f) {
        const core::Tick t = ev.origin == core::Origin::Live ? (core::Tick)L.clock : ev.tick;
        const uint8_t ln = (uint8_t)lane;
        namespace pur = core::purpose;
        dr = colour::drift(L.cp, core::rnd(seed_, ln, t, pur::DriftLevel), core::rnd(seed_, ln, t, pur::DriftPitch),
                           core::rnd(seed_, ln, t, pur::DriftTone));
        const int c = e.detune + dr.cents;
        e.detune = (int8_t)(c > 127 ? 127 : c < -128 ? -128 : c);
    }
    L.d->start(s.v, patchOf(L, s), e, L.ctx);
    endFade(L);   // a hit takes its step's values as they are
    colour::hit(L.cs, L.cp, (float)ev.vel / 127.0f, dr);
    return (int32_t)((uint32_t)pick << 24 | (s.order & 0xFFFFFFu));
}

void EngineLanes::drift(int lane, core::Tick t, float amount, colour::Drift& d, uint32_t& rStart) const {
    namespace pur = core::purpose;
    const uint8_t ln = (uint8_t)lane;
    d = colour::drift(amount, core::rnd(seed_, ln, t, pur::DriftLevel), core::rnd(seed_, ln, t, pur::DriftPitch),
                      core::rnd(seed_, ln, t, pur::DriftTone));
    rStart = core::rnd(seed_, ln, t, pur::DriftStart);
}

void EngineLanes::release(int lane, int32_t handle) {
    if (handle < 0) return;
    Lane& L = lanes_[lane];
    const int j = (int)((uint32_t)handle >> 24);
    if (j == kOpenSlot && L.open && (L.own.order & 0xFFFFFFu) == ((uint32_t)handle & 0xFFFFFFu))
        return turnOpen(L, -1);   // back to the lane's own
    if (j >= cap::kLaneVoices) return;
    Slot& s = L.slots[j];
    if (!s.v || !s.held || (s.order & 0xFFFFFFu) != ((uint32_t)handle & 0xFFFFFFu)) return;
    s.held = false;
    if (L.d) L.d->release(s.v);
}

bool EngineLanes::slide(int lane, int32_t handle, int semis, float seconds) {
    Lane& L = lanes_[lane];
    const int j = slotOf(handle);
    if (handle < 0 || j >= cap::kLaneVoices || !L.d || !(L.d->flags & engines::kBends)) return false;
    const Slot& s = L.slots[j];
    if (!s.v || !s.held || (s.order & 0xFFFFFFu) != ((uint32_t)handle & 0xFFFFFFu)) return false;
    if (L.d->level && L.d->level(s.v) < kSlideLevel) return false;
    Slide& g = slides_[s.at];
    g.from = g.now;
    g.to += (float)semis * (1.0f / 12.0f);
    g.start = L.clock;
    g.len = (uint32_t)(seconds * sr_) + 1u;
    L.slides = true;
    return true;
}

void EngineLanes::slideOn(Lane& L) {
    L.slides = false;
    for (const Slot& s : L.slots) {
        if (!s.v) continue;
        Slide& g = slides_[s.at];
        const uint32_t in = L.clock - g.start;
        if (g.now != g.to) {
            const float x = in < g.len ? (float)in / (float)g.len : 1.0f;
            g.now = x < 1.0f ? g.from + (g.to - g.from) * x * x * (3.0f - 2.0f * x) : g.to;
        }
        L.slides = L.slides || g.now != 0.0f || g.to != 0.0f;
    }
}

engines::ModIn EngineLanes::modOf(const Lane& L, const Slot& s) const {
    engines::ModIn m = L.mod;
    if (L.slides) m.bend += slides_[s.at].now;
    if (!L.parted) return m;
    const int16_t* a = moves_[s.at].apart;
    constexpr float k = 1.0f / NoteMove::kOne;
    for (int i = 0; i < cap::kListenPoints; ++i)
        if (a[i]) m.listen[i] = lean::fclamp(m.listen[i] + (float)a[i] * k, -1.0f, 1.0f);
    m.bend += (float)a[NoteMove::kBend] * k;
    return m;
}

void EngineLanes::renderVoices(Lane& L, float* l, float* r, int n) {
    // one engine call per set of notes that share a patch and move alike
    int calls = 0;
    void* vs[cap::kLaneVoices];
    int8_t at[cap::kLaneVoices];
    for (uint32_t left = L.taken; left;) {
        const Slot& s = L.slots[__builtin_ctz(left)];
        int nv = 0;
        for (uint32_t t = left; t; t &= t - 1) {
            const int k = __builtin_ctz(t);
            if (alike(L, L.slots[k], s)) {
                vs[nv] = L.slots[k].v;
                at[nv++] = (int8_t)k;
                left &= ~(1u << k);
            }
        }
        const uint32_t alive = L.parted || L.slides ? L.d->render(vs, nv, patchOf(L, s), modOf(L, s), l, r, n)
                                                    : L.d->render(vs, nv, patchOf(L, s), L.mod, l, r, n);
        ++calls;
        for (int i = 0; i < nv; ++i)
            if (!((alive >> i) & 1)) drop(L.index, at[i], true);
    }
    L.calls = (uint8_t)calls;
}

void EngineLanes::render(int lane, float* l, float* r, int n) {
    Lane& L = lanes_[lane];
    if (L.slides && n > kGlide) {
        render(lane, l, r, kGlide);
        return render(lane, l + kGlide, r + kGlide, n - kGlide);
    }
    if (L.rest) playRest(L, l, r, n);
    const bool fades = pool_->fadesPlaying(&L) > 0;   // voices the pool took from this lane
    if (!L.d || (sounding(lane) == 0 && !L.own.v && !fades)) {
        if (fades) playFades(L, l, r, n);   // the engine is gone: its fade ends all the same
        colour(L, nullptr, nullptr, l, r, n);   // its tail
        L.clock += (uint32_t)n;   // in silence too
        return;
    }
    float bl[kSeg], br[kSeg];
    const bool mono = (L.d->flags & engines::kMono) != 0;
    memset(bl, 0, sizeof bl);
    if (!mono) memset(br, 0, sizeof br);
    float* const side = mono ? nullptr : br;
    if (L.slides) slideOn(L);
    if (L.d->flags & engines::kReadsStrip) playOpen(L, bl, side, n);
    renderVoices(L, bl, side, n);
    if (fades) playFades(L, bl, side, n);
    if (!(fabsf(bl[n - 1]) < kGone && (mono || fabsf(br[n - 1]) < kGone))) endGone(L, bl, side);
    colour::level(L.cs, bl, side, n);
    colour(L, bl, side, l, r, n);
    L.clock += (uint32_t)n;
}

bool EngineLanes::busy(int lane) const {
    const Lane& L = lanes_[lane];
    return L.voices || L.own.v || L.fade >= 0 || L.rest > 0 || pool_->fadesPlaying(&L) > 0 || colour::ringing(L.cs);
}

float EngineLanes::cost(int lane) const {
    const Lane& L = lanes_[lane];
    const int v = sounding(lane) + (L.own.v ? 1 : 0);
    const float parted = (L.parted || L.slides) && L.calls > 1 ? (float)(L.calls - 1) * kPartUnits : 0.0f;
    return (L.d && v ? L.d->cost(L.base.b) * (float)v : 0.0f) + parted + (busy(lane) ? colour::cost(L.cp) : 0.0f);
}

bool EngineLanes::Lane::voiceHeld(const void* voice) const {
    for (const Slot& s : slots)
        if (s.v == voice) return s.held;
    return false;
}

float EngineLanes::Lane::voiceLevel(const void* voice) const {
    return (d && d->level ? d->level(voice) : 1.0f) * outGain();
}

void EngineLanes::Lane::fadeVoice(void* voice, float* l, float* r, int frames) {
    const Slot* s = nullptr;
    for (const Slot& x : slots)
        if (x.v == voice) s = &x;
    if (!s || !d) return;
    const bool mono = (d->flags & engines::kMono) != 0;
    void* vs[1] = {voice};
    const engines::ModIn m1 = host->modOf(*this, *s);
    for (int i = 0; i < frames; i += kSeg) {
        const int m = frames - i < kSeg ? frames - i : kSeg;
        d->render(vs, 1, host->patchOf(*this, *s), m1, l + i, mono ? nullptr : r + i, m);
    }
    // the fade buffers start at zero: r is the mono voice again
    if (mono)
        for (int i = 0; i < frames; ++i) r[i] += l[i];
}

}   // namespace audio
