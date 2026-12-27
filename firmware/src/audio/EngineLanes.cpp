#include "core/capacity/Voices.h"
#include "audio/EngineLanes.h"

#include "lean/LeanDsp.h"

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

DBOY_COLD void EngineLanes::init(float sampleRate, VoicePool* pool, const SharedTables* tables, const app::SampleLib* samples, uint32_t arenaBytes) {
    sr_ = sampleRate;
    pool_ = pool;
    (void)lean::pdTables();   // built here: on the first note of PRISM's PD model it would be 2,049 sines in the audio interrupt
    uint32_t arena = arenaBytes;   // SDRAM per lane (C3: taken in init only), the most any registered engine asks for
    for (int i = 0; i < engines::count(); ++i) if (engines::at(i)->arenaBytes > arena) arena = engines::at(i)->arenaBytes;
    for (int i = 0; i < cap::kLanes; ++i) {
        Lane& L = lanes_[i];
        L.host = this;
        L.index = i;
        delete[] static_cast<unsigned char*>(L.arena);   // a second init (a host test) replaces, not leaks
        L.arena = arena ? new unsigned char[arena] : nullptr;
        arenaBytes_ = arena;
        L.ctx = engines::HitCtx{sampleRate, tables, samples, L.arena, banks_};
        colour::reset(L.cs);
        endFade(L);
        L.heard = false;
    }
    for (Lane& L : lanes_) L.shared = -1;
    for (Locked& k : locked_) k.lane = -1;
}

void EngineLanes::bind(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues, int voices, uint32_t gen) {
    Lane& L = lanes_[lane];
    if (!L.d && L.id == engine && L.compiled && L.gen == gen) { L.values = values; L.colourValues = colourValues; return; }   // a silent or sampler lane as it was: no lookup
    const EngineDesc* d = engines::find(engine);
    if (!d) { bindSilent(lane, engine, values, colourValues, gen); return; }
    bind(lane, d, values, colourValues, voices, gen);
}

void EngineLanes::bindSilent(int lane, core::UnitId engine, const int16_t* values, const int16_t* colourValues, uint32_t gen) {
    Lane& L = lanes_[lane];   // the id is kept so a later bind of the same id changes nothing; COLOUR still compiles (a tail may ring)
    if (L.id != engine || L.d) { stopAll(lane); L.id = engine; L.d = nullptr; L.compiled = false; }
    L.values = values;
    L.colourValues = colourValues;
    if (L.gen != gen || !L.compiled) { L.gen = gen; compile(L); }
}

void EngineLanes::bind(int lane, const EngineDesc* d, const int16_t* values, const int16_t* colourValues, int voices, uint32_t gen) {
    Lane& L = lanes_[lane];
    if (d->arenaBytes > arenaBytes_) { bindSilent(lane, d->id, values, colourValues, gen); return; }   // more arena than init took: never a write past it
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

// COLOUR's patch is about to change: what plays now goes into a free fade, if the lane is heard and there is one (else the change steps).
colour::Fade* EngineLanes::keepColour(Lane& L) {
    if (!L.heard || L.fade >= 0 || (L.d && !sounding(L.index))) return nullptr;
    for (colour::Fade& f : fade_)
        if (!f.left) { f.was = L.cp; f.pan = L.pan(); return &f; }
    return nullptr;
}

void EngineLanes::fadeColour(Lane& L, colour::Fade* f) {   // it has changed
    if (!f || colour::same(f->was, f->pan, L.cp, L.pan())) return;
    if (!L.d && !f->was.parts && !L.cp.parts) return;   // (a sampler lane's plain gain: its host glides it)
    L.fade = (int8_t)(f - fade_);
    colour::begin(*f, L.cs, L.cp);
}

void EngineLanes::fading(Lane& L, const float* inL, const float* inR, float* l, float* r, int n) {
    colour::Fade& f = fade_[L.fade];
    if (inL) colour::processFade(f, L.cs, L.cp, !L.colourValues || faderOutside_ ? L.gain : 1.0f, sr_, inL, inR, l, r, n);
    else { f.left = 0; colour::process(L.cs, L.cp, sr_, nullptr, nullptr, l, r, n); }
    if (!f.left) L.fade = -1;
}

void EngineLanes::compile(Lane& L) {
    colour::Fade* const kept = keepColour(L);
    changes_ += kChangeUnits;
    L.stale = L.d && L.values;
    if (L.stale) {
        if (!(L.d->flags & engines::kDearCompile)) freshen(L);
        else if (!L.compiled) memset(L.base.b, 0, L.d->patchBytes);   // (it may be asked its cost before its turn: not from another engine's patch)
    }
    if (L.colourValues) {
        layColour(L, ~0u);
    } else {   // no COLOUR here (the instrument applies the sound's level and sends itself): a plain gain
        L.cp = colour::Patch{};
        L.cp.gainL = L.cp.gainR = L.gain;
    }
    fadeColour(L, kept);
    L.compiled = true;
}

void EngineLanes::layColour(Lane& L, uint32_t moved) {
    if (faderOutside_) {   // COLOUR at 0 dB: the sound's LEVEL is the instrument's fader, after the amp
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
    // FILTER: halfway there each block, by at most kSweepStep (a filter thrown further at once spits out what it held), and it lets go once home
    const float to = filter * colour::kSweepOct, next = L.cs.sweep + lean::fclamp((to - L.cs.sweep) * 0.5f, -kSweepStep, kSweepStep);
    L.cs.sweep = to == 0.0f && fabsf(next) < 0.01f ? 0.0f : next;
    const bool swept = to != 0.0f || L.cs.sweep != 0.0f;
    if (swept != L.swept) {
        colour::Fade* const kept = keepColour(L);
        L.swept = swept;
        layColour(L, 0);
        fadeColour(L, kept);
    }
    // LEVEL and PAN: COLOUR gives its pan up to the gains here, and takes it back once they rest on the knob. Never during a cross-fade: its old
    // patch has the pan as it was
    const float knob = (float)L.colourValues[colour::PAN] * 0.001f, at = lean::fclamp(knob + pan, -1.0f, 1.0f), g = 1.0f + level;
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

// RESO: halfway there each block, as FILTER
DBOY_COLD void EngineLanes::ring(Lane& L, float reso) {
    const float next = 0.5f * (L.cs.ring + lean::fastExp2(4.0f * reso));   // count-ok: the knob's four octaves of Q
    L.cs.ring = reso == 0.0f && fabsf(next - 1.0f) < 0.01f ? 1.0f : next;
}

bool EngineLanes::fader(int lane, int n, bool silent, fx::lane::Pan& p) {
    Lane& L = lanes_[lane];
    if (!L.outside || !L.swayed) return false;
    if (silent) { L.swayL = L.swayToL; L.swayR = L.swayToR; L.swayLeft = 0; return false; }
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
    const bool bare = inL && L.fade < 0 && colour::bare(L.cp);   // nothing in COLOUR but its gain: the input itself, no pass of its own
    if (!inL && L.fade < 0 && !colour::ringing(L.cs)) {   // silent: the gains are there when it sounds again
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
            const float k = 1.0f / (float)L.swayLeft, dl = (L.swayToL - L.swayL) * k, dr = (L.swayToR - L.swayR) * k, cl = dl * cut, cr = dr * cut;
            for (int i = 0; i < glide; ++i) { l[off + i] += xl[i] * (gl += cl); r[off + i] += xr[i] * (gr += cr); }
            L.swayLeft -= glide;
            L.swayL = L.swayLeft ? L.swayL + dl * (float)glide : L.swayToL;
            L.swayR = L.swayLeft ? L.swayR + dr * (float)glide : L.swayToR;
            gl = L.swayL * cut;
            gr = L.swayR * cut;
        }
        for (int i = glide; i < m; ++i) { l[off + i] += xl[i] * gl; r[off + i] += xr[i] * gr; }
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
    paused_ = !paused_ && changes_ > 2.0f * kChangeUnits;   // several moved at once: that block has enough to do (never two in a row, or a steady movement would keep them waiting)
    for (int i = 0; !paused_ && i < cap::kLanes; ++i) {
        turn_ = turn_ + 1 < cap::kLanes ? turn_ + 1 : 0;
        if (lanes_[turn_].stale) { freshen(lanes_[turn_]); break; }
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
    for (int k = 0; k < cap::kVoices; ++k) if (locked_[k].lane < 0) return k;
    return -1;
}

void EngineLanes::unlock(Lane& L, Slot& s) {
    const int8_t k = s.patch;
    if (k < 0) return;
    s.patch = -1;
    for (const Slot& o : L.slots) if (o.v && o.patch == k) return;   // (a kept one its other notes still play)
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
            if (k < 0) return;   // (never: a patch is held by a voice, and this one holds none)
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

void EngineLanes::stopAll(int lane) { for (int j = 0; j < cap::kLaneVoices; ++j) drop(lane, j, true); }

DBOY_COLD void EngineLanes::leave(int lane, float l, float r) {
    Lane& L = lanes_[lane];
    stopAll(lane);
    endFade(L);
    colour::reset(L.cs);   // (its tail is in that last sample)
    L.heard = false;
    L.restL = l;
    L.restR = r;
    L.rest = l != 0.0f || r != 0.0f ? kRest : 0;
}

// An engine's voice whose sound is no number, or 60 dB over full scale (a filter gone, not a level turned up), would ring so for good: some engines
// keep what rings for the next note, and with the shared effects asleep nothing stands between a lane and the output. Where a filter is gone the
// block's last sample is too, so render() looks at that one. The lane's voices go back to the pool, which zeroes the one the next note takes, and
// the block is silent before COLOUR hears it.
__attribute__((noinline)) void EngineLanes::endGone(Lane& L, float* l, float* r) {
    ++goneEnded_;
    stopAll(L.index);
    memset(l, 0, kSeg * sizeof(float));
    if (r) memset(r, 0, kSeg * sizeof(float));
}

__attribute__((noinline)) void EngineLanes::playRest(Lane& L, float* l, float* r, int n) {
    if (L.after < kTailWorth) { L.rest = 0; return; }
    const float k = 1.0f / ((float)kRest * L.after);   // (the new sound's fader is on already)
    for (int i = 0; i < n && L.rest > 0; ++i) {
        const float g = (float)--L.rest * k;
        l[i] += L.restL * g;
        r[i] += L.restR * g;
    }
}

void EngineLanes::endAll(int lane) {
    for (int j = 0; j < cap::kLaneVoices; ++j) {
        void* v = lanes_[lane].slots[j].v;
        if (v && !pool_->end(v)) drop(lane, j, true);   // (every fade busy: it stops dead)
    }
}

const engines::EngineDesc* EngineLanes::compileSpare(int lane, const int16_t* values) {
    Lane& L = lanes_[lane];
    L.shared = -1;   // (what the last chord plays is no copy of the next one's)
    const engines::EngineDesc* d = L.d;   // (read once: the interrupt may rebind the lane meanwhile)
    if (d) d->compile(values, L.ctx, spare_[lane].b);
    return d;
}

// The slot the lane gives up first, by StealRank (audio/VoicePool.h: the quietest falling voice, else the quietest held one), or -1 with nothing
// sounding; n: how many sound.
int EngineLanes::firstToLose(const Lane& L, int& n) const {
    int pick = -1;
    n = 0;
    StealRank best{};
    const bool falls = (L.d->flags & engines::kDecaysHeld) != 0;
    for (int j = 0; j < cap::kLaneVoices; ++j) {
        const Slot& s = L.slots[j];
        if (!s.v) continue;
        ++n;
        if (L.d->flags & engines::kOneObject) return j;   // (one voice: nothing to rank)
        const StealRank k = StealRank::of(s.held, falls, L.d->level ? L.d->level(s.v) : 1.0f, s.order);
        if (pick < 0 || k.before(best)) { pick = j; best = k; }
    }
    return pick;
}

// A chord lane's released note rings out in a voice no lane needs, over the lane's VOICES (which count the notes played, and what the governor
// leaves it): cut at the next chord, a pad's tail never lasted longer than the gap. A lane of one voice stays mono: its next note takes the
// last one over. A tail under kTailWorth, or one chord more than VOICES, is not worth a voice; the last kSpareVoices stay free for new notes,
// and the tails lent in a block cost no more than the room the host left (setTailRoom).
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

int32_t EngineLanes::start(int lane, const core::NoteEvent& ev, const int16_t* locked, bool spare) {
    Lane& L = lanes_[lane];
    if (!L.d) return kNoVoice;
    // the slot: a kOneObject engine re-strikes the one it has; at the lane's VOICES the first to lose is taken in place
    int n = 0, pick = firstToLose(L, n);
    bool restrike = pick >= 0 && ((L.d->flags & engines::kOneObject) || n >= L.cap);
    if (restrike && lendTail(L, pick, n)) restrike = false;   // the tail rings on, the note takes a spare voice
    if (!restrike) {
        pick = -1;
        for (int j = 0; j < cap::kLaneVoices && pick < 0; ++j) if (!L.slots[j].v) pick = j;
        if (pick < 0) return kNoVoice;
        bool foreign = false;
        void* v = pool_->acquire(&L, pick, &foreign);
        int own = -1;
        if (!v) {
            v = pool_->victim(&L, own);
            if (!v) return kNoVoice;
            if (own >= 0) pick = own;   // one of this lane's: taken in place, as a re-strike
            else pool_->give(v, &L, pick, &foreign);
        }
        if (own < 0) {
            memset(v, 0, L.d->voiceBytes);   // C3: the pool zeroes a voice when it binds it to an engine; all-zero is idle for every engine
            L.slots[pick].v = v;
            L.taken |= 1u << pick;
            ++L.voices;
        }
    }
    Slot& s = L.slots[pick];
    unlock(L, s);
    if (locked || spare) {   // the note's own patch; with every one taken (each voice holds one) it plays the lane's
        const bool same = spare && L.shared >= 0 && L.sharedShed == L.shedEngine;   // the chord's note before this one brought it in
        const int k = same ? L.shared : freeLocked();
        if (same) s.patch = (int8_t)k;
        else if (k >= 0) {
            if (spare) {   // made a step ahead (P11)
                memcpy(locked_[k].p.b, spare_[lane].b, L.d->patchBytes);
                L.shared = (int8_t)k;
                L.sharedShed = L.shedEngine;
            }
            else L.d->compile(locked, L.ctx, locked_[k].p.b);
            if (L.shedEngine && L.d->shed) L.d->shed(locked_[k].p.b, L.shedEngine);
            locked_[k].lane = (int8_t)lane;
            locked_[k].gen = L.gen;
            s.patch = (int8_t)k;
        }
    }
    if (s.patch < 0) freshen(L);
    s.held = true;
    s.order = ++order_;
    s.at = (int8_t)pool_->index(s.v);
    memset(moves_[s.at].apart, 0, sizeof moves_[s.at].apart);
    slides_[s.at] = Slide();
    pool_->touch(s.v);
    // DRIFT (design L22): the hit's own level, pitch and tone, drawn here around the engine, never inside it. At 0 no draw is made.
    core::NoteEvent e = ev;
    colour::Drift dr;
    if (L.cp.drift > 0.0f) {
        const core::Tick t = ev.origin == core::Origin::Live ? (core::Tick)L.clock : ev.tick;
        const uint8_t ln = (uint8_t)lane;
        namespace pur = core::purpose;
        dr = colour::drift(L.cp, core::rnd(seed_, ln, t, pur::DriftLevel), core::rnd(seed_, ln, t, pur::DriftPitch), core::rnd(seed_, ln, t, pur::DriftTone));
        const int c = e.detune + dr.cents;
        e.detune = (int8_t)(c > 127 ? 127 : c < -128 ? -128 : c);
    }
    L.d->start(s.v, patchOf(L, s), e, L.ctx);
    endFade(L);   // (a hit takes its step's values as they are)
    colour::hit(L.cs, L.cp, (float)ev.vel / 127.0f, dr);
    return (int32_t)((uint32_t)pick << 24 | (s.order & 0xFFFFFFu));
}

void EngineLanes::drift(int lane, core::Tick t, float amount, colour::Drift& d, uint32_t& rStart) const {
    namespace pur = core::purpose;
    const uint8_t ln = (uint8_t)lane;
    d = colour::drift(amount, core::rnd(seed_, ln, t, pur::DriftLevel), core::rnd(seed_, ln, t, pur::DriftPitch), core::rnd(seed_, ln, t, pur::DriftTone));
    rStart = core::rnd(seed_, ln, t, pur::DriftStart);
}

void EngineLanes::release(int lane, int32_t handle) {
    if (handle < 0) return;
    Lane& L = lanes_[lane];
    const int j = (int)((uint32_t)handle >> 24);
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

// The lane's glides, a segment on. Even in pitch but for its two ends, which are rounded.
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
    // one engine call per distinct patch: the base first, then each locked patch the lane's voices hold; and one per note a mover moves by itself
    int calls = 0;
    void* vs[cap::kLaneVoices];
    int8_t at[cap::kLaneVoices];
    for (uint32_t left = L.taken; left;) {
        const Slot& s = L.slots[__builtin_ctz(left)];
        int nv = 0;
        for (uint32_t t = left; t; t &= t - 1) {
            const int k = __builtin_ctz(t);
            if (alike(L, L.slots[k], s)) { vs[nv] = L.slots[k].v; at[nv++] = (int8_t)k; left &= ~(1u << k); }
        }
        const uint32_t alive = L.parted || L.slides ? L.d->render(vs, nv, patchOf(L, s), modOf(L, s), l, r, n) : L.d->render(vs, nv, patchOf(L, s), L.mod, l, r, n);
        ++calls;
        for (int i = 0; i < nv; ++i)
            if (!((alive >> i) & 1)) drop(L.index, at[i], true);   // its tail has ended: back to the pool
    }
    L.calls = (uint8_t)calls;
}

void EngineLanes::render(int lane, float* l, float* r, int n) {
    Lane& L = lanes_[lane];
    if (L.slides && n > kGlide) {   // a glide's pitch moves on this finer grid
        render(lane, l, r, kGlide);
        return render(lane, l + kGlide, r + kGlide, n - kGlide);
    }
    pool_->playFades(&L, l, r, n);   // a voice the pool took from this lane fades out first
    if (L.rest) playRest(L, l, r, n);
    if (!L.d || sounding(lane) == 0) {
        colour(L, nullptr, nullptr, l, r, n);   // only while its own tail rings
        L.clock += (uint32_t)n;   // the lane's time moves on with nothing sounding (an engine's free-running state catches up from it)
        return;
    }
    float bl[kSeg], br[kSeg];
    const bool mono = (L.d->flags & engines::kMono) != 0;
    memset(bl, 0, sizeof bl);
    if (!mono) memset(br, 0, sizeof br);
    L.mod.t = L.clock;
    if (L.slides) slideOn(L);
    renderVoices(L, bl, mono ? nullptr : br, n);
    if (!(fabsf(bl[n - 1]) < kGone && (mono || fabsf(br[n - 1]) < kGone))) endGone(L, bl, mono ? nullptr : br);
    colour::level(L.cs, bl, mono ? nullptr : br, n);   // DRIFT's level (a test while it rests at 1)
    colour(L, bl, mono ? nullptr : br, l, r, n);
    L.clock += (uint32_t)n;
}

bool EngineLanes::busy(int lane) const {
    const Lane& L = lanes_[lane];
    return L.voices || L.fade >= 0 || L.rest > 0 || pool_->fadesPlaying(&L) > 0 || colour::ringing(L.cs);
}

float EngineLanes::cost(int lane) const {
    const Lane& L = lanes_[lane];
    const int v = sounding(lane);
    const float parted = (L.parted || L.slides) && L.calls > 1 ? (float)(L.calls - 1) * kPartUnits : 0.0f;
    return (L.d && v ? L.d->cost(L.base.b) * (float)v : 0.0f) + parted + (busy(lane) ? colour::cost(L.cp) : 0.0f);
}

bool EngineLanes::Lane::voiceHeld(const void* voice) const {
    for (const Slot& s : slots) if (s.v == voice) return s.held;
    return false;
}

float EngineLanes::Lane::voiceLevel(const void* voice) const {
    return (d && d->level ? d->level(voice) : 1.0f) * outGain();
}

void EngineLanes::Lane::fadeVoice(void* voice, float* l, float* r, int frames) {
    const Slot* s = nullptr;
    for (const Slot& x : slots) if (x.v == voice) s = &x;
    if (!s || !d) return;
    const bool mono = (d->flags & engines::kMono) != 0;
    void* vs[1] = {voice};
    const engines::ModIn m1 = host->modOf(*this, *s);
    for (int i = 0; i < frames; i += kSeg) {
        const int m = frames - i < kSeg ? frames - i : kSeg;
        d->render(vs, 1, host->patchOf(*this, *s), m1, l + i, mono ? nullptr : r + i, m);
    }
    if (mono) for (int i = 0; i < frames; ++i) r[i] += l[i];   // (the fade buffers start at zero: r is the mono voice again)
}

}  // namespace audio
