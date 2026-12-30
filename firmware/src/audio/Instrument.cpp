#include "core/capacity/Voices.h"
#include "audio/Instrument.h"

#include "audio/Strip.h"

#include "audio/WaveBanks.h"
#include "engines/Registry.h"
#include "engines/Points.h"
#include "fx/lane/Steps.h"
#include "engines/ColourParams.h"

#include <string.h>

#include <atomic>

#include "app/Arrivals.h"
#include "app/ChordSound.h"
#include "app/Spelling.h"
#include "app/FxSettings.h"
#include "app/LoopHeld.h"
#include "app/MidiMap.h"
#include "app/PresetSound.h"
#include "app/Row.h"
#include "core/Cold.h"
#include "midi/ControlMap.h"
#include "audio/Sounds.h"
#include "lean/LeanDsp.h"
#include "lean/Mix.h"

namespace audio {
static_assert(cost::kLaneFx == cap::kLaneFx, "the ladder has a rung for every slot of a lane");

using namespace app;
namespace snd = sounds;

namespace {
constexpr float kLaneHeadroom = 2.0f;   // about 8 dB under the drums
constexpr float kMasterScale = 0.7f;
constexpr float kAuditionLevel = 0.6f;
// -40 dB after its lane's gain: a quieter falling voice is the first thing a heavy block gives up
constexpr float kTailRung = 0.01f;
// tails ring past their lane's VOICES only under this recent peak
constexpr float kTailPeak = 0.65f;
constexpr float kStartLine = 0.88f;   // the load a block's note starts may reach
// the share of that room given out: a start's cost is known to about a tenth
constexpr float kStartTrust = 0.9f;
constexpr int kStartWait = 16;   // blocks (12 ms): the longest a note waits for room
constexpr int kStartsAlways = 1;   // a full block still starts this many once some wait
constexpr float kQueueUnits = 0.3f;   // per queued note, without a cycle counter
constexpr float kUnitCycles = 1.2f * (float)cost::kPlainCycles;   // cycles a sample
constexpr float kStepFade = 1.0f / 4096.0f;   // a block: the dearest step line fades by a unit in 3 s
constexpr float kLaneLine = 0.80f;   // under this load a lane's detail may be worked out again
constexpr int kLaneWait = 64;   // blocks (46 ms): then it is done anyway
constexpr float kNoLimit = 1e9f;
}   // namespace

DBOY_COLD Instrument::~Instrument() {
    delete seq_;
    delete lanes_;
    delete ring_;
}

DBOY_COLD void Instrument::init(double sampleRate, Project& pj, Transport& tp, const SampleLib& lib) {
    sr_ = sampleRate;
    pj_ = &pj;
    tp_ = &tp;
    lib_ = &lib;
    res_.bind(pj);
    trialOn_ = trialNext_ = -1;
    trialStep_ = kTrialRests;
    syncAll_ = true;
    seenGoal_ = -1;
    stepUnits_ = waitUnits_ = 0.0f;
    samplerPool_.init(cap::kSamplerVoices);
    voicePool_.init(cap::kVoices);
    if (!lanes_) lanes_ = new EngineLanes;
    lanes_->init((float)sampleRate, &voicePool_, &lib);
    lanes_->faderOutside(true);   // LEVEL is the fader after the amp (FxSection)
    for (int i = 0; i < kSounds; ++i) {
        type_[i] = kTypeUnset;
        cap_[i] = 5;
        seenAmp_[i] = 0xFF;
        sampler_[i].init(sampleRate, &samplerPool_);
    }
    audition_.init(sampleRate, &samplerPool_);
    fx_.init((float)sampleRate);
    limit_.prepare((float)sampleRate);
    loud_.prepare((float)sampleRate);
    delete seq_;
    seq_ = new Sequencer(pj, tp, *this);
    seq_->setSampleRate(sampleRate);
    if (!ring_) ring_ = new HitRing;
    seq_->setHitRing(ring_);
    for (int l = 0; l < kSounds; ++l) setLaneFx(l, pj_->sounds[l].slots);
    findMoved();
    syncParts();   // before any request arrives
}

// ---------------------------------------------------------------------------------------------------------------------------------
// main loop -> audio interrupt

bool Instrument::push(const Req& r) {
    const uint32_t h = qHead_;
    if (h - qTail_ >= 32) return false;   // full: a lost preview does not matter, a lost stop takes its count back
    q_[h & 31] = r;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);
    qHead_ = h + 1;
    return true;
}
void Instrument::auditionSample(int sample) { push({ReqAudition, 0, (int16_t)sample}); }
void Instrument::auditionSlice(int sample, int slice) { push({ReqAuditionSlice, (uint8_t)slice, (int16_t)sample}); }
void Instrument::stopSamplers() {
    stopsAsked_ = stopsAsked_ + 1;
    if (!push({ReqStopSamplers, 0, 0})) stopsAsked_ = stopsAsked_ - 1;
}
void Instrument::stopReading(const int16_t* lo, const int16_t* hi, bool engines) {
    readLo_ = lo;
    readHi_ = hi;
    stopsAsked_ = stopsAsked_ + 1;
    if (!push({ReqStopReading, engines, 0})) stopsAsked_ = stopsAsked_ - 1;
}
void Instrument::trySound(int part, const Sound& so, const FxSettings& fx) {
    if (part < 0 || part >= kSounds) return;
    const bool smp = so.engine == core::unit::Sampler;
    // else an engine this build lacks
    if (smp != snd::sampler(*pj_, part) || (!smp && !engines::find(so.engine))) return;
    Trial& t = trial_[trialAt_ ^ 1];
    t.sound = so;
    t.fx = fx;
    trialNext_ = (int8_t)part;
    trialStep_ = kTrialAsked;
}
void Instrument::previewPreset(int part, int preset) {
    Sound so;
    FxSettings fx;
    if (part >= 0 && part < kSounds && presetReady(preset) && presetSound(*pj_, part, preset, so, fx))
        trySound(part, so, fx);
}
void Instrument::trySample(int part, int sample) {
    if (part < 0 || part >= kSounds || !snd::sampler(*pj_, part) || !lib_->plays(sample) || !lib_->items[sample].data) {
        endTrial();
        return;
    }
    Trial& t = trial_[trialAt_ ^ 1];
    t.sound = pj_->sounds[part];
    t.sound.params[0] = (int16_t)sample;
    t.fx = pj_->fx;
    trialNext_ = (int8_t)part;
    trialStep_ = kTrialAsked;
}
void Instrument::endTrial() {
    if (trialOn_ < 0 && trialStep_ == kTrialRests) return;
    trialNext_ = -1;
    trialStep_ = kTrialAsked;
}
void Instrument::stopAllSound() {
    stopsAsked_ = stopsAsked_ + 1;
    if (!push({ReqStop, 0, 0})) stopsAsked_ = stopsAsked_ - 1;
}

int Instrument::allocNote(int part, int midi, bool live) {
    for (int k = 0; k < kNotes; ++k) {
        Note& n = notes_[part][k];
        if (n.used) continue;
        n.used = true;
        n.live = live;
        n.gen = (uint16_t)((n.gen + 1) & 0x3FF);
        if (n.gen == 0) n.gen = 1;
        n.midi = (int8_t)midi;
        n.voice = -1;
        n.order = noteOrder_++;
        return k;
    }
    return -1;
}

bool Instrument::queue(const Ev& e) {
    if (nev_ >= kChordNotes) return false;
    ev_[nev_++] = e;
    if (e.on) {
        struck_ |= 1u << e.part;
        starts_ |= 1u << e.part;
    }
    return true;
}

void Instrument::endPreview() {
    for (PreviewNote& p : preview_) {
        if (p.state == 1 && previewPart_ >= 0) endLaneNote(previewPart_, p.slot, p.gen);
        p.state = 2;
        p.midi = -1;
    }
    previewPart_ = -1;
}

DBOY_COLD BarNow Instrument::barNow(int frames) const { return seq_->barNow(frames); }

DBOY_COLD void Instrument::placeFx(int frames) {
    seq_->songChord(fx_.laneChord(), fx::lane::Place::kNotes);
    fx_.setPlace(seq_->placeBeat(frames), tp_->playing != 0 && seq_->begun(), frames);
}

Follow Instrument::followOf(int lane, int role) const {
    return gridOf(lensOf(pj_->grounds[tp_->pat < kGrounds ? tp_->pat : 0].lanes[lane], (uint8_t)role, false));
}

// Must run before this block's sounds are bound.
DBOY_COLD void Instrument::takeTrial() {
    trialStep_ = kTrialRests;
    endPreview();
    const int was = trialOn_, to = trialNext_;
    bool held = false;
    for (int k = 0; k < 2; ++k) {
        const int p = k ? to : was;
        if (p < 0 || (k && to == was)) continue;
        const Sound& a = sound(p);
        const Sound& b = p == to ? trial_[trialAt_ ^ 1].sound : pj_->sounds[p];
        // loaded: it plays on
        if (a.engine == b.engine && a.trim == b.trim && !memcmp(a.params, b.params, sizeof a.params) &&
            !memcmp(a.colour, b.colour, sizeof a.colour)) {
            held = true;
            continue;
        }
        const bool varied = a.engine == b.engine && a.preset == b.preset;   // its live knobs alone: a held note goes on
        for (int i = 0; i < kNotes; ++i) {
            Note& n = notes_[p][i];
            if (!n.used || n.voice < 0) continue;
            if (varied) {
                held = true;
                continue;
            }
            lanes_->release(p, (int32_t)(uint32_t)n.group);
            n.voice = -1;
            Ev e;
            e.on = 1;
            e.part = (uint8_t)p;
            e.note = (uint8_t)i;
            e.gen = n.gen;
            e.vel = 100.0f / 127.0f;
            e.live = 1;
            if (queue(e)) held = held || p == to;
            else n.used = false;
        }
    }
    trialAt_ ^= 1;
    trialOn_ = (int8_t)to;
    const Trial& t = trial_[trialAt_];
    if (to >= 0) {
        const LaneHead& h = pj_->grounds[tp_->pat < kGrounds ? tp_->pat : 0].lanes[to];
        const auto base = [&](int root, uint8_t role) {   // the note the lane's 0 is
            return followOf(to, role) == Follow::Free ? root : laneTonic(root, pj_->key);
        };
        trialShift_ = (int8_t)(base(rootWith(h, pj_->sounds[to], t.sound, engines::paramsOf), t.sound.role) -
                               base(h.root, pj_->sounds[to].role));
    }
    if (to < 0) {
        res_.lift(pj_->fx);
        return;
    }
    res_.lay(to, t.sound, !memcmp(&t.fx, &pj_->fx, sizeof t.fx) ? pj_->fx : t.fx);
    if (held) return;
    // three notes up the key's chord (a drum: its own note), unless the lane plays first
    const LaneHead& h = pj_->grounds[tp_->pat < kGrounds ? tp_->pat : 0].lanes[to];
    const bool drum = roleDesc(t.sound.role).autoFollow == Follow::Free && t.sound.role != 0;
    const int root = drum ? h.root : h.root - h.root % 12 + pj_->key,
              third = scaleHas(pj_->scale, 3) && !scaleHas(pj_->scale, 4) ? 3 : 4;
    const int up[3] = {0, drum ? 0 : third, drum ? 0 : 7};
    const uint64_t from = clock_ + (tp_->playing ? (uint64_t)(60.0 / bpm() * sr_) : 0u);
    previewPart_ = to;
    for (int k = 0; k < 3; ++k) {
        preview_[k].midi = (int8_t)(drum ? root : scaleNote(root + up[k], pj_->key, pj_->scale));
        preview_[k].at = from + (uint64_t)(k * 0.18 * sr_);
        preview_[k].off = preview_[k].at + (uint64_t)(0.16 * sr_);
        preview_[k].state = k && t.sound.engine == core::unit::Sampler ? 2 : 0;   // the sample is heard once
        preview_[k].slot = -1;
    }
}

DBOY_COLD void Instrument::hear(int sample, int slice) {
    if (!lib_->plays(sample)) return;
    const SampleItem& it = lib_->items[sample];
    if (!it.data || it.length < 2 || !it.rate) return;
    SampleHit h;
    h.smp = &it;
    h.data = it.data;
    h.length = it.length;
    h.start = 0;
    h.end = it.length - 1;
    h.step = (double)it.rate / sr_;
    h.attack = 0.001f;
    h.decayTau = 1.0f;
    h.sustain = 1.0f;
    h.releaseTau = 0.01f;
    h.level = kAuditionLevel * fileGain(it);
    h.cutoff = h.peak = 18000.0f;
    if (slice >= 0) {
        const SliceMap* sm = findSlices(*pj_, sample);
        if (!sm || slice >= sm->count || sm->frames != it.length) return;
        h.start = sm->s[slice].start;
        h.end = slice + 1 < sm->count ? sm->s[slice + 1].start : it.length - 1;
        h.reverse = (sm->s[slice].flags & SLICE_REVERSE) != 0;
        h.step *= pow(2.0, sm->s[slice].pitch / 12.0);
        h.level *= sm->s[slice].level / 127.0f;
    }
    audition_.stopAll();
    audition_.start(h, 2, 0);
}

void Instrument::stopSamples() {
    for (int p = 0; p < kSounds; ++p) sampler_[p].stopAll();
    audition_.stopAll();
    endSampleEngines();
}
void Instrument::endSampleEngines() {
    for (int p = 0; p < kSounds; ++p) {
        const engines::EngineDesc* d = lanes_->engine(p);
        if (d && (d->flags & engines::kNeedsSamples)) lanes_->endAll(p);
    }
}

DBOY_COLD void Instrument::takeRequests() {
    while (qTail_ != qHead_) {
        const Req r = q_[qTail_ & 31];
        __atomic_signal_fence(__ATOMIC_SEQ_CST);
        qTail_ = qTail_ + 1;
        switch (r.type) {
            case ReqAudition: hear(r.a, -1); break;
            case ReqAuditionSlice: hear(r.a, r.part); break;
            case ReqStop:
                sendAllOff();
                for (MidiHeld& m : held_) {
                    if (m.used && m.sent) sendOff(m.handle);
                    m.used = false;
                }
                sustain_ = 0;
                for (int p = 0; p < kSounds; ++p) {   // a bend held through a load would detune the next project
                    ctlBend(p, 0.0f);
                    ctlWheel(p, 0.0f);
                    ctlPressure(p, 0.0f);
                }
                endPreview();
                for (int p = 0; p < kSounds; ++p) {
                    for (int k = 0; k < kNotes; ++k) endLaneNote(p, k);
                }
                stopSamples();
                stopsTaken_ = stopsTaken_ + 1;
                break;
            case ReqStopSamplers:
                stopSamples();
                stopsTaken_ = stopsTaken_ + 1;
                break;
            case ReqStopReading:
                for (int p = 0; p < kSounds; ++p) sampler_[p].stopReading(readLo_, readHi_);
                audition_.stopReading(readLo_, readHi_);
                if (r.part) endSampleEngines();   // only they know which memory their notes read, so all end
                stopsTaken_ = stopsTaken_ + 1;
                break;
            default: break;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------

// Two semitones.
constexpr float kWheelOct = 2.0f / 12.0f;
void Instrument::ctlBend(int p, float v) {
    wheelBend_[p] = v * kWheelOct;
    layBend(p);
}
void Instrument::layBend(int p) {
    mod_[p].bend = wheelBend_[p] + moverBend_[p];
    lanes_->setMod(p, mod_[p]);
    sampler_[p].setBend(mod_[p].bend);
}
void Instrument::ctlWheel(int p, float v) {
    movers_.wheel(p, v);
    sampler_[p].setWheel(v);
}
void Instrument::ctlPressure(int p, float v) { movers_.touch(p, v); }

fx::lane::LaneScope* Instrument::scopeOf(int lane) {
    fx::lane::LaneScope* s = lane >= 0 && lane < fx::lane::LaneScope::kRings ? fx_.scope() : nullptr;
    if (!s) return s;
    s->ask();
    if (lane < kSounds) s->level(lane, snd::levelOf(0, sound(lane).trim));
    return s;
}

float Instrument::laneGain(int p, const int16_t* colour) const {
    return snd::levelOf(colour[engines::colour::LEVEL], sound(p).trim);
}

// One walk for all: a walk per part took a twentieth of a block.
void Instrument::takenAt(int level, Taken& out) {
    for (ActionMask& a : out.actions) a = 0;
    for (int i = 0; i < kSounds; ++i) out.sound[i] = desc_[i];
    for (int s = 0; s < level && s < ladder_.count; ++s) {
        const cost::Step& st = ladder_.steps[s];
        out.actions[st.part] |= cost::bit(st.action);
        if (st.part < kSounds) cost::apply(desc_[st.part], st.action);
    }
    for (int i = 0; i < kSounds; ++i) {
        const cost::PartState whole = out.sound[i];
        out.sound[i] = desc_[i];
        static_cast<cost::PartState&>(desc_[i]) = whole;
    }
}

// eff is this block's from here on. Compares only the sounds the main loop (watch) and the song's knobs name, and all
// where a change must not come late: with a note played now, after a step line, while TEMP glides home, when other
// sounds came. If the main loop doesn't watch, sounds are compared in turn, and all of them the block before a step's
// notes.
void Instrument::findMoved() {
    // in the next block or this one; in this one
    const bool soon = seq_ && seq_->lineAhead(2 * (int)blockFrames_), step = soon && seq_->lineAhead((int)blockFrames_);
    const bool busy = nev_ > 0 || step;
    const uint8_t from = (uint8_t)(tp_->song.landed + tp_->kit.landed + tp_->songKit.on);
    landed_ = from != soundsFrom_;
    soundsFrom_ = from;
    if (landed_ || heardRun_ != tp_->playGen) {
        heardRun_ = tp_->playGen;
        forgetNotes(~0u);
    }
    const bool watched = watched_ > 0;
    if (watched) watched_ = (uint8_t)(watched_ - 1);
    const bool every = everywhere_ || res_.laid() || nev_ > 0 || (!watched && (step ? !lookedAhead_ : soon)) ||
        wasStep_ || landed_ || syncAll_ || binding_ > 0 || tp_->temp.spread || tp_->temp.gliding || found_;
    lookedAhead_ = soon && !step;
    wasStep_ = step;
    const uint32_t told = told_ | tp_->knobs.touched,
                   look = every ? Resolver::kEvery
        : watched               ? told
                                : res_.inTurn() | told;
    told_ = 0;
    tp_->knobs.touched = 0;
    // A pedal can move a knob on every lane: they follow one a block, and none in a block that starts a step's notes.
    // All at once when it is parked, or when notes wait for this block's sounds (binding_).
    looked_ = look || step;
    if (!looked_) {
        moved_ = 0;
        found_ = false;
        res_.stand();
        return;
    }
    moved_ = res_.recompose(!tp_->temp.spread || binding_ > 0 ? kSounds : busy ? 0 : 1, look);
    found_ = moved_ & ~told;   // often several move: the next block compares all
    if (tp_->temp.spread && !res_.waiting()) tp_->temp.spread = 0;
    for (uint32_t m = res_.takeRest(); m; m &= m - 1) {
        const int p = __builtin_ctz(m);
        const bool moves = MoverHost::anyLive(sound(p).movers);
        if (moves && !((movable_ >> p) & 1u)) movers_.skip(p);   // a hit from before it had a mover does not count
        movable_ = (movable_ & ~(1u << p)) | (uint32_t)moves << p;
        slotsDue_ |= 1u << p;
    }
}

void Instrument::watch() {
    if (!seq_) return;
    // racing the interrupt, this names a sound too many, never one too few
    if (const uint32_t m = res_.moved()) told_ = told_ | m;
    watched_ = kWatchHolds;
}

void Instrument::syncParts() {
    const int goal = governor_.level() > level_ ? governor_.level() : level_;
    const uint32_t banksGen = banks_ ? banks_->gen() : 0u;
    if (!looked_ && !syncAll_ && !slotsMoved_ && !owed_ && fx_.ampHeld() == seenHeld_ && level_ == seenLevel_ &&
        goal == seenGoal_ && banksGen == banksSeen_ && snd::idle(*pj_) == seenIdle_)
        return;
    if (!looked_ && !syncAll_) res_.still();
    // The governor keeps its level over a new ladder, so a knob turned under load does not hand the CPU back at once.
    bool changed[kSounds], anyChanged = false;
    snd::setAmpHeld(*pj_, fx_.ampHeld());
    const uint8_t heldMoved = snd::ampHeld(*pj_) ^ seenHeld_;
    seenHeld_ = snd::ampHeld(*pj_);
    // Only the load control asks prices: while it takes nothing, a landed song's or kit's sounds are priced one a
    // block.
    const bool rests = !(level_ | goal) && !syncAll_, later = rests && landed_;
    const uint32_t due = later ? 0u : rests ? owed_ & (0u - owed_) : owed_;
    for (int i = 0; i < kSounds; ++i) {
        const uint8_t amp = (uint8_t)snd::ampModel(*pj_, i);
        const int16_t trim = sound(i).trim;
        changed[i] = amp != seenAmp_[i] || trim != seenTrim_[i] || ((heldMoved >> i) & 1) || ((moved_ >> i) & 1) ||
            ((slotsMoved_ >> i) & 1);
        const uint32_t bit = 1u << i;
        if (!changed[i] && !(due & bit)) continue;
        seenAmp_[i] = amp;
        seenTrim_[i] = trim;
        const bool whole = syncAll_ || (due & bit) || (res_.dirty(i) & ~Resolver::kColourWords);
        // all that is read while nothing is taken
        if (whole && later) {
            desc_[i].voices = sound(i).voices;
            owed_ |= bit;
        } else if (whole) {
            desc_[i] = partDesc(*pj_, i, sound(i));
            owed_ &= ~bit;
        }
        // COLOUR alone costs no compile
        else if (!(owed_ & bit))
            recolourDesc(*pj_, i, sound(i), desc_[i]);
        if (!(owed_ & bit) && (whole || ((slotsMoved_ >> i) & 1))) {
            fx::lane::Units u = fx::lane::unitsOf(fx_.lanes().settings(i), slotOpened_[i]);
            for (int k = 0; k < cap::kLaneFx; ++k)
                if ((offOf(i) >> k) & 1) u.full[k] = u.lite[k] = 0.0f;
            cost::setSlots(desc_[i], u.full, u.lite, u.last);
        }
        anyChanged |= changed[i];
    }
    const uint8_t fxMask = fxDesc(*pj_).fx;
    bool ladderMoved = false;
    if (!owed_ && (due || anyChanged || fxMask != seenFx_ || snd::idle(*pj_) != seenIdle_)) {
        seenFx_ = fxMask;
        seenIdle_ = snd::idle(*pj_);
        uint32_t h = cost::kSignatureSeed;
        for (int i = 0; i < kSounds; ++i) h = cost::signature(desc_[i], h);
        h = cost::signature(snd::idle(*pj_), cost::signature(fxMask, h));
        if (h != ladderSig_) {
            ladderSig_ = h;
            // desc_ is up to date: working it out again is half of a kit landing's cost
            buildLadder(*pj_, desc_, ladder_);
            if (level_ > ladder_.count) level_ = ladder_.count;
            ladderMoved = true;
        }
    }
    if (level_ != seenLevel_) {
        seenLevel_ = level_;
        ladderMoved = true;
    }
    // Effects (the ladder's last part) and voices go at once, ahead of the lanes' detail (nextLevel): both save from
    // this block.
    const bool goalMoved = ladderMoved || goal != seenGoal_;
    Taken wanted, taken;   // at the governor's level, and at the one the lanes' detail has reached
    if (goalMoved || anyChanged) takenAt(goal, wanted);
    if (goalMoved) {
        seenGoal_ = goal;
        for (int i = 0; i < kSounds && !ladderMoved; ++i)   // a pass over every lane costs a twentieth of a block
            if (wanted.sound[i].voices != cap_[i]) changed[i] = anyChanged = true;
        fx_.setDegrade(wanted.actions[kSounds], wanted.actions);
    }
    if (goalMoved || slotsMoved_) {
        for (int i = 0; i < kSounds; ++i)
            fx_.shedLane(i, (uint8_t)(desc_[i].slotsMask[wanted.sound[i].slots] | offOf(i)),
                         wanted.sound[i].slotsLite ? desc_[i].slotsLiteMask : 0);
        slotsMoved_ = 0;
    }
    const bool banksMoved = banksGen != banksSeen_;   // a PRISM lane must take its Ref again
    // Most blocks stop here. anyChanged covers recompose's moved bits: engine, voices, LEVEL and DUCK too.
    if (pj_->fx.comp[app::kFxDuckSource] != duckSource_) {
        duckSource_ = pj_->fx.comp[app::kFxDuckSource];
        fx_.setDuckSource(duckSource_);
        syncAll_ = true;
    }
    if (!syncAll_ && !anyChanged && !ladderMoved && banksGen == banksSeen_) return;
    const bool all = syncAll_ || ladderMoved || banksMoved, first = syncAll_;
    syncAll_ = false;
    if (goal != level_ && (anyChanged || ladderMoved)) takenAt(level_, taken);
    const Taken& now = goal == level_ ? wanted : taken;
    for (int i = 0; i < kSounds; ++i) {
        if (!all && !changed[i]) continue;
        const core::UnitId kind = sound(i).engine;
        // end what the old instrument plays (its tails ring out)
        if (type_[i] != kind) {
            if (type_[i] == core::unit::Sampler) sampler_[i].stopAll();
            else if (type_[i] != kTypeUnset)
                for (int k = 0; k < kNotes; ++k)
                    if (notes_[i][k].voice >= 0) endLaneNote(i, k);
            if ((leaving_ >> i) & 1u) lanes_->leave(i, last_[i][0], last_[i][1]);
            type_[i] = kind;
            forgetNotes(1u << i);
        }
        const bool redo = changed[i] || ladderMoved;
        if (redo) {
            cap_[i] = wanted.sound[i].voices;
            shedColour_[i] = desc_[i].colourMask[now.sound[i].detail];   // COLOUR's rungs, then the engine row's
            shedEngine_[i] = desc_[i].engineMask[now.sound[i].detail];
        }
        if (kind == core::unit::Sampler) {
            if (res_.dirty(i) & Resolver::kColourWords) ++laneGen_[i];
            lanes_->bind(i, kind, nullptr, res_.colour(i), 1, laneGen_[i]);
            lanes_->shed(i, 0, shedColour_[i]);
            // 4 ms: gone before the next panic is judged (cost::GovernorConfig::panicHoldBlocks).
            if (cap_[i] < sound(i).voices) sampler_[i].trim(cap_[i], 0.004f);
        } else {
            if (const engines::EngineDesc* row = engines::find(kind)) {
                const bool patch =
                    (res_.dirty(i) & ~Resolver::kColourWords) || (banksMoved && kind == core::unit::Prism);
                if (patch) ++laneGen_[i];
                // what the governor left of VOICES
                lanes_->bind(i, row, res_.eff(i).params, res_.colour(i), cap_[i], laneGen_[i]);
                if (!patch) lanes_->recolour(i, res_.colour(i), res_.dirtyColour(i));
            } else lanes_->bind(i, kind, nullptr, nullptr, 1, laneGen_[i]);   // an id this build lacks: silent
            if (redo) trimNotes(i, cap_[i]);   // held notes too
            lanes_->shed(i, shedEngine_[i], shedColour_[i]);
        }
        const bool locked = (colourLaid_[i] >> engines::colour::LEVEL) & 1;
        if (changed[i] || locked || first) partGoal_[i] = laneGain(i, locked ? res_.colour(i) : sound(i).colour);
        if (locked) partGain_[i] = partGoal_[i];
        if (landed_ && partGoal_[i] > partGain_[i] && sampler_[i].busy()) ringsOn(i);
        layDuck(i);
        setStrip(i, res_.colour(i));
    }
    banksSeen_ = banksGen;
}

void Instrument::setStrip(int p, const int16_t* c) {
    fx_.setStrip(p, c + engines::colour::LOW, c[engines::colour::LOW_FREQ], c[engines::colour::HIGH_FREQ]);
    fx_.shapeStrip(p, c + engines::colour::LOW_CUT);
}

// A song or a kit landed under a ringing sample and turns its lane up: the lane goes to its level at once, the sample
// stays as loud as it was.
DBOY_COLD void Instrument::ringsOn(int p) {
    const float by = partGain_[p] / partGoal_[p];
    sampler_[p].turnOld(by);
    for (float& was : samplerGain_[p]) was = useFx_ ? was : was / fmaxf(by, 1e-6f);
    partGain_[p] = partGoal_[p];
}

// Taken at once, no glide: on a silent lane, and 6 dB or more on a lane hit in this block (a downbeat must not start
// soft). Without a hit such a move glides too: a step in a held note clicks.
__attribute__((noinline)) void Instrument::glideLevels(int frames, float main) {
    const float k = 1.0f - expf(-(float)frames * 1000.0f / (kLevelMs * (float)sr_));
    const auto glide = [k](float& now, float to, bool heard, bool hit) {
        const bool near = fabsf(to - now) <= 1e-3f * to + 1e-5f, turned = now > 0.5f * to && now < 2.0f * to;
        now = near || !heard || (hit && !turned) ? to : now + k * (to - now);
    };
    for (int p = 0; p < kSounds; ++p)
        if (partGain_[p] != partGoal_[p]) glide(partGain_[p], partGoal_[p], (sounding_ >> p) & 1u, (struck_ >> p) & 1u);
    if (main_ != main) glide(main_, main, true, true);
}

void Instrument::setBanks(const WaveBanks* banks) {
    banks_ = banks;
    banksSeen_ = banks ? banks->gen() : 0u;
    if (lanes_) lanes_->setBanks(banks);
}

// ---------------------------------------------------------------------------------------------------------------------------------
// MIDI

int Instrument::sendOn(const NoteStart& n, bool passed) {
    if (!midiOut_ || n.lane >= kLanes || !(tp_->wires.sends() & app::wires::kNotes)) return 0;
    const int ch = pj_->sounds[n.lane].out.plays == app::PLAYS_HERE ? 0 : channelOut(*pj_, n.lane);
    if (!ch) return 0;
    if (pj_->sounds[n.lane].out.patch) tellPatch(n.lane);   // this note may be the song's first
    for (int s = 0; s < kMidiSent; ++s) {
        if (sent_[s].used) continue;
        const int note = noteOut(*pj_, n.lane, n.pitch, n.sampler);
        int vel = (int)(n.vel01 * 127.0f + 0.5f);
        vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
        // Still on: end it first, so the synth starts it again. Only its last end goes out (sendOff).
        uint8_t m[6] = {(uint8_t)(0x80 | (ch - 1)), (uint8_t)note, 0,
                        (uint8_t)(0x90 | (ch - 1)), (uint8_t)note, (uint8_t)vel};
        const bool again = soundingOut(ch, note, -1);
        // what THRU holds needs room for its ends too
        if (thruOn_ && !again && notesOut() >= midi::kMaxNotesOut) return 0;
        if (!sendOwn(again ? m : m + 3, again ? 6 : 3, passed)) return 0;
        sent_[s] = MidiSent{true, false, (uint8_t)ch, (uint8_t)note, passed};
        return s + 1;
    }
    return 0;
}

bool Instrument::soundingOut(int ch, int note, int except) const {
    for (int s = 0; s < kMidiSent; ++s)
        if (s != except && sent_[s].used && !sent_[s].flushed && sent_[s].ch == ch && sent_[s].note == note)
            return true;
    return false;
}

int Instrument::notesOut() const {
    int out = thruOn_;
    for (const MidiSent& m : sent_) out += m.used && !m.flushed;
    return out;
}

void Instrument::sendOff(int slot) {
    if (slot < 1 || slot > kMidiSent || !sent_[slot - 1].used) return;
    MidiSent& s = sent_[slot - 1];
    if (!s.flushed && midiOut_ && !soundingOut(s.ch, s.note, slot - 1)) sendNoteOff(s.ch, s.note, s.passed);
    s.used = false;
}

void Instrument::sendAllOff() {
    // The slots stay taken until the sequencer's ends come (MidiSent)
    for (int s = 0; s < kMidiSent; ++s) {
        MidiSent& m = sent_[s];
        if (!m.used || m.flushed) continue;
        m.flushed = true;
        if (midiOut_ && !soundingOut(m.ch, m.note, s)) sendNoteOff(m.ch, m.note, m.passed);
    }
}

DBOY_COLD void Instrument::midiNoteOn(int ch, int note, int vel) {
    tp_->heardNote = (uint32_t)ch << 16 | (uint32_t)note;
    tp_->notesHeard = (uint8_t)(tp_->notesHeard + 1);
    // a lane on that channel, or the part on screen for a channel no lane uses
    MidiRoute r;
    int part, pitch;
    const snd::Pages* smp = nullptr;
    const bool onScreen = keysOnScreen(ch);
    // as a sampler lane alone on its channel
    if (onScreen && livePart_ >= 0 && livePart_ < kLanes && snd::sampler(*pj_, livePart_)) {
        const int d = note - pj_->sounds[livePart_].midiNote;
        r = MidiRoute{livePart_, d < -48 ? -48 : d > 48 ? 48 : d, true};
    }
    if (r.lane >= 0 || (!onScreen && routeIn(*pj_, tp_->pat, ch, note, r))) {
        smp = snd::samplerPages(*pj_, tp_->pat, r.lane);
        part = snd::ofLane(*pj_, tp_->pat, r.lane);
        pitch = r.pitch;
    } else if (onScreen || lanesOnChannel(*pj_, ch) == 0) {
        part = livePart_;
        pitch = note;
    } else {
        return;
    }
    if (part < 0 || part >= kSounds) return;
    tp_->heardNote = tp_->heardNote | (uint32_t)(r.lane >= 0 ? r.lane + 1 : part + 1) << 8;
    if (msFn_) tp_->hitAtMs[part] = msFn_();
    if (outOnly(part)) {
        keyOut(part, ch, note, vel, pitch);
        return;
    }
    MidiHeld* const place = heldPlace(ch, note);
    if (!place) return;
    MidiHeld& m = *place;
    if (const int group = chokeOf(sound(part))) choke(part, group);
    if (snd::sampler(*pj_, part)) {
        if (!smp) return;
        SampleHit hit;
        const SliceMap* sm =
            snd::smp(smp, PG_SLC, SLC_MODE) != SLICE_OFF ? findSlices(*pj_, snd::smp(smp, PG_SMP, 0)) : nullptr;
        NoteStart key{};
        key.lane = (uint8_t)part;
        key.vel01 = (float)vel / 127.0f;
        key.slice = -1;
        const bool tried = part == trialOn_ && trialHit(key, nullptr, 0, sm ? 0 : pitch, hit);
        // keys play the slices from the lane's own note up
        if (!tried && !makeHit(smp, nullptr, 0, sm ? 0 : pitch, (float)vel, *lib_, sr_, hit, pj_->key)) return;
        if (tried) {
        } else if (sm) {
            const int k = ((pitch % sm->count) + sm->count) % sm->count;
            if ((sm->s[k].flags & SLICE_MUTED) || !applySlice(hit, smp, *sm, k, 0, bpm(), r.lane)) return;
            tp_->hitSlice[r.lane] = (uint8_t)k;
        } else {
            loopHit(r.lane, smp, hit);
        }
        driftHit(part, hit, (core::Tick)smpLive_++);
        const int32_t sh = sampler_[part].start(hit, cap_[part], 0);
        if (sh < 0) return;
        tellHit(part, hit, (uint32_t)clock_, kTogether);
        lanes_->hit(part, (float)vel / 127.0f);
        movers_.struck(part, (uint8_t)vel);
        movers_.hit(part, (uint8_t)vel, 0);
        movers_.begin(part, *sampler_[part].noteMove(sh));
        starts_ |= 1u << part;
        if (seq_) seq_->handHeard(part, vel, pitch);
        m = MidiHeld{true, (uint8_t)ch, (uint8_t)note, (uint8_t)part, false, sh, 0};
        if (!sm) keepKey(m, vel, pitch);
        return;
    }
    if (part == previewPart_ && preview_[0].state == 0) endPreview();
    const int k = allocNote(part, pitch, true);
    if (k < 0) return;
    Ev e;
    e.on = 1;
    e.part = (uint8_t)part;
    e.note = (uint8_t)k;
    e.gen = notes_[part][k].gen;
    e.vel = vel / 127.0f;
    e.live = 1;
    if (!queue(e)) {
        notes_[part][k].used = false;
        return;
    }
    movers_.struck(part, (uint8_t)vel);
    movers_.hit(part, (uint8_t)vel, 0);
    if (seq_) seq_->handHeard(part, vel, pitch);
    m = MidiHeld{true, (uint8_t)ch, (uint8_t)note, (uint8_t)part, true, k, notes_[part][k].gen};
    keepKey(m, vel, pitch);
}

// null: all are taken
DBOY_COLD Instrument::MidiHeld* Instrument::heldPlace(int ch, int note) {
    // the same key again under the pedal
    for (MidiHeld& m : held_)
        if (m.used && m.sustained && m.ch == ch && m.note == note) releaseHeld(m);
    for (MidiHeld& m : held_)
        if (!m.used) return &m;
    for (MidiHeld& m : held_)
        if (m.sustained) {
            releaseHeld(m);
            return &m;
        }
    return nullptr;
}

// To the machine that plays the lane, unless the key came back or THRU has sent it there. It goes as passed: the same
// key struck again proves no loop (midi/Echo.h).
DBOY_COLD void Instrument::keyOut(int lane, int ch, int note, int vel, int pitch) {
    if (backIn_ || (tp_->wires.get(app::Wire::Thru) && channelOut(*pj_, lane) == ch)) return;
    MidiHeld* const m = heldPlace(ch, note);
    if (!m) return;
    NoteStart n;
    n.lane = (uint8_t)lane;
    n.pitch = (int8_t)pitch;
    n.sampler = snd::sampler(*pj_, lane);
    n.vel01 = (float)vel / 127.0f;
    *m = MidiHeld{true, (uint8_t)ch, (uint8_t)note, (uint8_t)lane, false, sendOn(n, true), 0};
    m->sent = true;
    if (seq_) seq_->handHeard(lane, vel, pitch);
    keepKey(*m, vel, pitch);
}

DBOY_COLD void Instrument::ctlOnward(int lane, const midi::Event& e) {
    const int ch = channelOut(*pj_, lane);
    if (!ch || backIn_ || !(tp_->wires.sends() & app::wires::kNotes) ||
        (tp_->wires.get(app::Wire::Thru) && ch == e.channel + 1))
        return;
    const uint8_t m[3] = {(uint8_t)((midi::Echo::statusOf(e) & 0xF0) | (ch - 1)), e.data1, e.data2};
    sendOwn(m, e.type == midi::Type::ChannelPressure ? 2 : 3, true);
}

int Instrument::patchOf(int lane) const {
    const app::LaneOut& o = pj_->sounds[lane].out;
    return o.plays == app::PLAYS_HERE ? 0 : o.patch;
}
DBOY_COLD bool Instrument::ownPatch(const midi::Event& e) const {
    if (patches_[e.channel] != e.data1 + 1) return false;
    for (int l = 0; l < kLanes; ++l)
        if (patchOf(l) == e.data1 + 1 && channelOut(*pj_, l) == e.channel + 1) return true;
    return false;
}

// PATCH goes out when the song comes in and when the knob turns, never again: a synth that hears its program twice
// loses what was turned on it. A lane a block, or right before its note; the first lane on a channel says it. It waits
// while a hand turns PATCH or SENDS TO (Transport::patchWaits).
DBOY_COLD void Instrument::tellPatch(int l) {
    if (tp_->patchWaits) return;
    const int patch = patchOf(l), ch = patch && tp_->wires.sends() & app::wires::kNotes ? channelOut(*pj_, l) : 0;
    if (!ch || patches_[ch - 1] == patch) return;
    for (int i = 0; i < l; ++i)
        if (patchOf(i) && channelOut(*pj_, i) == ch) return;
    const uint8_t m[] = {(uint8_t)(0xC0 | (ch - 1)), (uint8_t)(patch - 1)};
    if (sendOwn(m, sizeof(m))) patches_[ch - 1] = (uint8_t)patch;
}

// REC writes the key now, its length when it is let go
DBOY_COLD void Instrument::keepKey(MidiHeld& m, int vel, int pitch) {
    if (!tp_->recKeys || !seq_) return;
    const bool trigger = !keysOnScreen(m.ch) && lanesOnChannel(*pj_, m.ch) > 1;
    seq_->midiKeyDown(m.part, vel, trigger ? app::kLiveBase : pitch);
    m.kept = !trigger;
    m.pitch = (int8_t)pitch;
}

DBOY_COLD void Instrument::midiNoteOff(int ch, int note) {
    for (MidiHeld& m : held_) {
        if (!m.used || m.sustained || m.ch != ch || m.note != note) continue;
        if ((sustain_ >> (ch - 1)) & 1) {
            m.sustained = true;
            continue;
        }
        releaseHeld(m);
    }
}

DBOY_COLD void Instrument::releaseHeld(MidiHeld& m) {
    m.used = false;
    m.sustained = false;
    if (m.kept && seq_) seq_->midiKeyUp(m.part, m.pitch);
    if (m.sent) {
        sendOff(m.handle);
        return;
    }
    if (!m.engine) {
        sampler_[m.part].release(m.handle, 0);
        return;
    }
    Ev e;
    e.on = 0;
    e.part = m.part;
    e.note = (uint8_t)m.handle;
    e.gen = m.gen;
    if (!queue(e)) endLaneNote(m.part, m.handle, m.gen);
}

// ---- the clock (settings: app/Wires.h; players: docs/MIDI.md).
// Whoever starts first leads until STOP. PLAY joins a running MIDI clock, waits for the first SYNC pulse where that is
// followed, else plays by itself. If the leader falls silent and its socket is ignored, Folly goes on by itself.
// Six MIDI ticks a step. SYNC has RATE IN and RATE OUT pulses a quarter note: under four, the steps with no edge fall
// evenly after the pulse. Neither swings. The tempo heard is Transport::extBpm; the song keeps its own.
// Following, Folly passes on the leader's clock, its panel's PLAY and STOP, and SYNC pulses as 24 ticks a beat. What it
// sent and hears again (midi/Echo.h) neither leads nor goes on.
static constexpr uint32_t kPulseFrames = 220;   // 5 ms
static constexpr int kTicksABeat = 24;

bool Instrument::sendOwn(const uint8_t* b, int n, bool passed) {
    if (!midiOut_ || !midiOut_(b, n)) return false;
    echo_.sent(b, n, (uint32_t)clock_, passed);
    return true;
}

uint32_t Instrument::stamp() const {
    return (uint32_t)((double)(uint32_t)(clock_ / 32) * (32.0 * 1000 * app::Arrivals::kFine / sr_));
}

// As SENDS lets it out. `passed`: a leader's own
void Instrument::sendByte(uint8_t b, bool passed) {
    if (b != 0xF8) lateStart_ = false;   // a START or a STOP
    if (!(tp_->wires.sends() & (b == 0xF8 ? app::wires::kClock : app::wires::kStart))) return;
    if (b == 0xF8) tp_->ticksOut = app::Arrivals::more(tp_->ticksOut, stamp());
    if (!passed) sendOwn(&b, 1);
    else if (midiOut_) midiOut_(&b, 1);
}

// The SYNC edge for tick `n` of the run, `frames` long (0: not known), at RATE OUT
void Instrument::pulseTick(uint32_t n, uint32_t frames) {
    const int rate = tp_->wires.rateOut();
    if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Never ||
        (rate < kTicksABeat && n % (uint32_t)(kTicksABeat / rate)))
        return;
    // up for at most half its time, or the next has no edge
    const uint32_t half = frames * kTicksABeat / (uint32_t)rate / 2;
    pulseWide_ = half && half < kPulseFrames ? half : kPulseFrames;
    pulsesDue_ += halfOut_ > 0 ? 2 : 1;   // a second one that had no time to fall goes out too
    halfOut_ = rate > kTicksABeat ? (int32_t)(frames / 2) : 0;
}

// Without START the next machine must stop, or it runs on past STOP; with it again, it starts on the next bar.
DBOY_COLD void Instrument::startsTurned() {
    const bool on = tp_->wires.sends() & app::wires::kStart;
    if (on == startsOut_) return;
    startsOut_ = on;
    lateStart_ = on && outOn_;
    const uint8_t stop = 0xFC;
    if (!on && outOn_) sendOwn(&stop, 1);
}
void Instrument::lateStart(uint32_t tick) {
    if (lateStart_ && tick % (kTicksABeat * cap::kStepsPerBar / cap::kStepsPerBeat) == 0) sendByte(0xFA);
}

// STOP while nothing plays: ends what a key or a pedal holds, here and past THRU (a pulled cable never brings the end).
DBOY_COLD void Instrument::letGo() {
    sustain_ = 0;
    for (MidiHeld& m : held_)
        if (m.used) releaseHeld(m);
    for (int ch = 0; ch < 16; ++ch)
        for (int k = 0; thruOn_ > 0 && k < 4; ++k)
            for (uint32_t w = thruKeys_[ch][k]; w; w &= w - 1)
                passThru({midi::Type::NoteOff, (uint8_t)ch, (uint8_t)(32 * k + __builtin_ctz(w)), 0});
    restThru();
}

// With THRU off, the release of a pedal or bend it passed on would never come
DBOY_COLD void Instrument::restThru() {
    for (int ch = 0; ch < 16 && midiOut_; ++ch) {
        // sustain; a bend's middle
        const uint8_t pedal[] = {(uint8_t)(0xB0 | ch), 64, 0}, bend[] = {(uint8_t)(0xE0 | ch), 0, 64};
        const uint16_t bit = (uint16_t)(1u << ch);
        // the socket is behind: the next STOP tries again
        if (thruPedals_ & bit && sendOwn(pedal, 3)) thruPedals_ &= (uint16_t)~bit;
        if (thruBends_ & bit && sendOwn(bend, 3)) thruBends_ &= (uint16_t)~bit;
    }
}

// A leader stays one until it falls silent, whatever its knob says
bool Instrument::ledStill(int source) const {
    if (!clockIn_ || rendering_ || source != source_ || !tp_->playing || runSeen_ != tp_->playGen) return false;
    return source == 1 ? clockRuns() : source == 2 && pulsePeriod_ && sincePulse_ < 3 * pulsePeriod_;
}

bool Instrument::hears(app::Wire w) const { return clockIn_ && !rendering_ && tp_->wires.get(w) != 0; }

// 0 nothing, 1 the MIDI clock, 2 the pulses
int Instrument::mayLead() const {
    if (hears(app::Wire::ClockIn) && clockRuns()) return 1;
    return hears(app::Wire::PulsesIn) ? 2 : 0;
}

void Instrument::addExtStep() {
    if (tp_->playing) tp_->extSteps = (uint16_t)(tp_->extSteps + 1);
}

void Instrument::setFollowed(int bpm) {
    // gates and delays stay in the tempo knob's range; the steps still follow
    bpm = bpm < 40 ? 40 : bpm > 240 ? 240 : bpm;
    const int was = tp_->extBpm;
    // ignore a flicker of one
    if (bpm > was + 1 || bpm < was - 1 || bpm == 40 || bpm == 240) tp_->extBpm = (uint16_t)bpm;
}

void Instrument::chainRun() {
    if (outOn_ && outRun_ == tp_->playGen) return;
    if (outOn_) sendByte(0xFC);
    sendByte(0xFA);
    outOn_ = true;
    outRun_ = tp_->playGen;
    outTicks_ = pulsesIn_ = 0;
}

void Instrument::clockTick() {
    if (tp_->playing && tick_ % 6 == 0) chainRun();
    if (tp_->playing) lateStart(tick_);
    sendByte(0xF8, true);
    // over a whole beat, leaving out a gap: a master that came back says nothing about its speed
    const uint32_t gap = sinceTick_;
    sinceTick_ = 0;
    if (tp_->playing) pulseTick(tick_, tickSeen_ ? gap : 0);
    else if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always) pulseTick(idle_++, tickSeen_ ? gap : 0);
    if (beatTicks_ > 0 && gap > 3 * (beatFrames_ / beatTicks_ + (int)blockFrames_)) {
        beatFrames_ = 0;
        beatTicks_ = 0;
    } else if (tickSeen_) {
        beatFrames_ += gap;
        if (++beatTicks_ == 24) {
            setFollowed((int)(60.0 * sr_ / beatFrames_ + 0.5));
            beatFrames_ = 0;
            beatTicks_ = 0;
        }
    }
    tickSeen_ = true;
    if (!tp_->playing) return;   // the master's place does not move while it is stopped
    if (tick_ % 6 == 0) addExtStep();
    ++tick_;
}

void Instrument::clockReset() {
    tick_ = 0;
    tickSeen_ = false;
    beatFrames_ = 0;
    beatTicks_ = 0;
    pulseAt_ = 0;
    nextIn_ = restIn_ = 0;
    tp_->extSteps = 0;
}

DBOY_COLD void Instrument::leadBy(int source) {
    if (source == source_) return;
    if (source_ == 1) outTicks_ = tick_;
    source_ = source;
    clockReset();
    pulsesIn_ = (outTicks_ * (uint32_t)tp_->wires.rateIn() + kTicksABeat - 1) / kTicksABeat;
    sincePulse_ = 0x10000000u;   // longer than any pulse: the first one is no bounce, and gives no period
    pulsePeriod_ = 0;
    tp_->extBpm = 0;
}

DBOY_COLD void Instrument::hearPulses() {
    // steps a pulse
    const int rate = tp_->wires.rateIn(), steps = rate < cap::kStepsPerBeat ? cap::kStepsPerBeat / rate : 1;
    const auto rest = [&] {
        for (; restIn_ > 0; --restIn_) addExtStep();
    };
    if (rate != rateIn_) {   // RATE IN turned under a run: the clock out goes on from its last tick
        rateIn_ = rate;
        pulsesIn_ = (outTicks_ * (uint32_t)rate + kTicksABeat - 1) / kTicksABeat;
        pulseAt_ = beatFrames_ = beatTicks_ = 0;
    }
    sincePulse_ += (int)blockFrames_;
    const bool high = syncIn_();
    // ignore bounces; at 24 a beat and more pulses come from gates, which have none
    if (high && !syncHigh_ && sincePulse_ > (rate < kTicksABeat ? 256u : 64u)) {
        // SYNC has no START: pulses back after three or more left out are a leader that begins again
        const bool silence = pulsePeriod_ && sincePulse_ > pulsePeriod_ * 7 / 2 && sincePulse_ > (uint32_t)(sr_ / 5);
        const bool lost = silence || sincePulse_ < pulsePeriod_ / 3;   // or an edge that is no pulse
        if (silence && tp_->playing && tp_->gstep >= 0) fromTheTop();
        if (!lost && sincePulse_ < 8 * sr_) {
            pulsePeriod_ = sincePulse_;
            beatFrames_ += sincePulse_;
            if (++beatTicks_ >= (uint32_t)(rate > 2 ? rate / 2 : 1)) {
                setFollowed((int)(60.0 * sr_ * beatTicks_ / ((double)rate * beatFrames_) + 0.5));
                beatFrames_ = 0;
                beatTicks_ = 0;
            }
        } else beatFrames_ = beatTicks_ = 0;
        sincePulse_ = 0;
        if (rate == tp_->wires.rateOut() && tp_->wires.get(app::Wire::PulsesOut) != app::wires::Never &&
            (tp_->playing || tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always)) {
            pulseWide_ = pulsePeriod_ && pulsePeriod_ / 2 < kPulseFrames ? pulsePeriod_ / 2 : kPulseFrames;
            pulsesDue_ = 1;
            halfOut_ = 0;
        }
        rest();   // the steps that had no time to fall
        nextIn_ = 0;
        if (tp_->playing) {
            if (pulseAt_ == 0) {
                addExtStep();
                restIn_ = steps - 1;
            }
            if (++pulseAt_ >= (uint32_t)(rate > cap::kStepsPerBeat ? rate / cap::kStepsPerBeat : 1)) pulseAt_ = 0;
            chainRun();
            ++pulsesIn_;
            if (pulsePeriod_ && restIn_) nextIn_ = (int32_t)(pulsePeriod_ / (uint32_t)steps);
        }
        if (lost) pulsePeriod_ = 0;   // by the old period, a far tempo would look like a new start at every pulse
    }
    syncHigh_ = high;
    if (nextIn_ > 0) {
        nextIn_ -= (int)blockFrames_;
        if (nextIn_ <= 0) {
            addExtStep();
            nextIn_ = --restIn_ > 0 && pulsePeriod_ ? nextIn_ + (int32_t)(pulsePeriod_ / (uint32_t)steps) : 0;
        }
    }
}

DBOY_COLD void Instrument::runClock() {
    const bool on = tp_->playing != 0, begins = on && (!runOn_ || runSeen_ != tp_->playGen);
    runOn_ = on;
    runSeen_ = tp_->playGen;
    const int was = source_;
    const auto hearsIt = [this](int s) {
        return ledStill(s) || (s == 1 ? hears(app::Wire::ClockIn) : s == 2 && hears(app::Wire::PulsesIn));
    };
    int source = 0;
    if (begins) source = mayLead();
    else if (on || wasPlaying_) source = hearsIt(source_) ? source_ : 0;
    else source = hearsIt(1) ? 1 : hearsIt(2) ? 2 : 0;   // whose clock goes on while stopped
    // owed: a step come and not played yet
    const bool inside = on && !begins && source == 0 && was != 0, owed = tp_->extSteps != 0;
    const uint32_t had = tick_;
    leadBy(source);
    if (begins) {
        pulseAt_ = 0;
        nextIn_ = restIn_ = 0;
    }
    tp_->clockExt = (uint8_t)(on ? source : mayLead());
    tp_->mayBeLed = hears(app::Wire::ClockIn) || source == 2;
    if (inside && seq_) {
        const int in = owed ? 6 : (int)((had + 5) % 6) + 1;
        seq_->clockInside(6 - in);
        if (!outOn_) wasPlaying_ = false;   // START goes with its first step
        outRun_ = tp_->playGen;
        outTicks_ = tp_->gstep < 0 && !owed ? 0 : (uint32_t)tp_->gstep * 6 + in + owed;
        outAt_ = -1.0;
    }
    if (sinceTick_ < 0x10000000u) sinceTick_ += (int)blockFrames_;
    if (source == 2 && syncIn_) hearPulses();
    if (syncIn_) {
        const bool high = syncIn_();
        if (high && !socketHigh_) tp_->pulsesIn = app::Arrivals::more(tp_->pulsesIn, stamp());
        socketHigh_ = high;
    }
    echo_.quiet((uint32_t)clock_);
    tp_->midiLoops = echo_.looped();
    if (rendering_) {
        if (outOn_) sendByte(0xFC);
        wasPlaying_ = outOn_ = false;
        pulseLeft_ = halfOut_ = 0;
        pulsesDue_ = 0;
        if (syncOut_) syncOut_(false);
        return;
    }
    tellPatch(patchLane_ = patchLane_ + 1 < kLanes ? patchLane_ + 1 : 0);
    startsTurned();
    if (halfOut_ > 0 && (halfOut_ -= (int32_t)blockFrames_) <= 0) ++pulsesDue_;
    const bool playing = tp_->playing != 0;
    if (!playing && wasPlaying_) halfOut_ = 0;
    if (playing) {
        idle_ = 0;
        idleAt_ = 0.0f;
    } else if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always && !(source == 1 && clockRuns()) &&
               !(source == 2 && tp_->wires.rateIn() == tp_->wires.rateOut())) {
        const float tick = 60.0f * (float)sr_ / (float)(bpm() * kTicksABeat);
        if (idleAt_ <= 0.0f) {
            idleAt_ += tick;
            pulseTick(idle_++, (uint32_t)tick);
        }
        idleAt_ -= (float)blockFrames_;
    }
    if (source == 0) {
        const bool again = playing && wasPlaying_ && outRun_ != tp_->playGen;
        if (again) sendByte(0xFC);
        if (again || playing != wasPlaying_) {
            sendByte(playing ? 0xFA : 0xFC);
            outTicks_ = 0;
            outRun_ = tp_->playGen;
        }
        if (playing) {
            // Where the sequencer places it, so no change of tempo parts the two; the first with START, in the block
            // the run begins. One a block at most: a step line has enough to do.
            bool due = outTicks_ == 0;
            if (!due && seq_->begun()) {
                if (outAt_ < 0.0) outAt_ = seq_->clockTickAt(outTicks_);
                due = outAt_ < (double)seq_->sampleClock() + blockFrames_;
            }
            if (due) {
                lateStart(outTicks_);
                sendByte(0xF8);
                pulseTick(outTicks_, (uint32_t)(60.0 * sr_ / (bpm() * kTicksABeat)));
                ++outTicks_;
                outAt_ = -1.0;
            }
        }
        outOn_ = playing;
    } else {
        // STOP here stops the next machine. A song that ends while a MIDI leader plays on doesn't: that STOP is the
        // leader's
        if (outOn_ && wasPlaying_ && !playing && (source == 2 || tp_->songEnds == endsHeard_)) {
            sendByte(0xFC);
            outOn_ = false;
        }
        // a pulse's ticks, spread over it (no second pulse yet: at the song's tempo)
        const uint32_t rate = (uint32_t)tp_->wires.rateIn();
        if (source == 2 && playing && outOn_ && outTicks_ * rate < pulsesIn_ * kTicksABeat) {
            const uint32_t period = pulsePeriod_
                ? pulsePeriod_
                : (uint32_t)(60.0f / (float)rate * (float)sr_ /
                             (float)app::tempoHeard(*pj_, *tp_, pj_->grounds[tp_->pat].bpm));
            const uint32_t before = (pulsesIn_ - 1) * kTicksABeat / rate;
            if (outTicks_ <= before || sincePulse_ * kTicksABeat >= (outTicks_ - before) * period * rate) {
                lateStart(outTicks_);
                sendByte(0xF8);
                if (rate != (uint32_t)tp_->wires.rateOut()) pulseTick(outTicks_, period * rate / kTicksABeat);
                ++outTicks_;
            }
        }
    }
    endsHeard_ = tp_->songEnds;
    wasPlaying_ = playing;
    if (pulsesDue_ && pulseLeft_ <= 0 && !pulseUp_) {   // each needs its own edge
        --pulsesDue_;
        tp_->pulsesOut = app::Arrivals::more(tp_->pulsesOut, stamp());
        pulseLeft_ = (int32_t)(pulsesDue_ ? blockFrames_ : pulseWide_);
    }
    pulseUp_ = pulseLeft_ > 0;
    if (syncOut_) syncOut_(pulseUp_);
    if (pulseLeft_ > 0) pulseLeft_ -= (int)blockFrames_;
}

// True: the note sets the chord and no lane gets it. A note-off goes to the lanes too: a key struck before HARMONY went
// down is theirs to let go.
DBOY_COLD bool Instrument::chordNote(const midi::Event& e) {
    volatile uint32_t& w = chordDown_[(e.data1 >> 5) & 3];
    const uint32_t bit = 1u << (e.data1 & 31);
    if (e.type != midi::Type::NoteOn || !e.data2) {
        w = w & ~bit;
        return false;
    }
    const int ch = tp_->wires.get(app::Wire::ChordsOn);
    if (!ctlOut_ || !(chordAll_ || (e.channel + 1 == ch && lanesOnChannel(*pj_, ch) == 0))) return false;
    if (ctlOut_->push(e)) w = w | bit;
    return true;
}

// Song positions are sixteenths, our steps. A song goes on where it stopped or where the leader says; with no song on,
// the Ground does.
DBOY_COLD void Instrument::leaderStops() {
    if (tp_->playing) {
        tp_->ranSong = tp_->songPlaying;
        tp_->startAt = -1;
        const int slot = tp_->playRow;
        // a Ground cut in by hand is let go: the pass that waits for it starts
        if (tp_->songPlaying && tp_->gstep >= 0 && slot < pj_->rowLen) {
            const int pass = pj_->row[slot].times - tp_->repLeft;
            tp_->startAt = (int32_t)app::rowSongPlace(
                *pj_, app::RowCursor{(uint8_t)slot, (uint8_t)(pass < 0 ? 0 : pass)}, tp_->songAside ? 0 : tp_->pstep);
        }
    }
    tp_->playing = 0;
    tp_->songPlaying = 0;
    tp_->nextPat = -1;
    tp_->extSteps = 0;
}

DBOY_COLD void Instrument::fromTheTop() {
    clockReset();
    tp_->pstep = 0;
    tp_->gstep = -1;
    tp_->startAt = -1;
    tp_->playGen = tp_->playGen + 1;   // what waits for a bar line comes with that step (Sequencer::rowBegins)
    runSeen_ = tp_->playGen;
}

DBOY_COLD void Instrument::locate(uint32_t step) {
    tick_ = step * 6;
    tp_->extSteps = 0;
    tp_->startAt = (int32_t)step;
    tp_->gstep = (int32_t)step - 1;
    tp_->pstep = (uint16_t)(step % ((uint32_t)pj_->grounds[tp_->pat].bars * cap::kStepsPerBar));
    if (!tp_->playing) return;
    tp_->playGen = tp_->playGen + 1;
    runSeen_ = tp_->playGen;
    if (tp_->songPlaying && songOver()) {
        leaderStops();
        tp_->startAt = (int32_t)step;
    }
}

DBOY_COLD bool Instrument::songOver() const {
    app::RowCursor c;
    uint32_t place;
    return tp_->startAt >= 0 && pj_->rowLen && !app::rowLocate(*pj_, (uint32_t)tp_->startAt, c, place);
}

DBOY_COLD void Instrument::goOn() {
    if (tp_->playing) return;
    const bool song = tp_->ranSong || tp_->startRow >= 0;
    if (song && songOver()) return;
    tp_->songPlaying = tp_->ranSong = song;
    tp_->playing = 1;
    runOn_ = true;
    runSeen_ = tp_->playGen;
}

DBOY_COLD bool Instrument::follows() {
    if (!(hears(app::Wire::ClockIn) || ledStill(1)) || (tp_->playing && source_ != 1)) return false;
    leadBy(1);
    return true;
}

// Pads on the drums' channel play their lanes either way
bool Instrument::keysOnScreen(int ch) const {
    return tp_->wires.get(app::Wire::KeysPlay) == 0 && (ch != app::kDrumChannel || lanesOnChannel(*pj_, ch) == 0);
}

// Never a clock: Folly sends its own, or the leader's. A note goes on only with room for its end (midi/MidiOutRing.h).
DBOY_COLD void Instrument::passThru(const midi::Event& e) {
    const bool start = e.type == midi::Type::NoteOn && e.data2,
               end = e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2);
    uint32_t& word = thruKeys_[e.channel][e.data1 >> 5];
    const uint32_t bit = 1u << (e.data1 & 31);
    // an end goes on if its start did, whatever THRU is now
    if (end ? !(word & bit) : !tp_->wires.get(app::Wire::Thru)) return;
    if (start && !(word & bit) && notesOut() >= midi::kMaxNotesOut) return;
    const uint8_t m[3] = {midi::Echo::statusOf(e), e.data1, e.data2};
    const int n = e.type == midi::Type::ProgramChange || e.type == midi::Type::ChannelPressure ? 2 : 3;
    // the echo need not know it: its start has ended
    if (end ? !midiOut_ || !midiOut_(m, n) : !sendOwn(m, n, true)) return;
    if (start && !(word & bit)) ++thruOn_;
    if (end) --thruOn_;
    if (start || end) word ^= (word & bit) ? (end ? bit : 0) : bit;
    const uint16_t channel = (uint16_t)(1u << e.channel);
    // sustain
    if (e.type == midi::Type::ControlChange && e.data1 == 64)
        thruPedals_ = (uint16_t)(e.data2 ? thruPedals_ | channel : thruPedals_ & ~channel);
    // 64: the middle
    if (e.type == midi::Type::PitchBend)
        thruBends_ = (uint16_t)(e.data1 || e.data2 != 64 ? thruBends_ | channel : thruBends_ & ~channel);
    if (e.type == midi::Type::ControlChange && (e.data1 == 120 || e.data1 == 123))   // all sound off, all notes off
        for (uint32_t& w : thruKeys_[e.channel]) {
            thruOn_ -= __builtin_popcount(w);
            w = 0;
        }
}

DBOY_COLD void Instrument::takeMidi() {
    if (!midiIn_) return;
    if (hush_ != tp_->hush) {
        hush_ = tp_->hush;
        letGo();
    }
    const bool thru = tp_->wires.get(app::Wire::Thru);
    if (thruWas_ && !thru) restThru();
    thruWas_ = thru;
    midi::Event e;
    while (midiIn_->pop(e)) {
        if (rendering_) {   // a dropped end would hold its chord, and THRU's note, for good
            for (volatile uint32_t& w : chordDown_) w = 0;
            if (e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2)) passThru(e);
            continue;
        }
        // before the echo check: Folly's own ticks and another machine's are the same byte
        if (e.type == midi::Type::Clock && !echo_.looped()) tp_->ticksIn = app::Arrivals::more(tp_->ticksIn, stamp());
        // What comes back never leads or goes out again, and plays nothing once a loop is sure. Only a start is held
        // back: an end always counts, as its start may have come before that. A followed leader is always another
        // machine.
        const bool end = e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2),
                   back = echo_.came(e, (uint32_t)clock_);
        backIn_ = back && (echo_.looped() || !echo_.own());
        if (back && !end &&
            (echo_.looped() || e.type == midi::Type::ProgramChange ||
             (e.type >= midi::Type::Clock && !(tp_->playing && source_ == 1))))
            continue;
        // a lane's PATCH, back too late for the echo to know it
        if (e.type == midi::Type::ProgramChange && ownPatch(e)) continue;
        if ((!back || end) && e.type < midi::Type::Clock) passThru(e);
        if (midi::ControlMap::is(e)) {
            if (ctlOut_) ctlOut_->push(e);
            continue;
        }
        if (e.type <= midi::Type::NoteOn && chordNote(e)) continue;
        const int ch = e.channel + 1;
        auto forParts = [&](auto fn) {
            const auto each = [&](int p) {
                if (p >= 0 && p < kLanes && outOnly(p)) ctlOnward(p, e);
                else fn(p);
            };
            bool any = false;
            for (int i = 0; i < kLanes && !keysOnScreen(ch); ++i)
                if (snd::midiCh(*pj_, i) == ch) {
                    each(snd::ofLane(*pj_, tp_->pat, i));
                    any = true;
                }
            if (!any) each(livePart_);
        };
        switch (e.type) {
            case midi::Type::NoteOn:
                if (e.data2 > 0) midiNoteOn(ch, e.data1, e.data2);
                else midiNoteOff(ch, e.data1);
                break;
            case midi::Type::NoteOff: midiNoteOff(ch, e.data1); break;
            case midi::Type::PitchBend: {
                const float bend = ((int)(e.data1 | (e.data2 << 7)) - 8192) / 8192.0f;
                forParts([&](int p) {
                    if (p >= 0 && p < kSounds) ctlBend(p, bend);
                });
                break;
            }
            case midi::Type::ChannelPressure:
                forParts([&](int p) {
                    if (p >= 0 && p < kSounds) ctlPressure(p, e.data1 / 127.0f);
                });
                break;
            case midi::Type::ControlChange:
                if (e.data1 == 1)
                    forParts([&](int p) {
                        if (p >= 0 && p < kSounds) ctlWheel(p, e.data2 / 127.0f);
                    });
                else if (e.data1 == 64) {   // sustain
                    const uint16_t bit = (uint16_t)(1u << e.channel);
                    if (e.data2 >= 64) sustain_ |= bit;
                    else {
                        sustain_ &= (uint16_t)~bit;
                        for (MidiHeld& m : held_)
                            if (m.used && m.sustained && m.ch == ch) releaseHeld(m);
                    }
                } else if (e.data1 == 121) {   // reset all controllers
                    forParts([&](int p) {
                        if (p < 0 || p >= kSounds) return;
                        ctlBend(p, 0.0f);
                        ctlWheel(p, 0.0f);
                        ctlPressure(p, 0.0f);
                    });
                    sustain_ &= (uint16_t) ~(1u << e.channel);
                    for (MidiHeld& m : held_)
                        if (m.used && m.sustained && m.ch == ch) releaseHeld(m);
                } else if (e.data1 == 120 || e.data1 == 123) {   // all sound off, all notes off
                    sustain_ &= (uint16_t) ~(1u << e.channel);
                    for (MidiHeld& m : held_)
                        if (m.used && m.ch == ch) releaseHeld(m);
                }
                break;
            case midi::Type::Clock:
                if (follows()) clockTick();
                else sinceTick_ = 0;
                break;
            case midi::Type::Start:
                if (!follows()) {
                    if (clockIn_ && (!tp_->playing || (source_ != 1 && tp_->wires.get(app::Wire::ClockIn))))
                        tp_->startsIgnored = (uint8_t)(tp_->startsIgnored + 1);
                    break;
                }
                sendByte(0xFA, true);
                outOn_ = true;
                if (!tp_->playing) {   // else PLAY waited for this, or it starts over
                    tp_->songPlaying = tp_->ranSong = tp_->startRow >= 0;
                    tp_->nextPat = -1;
                }
                fromTheTop();
                tp_->playing = 1;
                runOn_ = true;
                outRun_ = tp_->playGen;
                break;
            case midi::Type::Continue:
                if (!follows()) break;
                sendByte(0xFB, true);
                goOn();
                outOn_ = true;
                outRun_ = tp_->playGen;
                break;
            case midi::Type::Stop:
                if (!follows()) break;
                sendByte(0xFC, true);
                outOn_ = false;
                leaderStops();
                break;
            case midi::Type::SongPosition: {
                if (!follows()) break;
                const uint8_t on[3] = {0xF2, e.data1, e.data2};
                if (midiOut_ && tp_->wires.sends() & app::wires::kStart) midiOut_(on, 3);
                locate((uint32_t)e.data1 | (uint32_t)e.data2 << 7);
                outRun_ = tp_->playGen;   // the next machine goes on: no STOP and START,
                if (!tp_->playing) wasPlaying_ = false;   // nor a STOP where the song here has ended
                break;
            }
            default: break;
        }
    }
}

void Instrument::clearFx(bool sameSong) {
    fxHoldReq_ = 1;
    // the audio interrupt answers at its next block (< 1 ms); with nothing rendering the spin runs out
    for (uint32_t spin = 0; !fxHoldAck_ && spin < 4000000u; ++spin) __atomic_signal_fence(__ATOMIC_SEQ_CST);
    // before the lines are emptied, or the last song's settings take them back
    for (int l = 0; l < kSounds; ++l) setLaneFx(l, pj_->sounds[l].slots);
    fx_.clear(sameSong);
    limit_.reset();
    fxHoldReq_ = 0;
}

void Instrument::stampBlock() {
    const uint32_t c = blockStartFn_ ? blockStartFn_() : cyclesFn_ ? cyclesFn_() : 0;
    bc_.seq = bc_.seq + 1;   // odd while writing: blockAt reads again
    bc_.period = bc_.n ? c - bc_.cycle : 0;
    bc_.cycle = c;
    bc_.frames = blockFrames_;
    bc_.n = bc_.n + 1;
    bc_.seq = bc_.seq + 1;
}

uint32_t Instrument::blockAt(uint32_t cycles, uint16_t* frame) const {
    uint32_t s, n, start, period, frames;
    do {   // until a whole stamp is seen: the interrupt may write meanwhile
        s = bc_.seq;
        n = bc_.n;
        start = bc_.cycle;
        period = bc_.period;
        frames = bc_.frames;
    } while ((s & 1u) || s != bc_.seq);
    *frame = 0;
    if (!period || !cyclesFn_) return n;
    // whole periods either side of the last start; unsigned, as the counter wraps
    uint32_t k, into;
    const uint32_t after = cycles - start;
    if (after < 0x80000000u) {
        k = n + after / period;
        into = after % period;
    } else {   // before it: the queue drained a block or more after the input
        const uint32_t before = start - cycles, back = (before + period - 1) / period;
        k = n > back ? n - back : 1;
        into = back * period - before;
    }
    *frame = (uint16_t)((uint64_t)into * frames / period);
    return k;
}

// As many as bring `load` back under peakExit, and no more voices than land before the next panic. A rung is priced
// with every voice of its lane held; a detail rung thins only the notes still to start.
DBOY_COLD int Instrument::rungsFor(float load) const {
    int heard[kSounds], cap[kSounds], coming[kSounds] = {}, rungs = 0, voices = 0;
    for (int i = 0; i < nev_; ++i) coming[ev_[i].part] += ev_[i].on;
    for (int p = 0; p < kSounds; ++p) {
        heard[p] = active_[p] + coming[p];
        cap[p] = cap_[p];
    }
    const int from = governor_.level();
    for (float over = load - governor_.config().peakExit; over > 0.0f && from + rungs < ladder_.count; ++rungs) {
        const cost::Step& s = ladder_.steps[from + rungs];
        float saved = s.saved();
        if (s.part < kSounds && s.action == cost::Action::StealVoice) {
            if (--cap[s.part] >= heard[s.part]) continue;
            if (++voices > governor_.config().panicHoldBlocks) break;
        } else if (s.part < kSounds && s.action == cost::Action::Detail && coming[s.part] < desc_[s.part].voices)
            saved *= (float)coming[s.part] / (float)desc_[s.part].voices;
        over -= saved * onceLoad_;
    }
    return rungs;
}

// One lane's detail a block: working a lane out again takes up to a tenth of a block. It thins only notes still to
// start, so without room it waits, kLaneWait blocks at most.
DBOY_COLD int Instrument::nextLevel(int goal, float load) {
    if (goal <= level_) {
        laneWait_ = 0;
        return goal;
    }
    const bool full = load > kLaneLine && ++laneWait_ < kLaneWait;
    int at = level_, lane = -1;
    for (; at < goal && at < ladder_.count; ++at) {
        const cost::Step& s = ladder_.steps[at];
        if (s.action != cost::Action::Detail) continue;
        if (full || (lane >= 0 && s.part != lane)) return at;
        lane = s.part;
    }
    laneWait_ = 0;
    return goal;
}

void Instrument::beginBlock() {
    blockFrom_ = cyclesFn_ ? cyclesFn_() : 0;
    stampBlock();
    fxHoldAck_ = fxHoldReq_;
    takeRequests();
    takeMidi();
    runClock();
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
    const int was = level_;
#endif
    if (autoDegrade_ && loadFn_) {
        // giveBack: a share of a block. It descends only if the recent peak has room
        const int at = governor_.level();
        const float giveBack = at > 0 && at <= ladder_.count ? ladder_.steps[at - 1].saved() * onceLoad_ : 0.0f;
        float load = loadFn_();
        const float steady = steadyFn_ ? steadyFn_() : 0.0f;
        // The ladder's first rung: over the line, falling voices under kTailRung fade out, quietest first, as many as
        // the overshoot needs. The ladder judges the load without them.
        const float line = governor_.config().enter;
        if (load > line) load -= voicePool_.endQuiet(kTailRung, (load - line) / onceLoad_) * onceLoad_;
        // What sounds, what waits, and the dearest recent step line. A block is late from about 93%, so room is made
        // before the line comes.
        const float ahead = cyclesFn_ ? load + (stepUnits_ - startsCost_ + waitUnits_) * onceLoad_ : 0.0f;
        const float most = ahead > load ? ahead : load;
        level_ = nextLevel(governor_.update(load, ladder_.count, giveBack,
                                            most >= governor_.config().panic ? rungsFor(most) : 0, ahead, steady),
                           load);
        const bool tight = level_ > 0 || load > line;
        float tails = (kTailPeak - governor_.recentPeak()) / onceLoad_;
        if (const float kept = (kTailPeak - steady) / (kUnitLoad * AheadLoad::kKept); steadyFn_ && kept < tails)
            tails = kept;
        lanes_->setTailRoom(tight ? 0.0f : tails);
        // that block's own starts are not in this one
        startRoom_ = ((kStartLine - load) / onceLoad_ + startsCost_) * kStartTrust;
        // a cap taken counts at once, not when the tails have rung out (syncParts gives the next block's caps)
        if (tight) lanes_->trimOne();
    } else if (!autoDegrade_) {
        governor_.reset();
        level_ = 0;
        lanes_->setTailRoom(0.0f);
        startRoom_ = kNoLimit;
    }
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
    if (level_ != was) ++trace_.changes;
    if (level_ > trace_.deepest) trace_.deepest = level_;
    ++trace_.blocks[level_ < kTraceLevels - 1 ? level_ : kTraceLevels - 1];
#endif
    if (trialStep_ == kTrialKept) takeTrial();
    findMoved();
    laySlots();
    syncParts();
}

// The lanes findMoved() found, and all when sounds have just landed. An effect that stays in its record keeps its
// echoes over a song change; a new one starts on a clean line, at once while the pool has any, else when an old one is
// emptied.
void Instrument::laySlots() {
    if (fxHoldReq_) return;   // clearFx, in the main loop, has them
    uint32_t off = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0].laneFxOff;
    // the song's kit has another effect there: ignore the switch, as its locks are
    if (tp_->songKit.on) off &= ~app::marksLost(tp_->songKit.lanes);
    for (uint32_t m = insertOffOn_ & ((1u << kSounds) - 1); m; m &= m - 1) {
        const int l = __builtin_ctz(m);
        for (int k = 0; k < cap::kLaneFx; ++k)
            if (sound(l).slots.rec[k].effect == core::unit::LaneAmp) off |= app::laneFxBit(l, k);
    }
    if (off != slotsOff_) {
        for (int l = 0; l < kSounds; ++l)
            if (((off ^ slotsOff_) >> (l * cap::kLaneFx)) & ((1u << cap::kLaneFx) - 1)) slotsMoved_ |= 1u << l;
        slotsOff_ = off;
    }
    const uint32_t due = binding_ > 0 ? (1u << kSounds) - 1 : slotsDue_ | res_.takeSlotsTouched();
    slotsDue_ = 0;
    for (uint32_t m = due; m; m &= m - 1) {
        const int l = __builtin_ctz(m);
        fx::lane::Settings s = sound(l).slots;
        const uint8_t opened = app::opensSlots(sound(l).movers);
        if (opened != slotOpened_[l]) {
            slotOpened_[l] = opened;
            slotsMoved_ |= 1u << l;
        }
        res_.laySlots(l, s);
        setLaneFx(l, s);
    }
}

// How far a hit's start drifts at full DRIFT: a drum keeps its attack.
static constexpr float kDriftStartSecs = 0.0015f;

void Instrument::driftHit(int part, SampleHit& h, core::Tick t) {
    // the lane's own knob, and COLOUR's
    float amount = h.drift + lanes_->driftAmount(part);
    if (!(amount > 0.0f)) return;
    if (amount > 1.0f) amount = 1.0f;
    engines::colour::Drift d;
    uint32_t rStart = 0;
    lanes_->drift(part, t, amount, d, rStart);
    h.level *= d.gain;
    h.step *= (double)lean::fastExp2((float)d.cents * (1.0f / 1200.0f));
    const float tone = lean::fastExp2(d.oct);   // the sampler's own filter: COLOUR's may not be running
    h.cutoff = h.cutoff * tone > 18000.0f ? 18000.0f : h.cutoff * tone;
    h.peak = h.peak * tone > 18000.0f ? 18000.0f : h.peak * tone;
    if (h.peak < h.cutoff) h.peak = h.cutoff;
    // Later only. Never on a loop: its points were fitted
    if (h.mode == 2 || h.reverse || h.cutLane) return;   // a slice meets the one before it
    const double room = (h.end - h.start) * 0.125;
    double by = (double)(amount * kDriftStartSecs * ((float)(rStart >> 8) * (1.0f / 16777216.0f))) * sr_ * h.step;
    if (by > room) by = room;
    if (by > 0.0) h.start += by;
}

// A loop at rest plays as its knobs say, hard join and all. For a second after they move, or while anything but the
// player's own project holds them, nobody has listened to the join, so it gets a short one (joinLoop).
__attribute__((noinline)) void Instrument::loopHit(int lane, const snd::Pages* smp, SampleHit& h) {
    if (h.mode != 2) return;
    LoopSeen& was = loopSeen_[lane];
    const int16_t now[] = {snd::smp(smp, PG_SMP, 0),         snd::smp(smp, PG_SMP, 1),
                           snd::smp(smp, PG_SMP, 2),         snd::smp(smp, PG_LOOP, LP_XFADE),
                           snd::smp(smp, PG_LOOP, LP_SFINE), snd::smp(smp, PG_LOOP, LP_EFINE),
                           snd::smp(smp, PG_LOOP, LP_IN)};
    static_assert(sizeof now == sizeof was.knob, "one of each");
    if (memcmp(was.knob, now, sizeof now)) {
        // another sample is another loop, not a turn
        if (was.any && was.knob[0] == now[0]) was.moved = clock_ + (uint64_t)(uint32_t)sr_;
        else was.moved = 0;
        was.any = true;
        memcpy(was.knob, now, sizeof now);
    }
    if (applyLoopFit(h, *pj_, (int)(h.smp - lib_->items))) return;
    if (clock_ < was.moved || loopHeld(*pj_, *tp_, lane, true)) joinLoop(h, sr_);
}

static uint8_t vel127(float vel01) {
    const int v = (int)(vel01 * 127.0f + 0.5f);
    return (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
}

// noinline: as moveMix
__attribute__((noinline)) void Instrument::previewNotes(int frames) {
    const uint64_t end = clock_ + (uint64_t)frames;
    bool live = false;
    for (PreviewNote& pn : preview_) {
        if (pn.state == 0 && pn.at < end && snd::sampler(*pj_, previewPart_)) {
            hear(sound(previewPart_).params[0], -1);
            pn.state = 2;
        }
        if (pn.state == 0 && pn.at < end) {
            const int k = allocNote(previewPart_, pn.midi, true);
            Ev e;
            e.on = 1;
            e.part = (uint8_t)previewPart_;
            e.offset = (int16_t)(pn.at > clock_ ? pn.at - clock_ : 0);
            e.vel = 100.0f / 127.0f;
            e.live = 1;
            if (k >= 0) {
                e.note = (uint8_t)k;
                e.gen = notes_[previewPart_][k].gen;
                if (queue(e)) {
                    pn.slot = (int8_t)k;
                    pn.gen = e.gen;
                    pn.state = 1;
                } else {
                    notes_[previewPart_][k].used = false;
                    pn.state = 2;
                }
            } else {
                pn.state = 2;
            }
        }
        if (pn.state == 1 && pn.off < end) {
            Ev e;
            e.on = 0;
            e.part = (uint8_t)previewPart_;
            e.note = (uint8_t)pn.slot;
            e.gen = pn.gen;
            e.offset = (int16_t)(pn.off > clock_ ? pn.off - clock_ : 0);
            if (!queue(e)) endLaneNote(previewPart_, pn.slot, pn.gen);
            pn.state = 2;
        }
        live = live || pn.state != 2;
    }
    if (!live) previewPart_ = -1;
}
__attribute__((noinline)) void Instrument::keepTrial() {   // noinline: as moveMix
    trialStep_ = kTrialKept;
    if (trialOn_ >= 0) leaving_ |= 1u << trialOn_;
    if (trialNext_ >= 0) leaving_ |= 1u << trialNext_;
}
__attribute__((noinline)) void Instrument::meterStarts() {   // noinline: as moveMix
    meterAsked_ = false;
    meterLeft_ = (int)(kMeterRest * sr_);
}
__attribute__((noinline)) void Instrument::moveMix(uint8_t rests) {   // noinline: out of render(), which lies in ITCM
    fx_.moveMix(res_.fx(), rests, mixMoved_);
    mixDue_ = false;
}
void Instrument::layDuck(int p) {   // a knob or a lock, plus the movers; the source has none
    fx_.setDuckAmount(
        p,
        p == duckSource_
            ? 0.0f
            : lean::fclamp((float)res_.colour(p)[engines::colour::DUCK] * 0.001f + duckMoved_[p], 0.0f, 1.0f));
}
void Instrument::moverHit(int p, const NoteStart& ns) { movers_.hit(p, vel127(ns.vel01), ns.value); }

// A line that changes its sound (a pick, a kit, a card, a song, SOURCE) starts it too, so the sound is compared here.
void Instrument::duckStart(int offset) {
    const app::Sound& s = sound(duckSource_);
    // one picked by hand has no preset's number
    const uint32_t sample = s.engine == core::unit::Sampler ? (uint16_t)s.params[0] : 0u;
    uint32_t now = (uint32_t)(duckSource_ + 1);
    for (const uint32_t v :
         {(uint32_t)s.engine, (uint32_t)(uint16_t)s.preset, (uint32_t)(uint16_t)s.trim, sample, (uint32_t)loudSong_})
        now = (now ^ v) * 16777619u;
    if (now != duckSound_) {
        duckSound_ = now;
        fx_.duckSourceIsNew();
    }
    fx_.duckHit(offset);
}

// What a hit does to other lanes, also one with no voice or left out of a stem: movers, the pump, CHOKE (Sampler::start
// ends its own lane's).
DBOY_COLD void Instrument::toOthers(const NoteStart& ns, const app::Lock* locks, int nLocks, int offset) {
    const int p = ns.part;
    movers_.struck(p, vel127(ns.vel01));
    if (p == duckSource_) duckStart(offset);
    if (outOnly(p)) return;
    int group = chokeOf(sound(p));
    for (int i = 0; ns.sampler && i < nLocks; ++i)
        if (locks[i].key == app::lockKey(app::PG_SAMP, 7)) group = locks[i].value;
    if (group > 0) choke(p, group);
}

// Of two hits together the later lane's sounds: one that waits for its turn in this block is called off.
DBOY_COLD void Instrument::choke(int p, int group) {
    for (int q = 0; q < kSounds; ++q) {
        if (q == p) continue;
        sampler_[q].choke(group);
        if (snd::sampler(*pj_, q) || chokeOf(sound(q)) != group) continue;
        lanes_->endAll(q);
        for (int i = 0; i < nev_; ++i)
            if (ev_[i].on && ev_[i].part == q) notes_[q][ev_[i].note].used = false;
    }
}

DBOY_COLD void Instrument::findGuides(bool any) {
    uint32_t bits = any ? loudLanes(pj_->mixMovers) : 0;
    for (uint32_t t = any ? movable_ : 0; t; t &= t - 1) bits |= loudLanes(sound(__builtin_ctz(t)).movers);
    loudFrom_ = (uint16_t)bits;
}

// Before the fader, PUMP and the lane's own effects.
DBOY_COLD void Instrument::hearLanes(int frames) {
    if (!useFx_) return;   // a lane has its own buffer only there
    for (uint32_t t = loudFrom_; t; t &= t - 1) {
        const int p = __builtin_ctz(t);
        movers_.loud(p, sounding_ & t & -t ? loudnessOf(outL_[p], outR_[p], frames) : 0.0f);
        // a stem: it played only to be heard here
        if (onlyLane_ < 0 || p == onlyLane_ || (p == duckSource_ && fx_.unheard())) continue;
        memset(outL_[p], 0, (size_t)frames * sizeof(float));
        memset(outR_[p], 0, (size_t)frames * sizeof(float));
        sounding_ &= ~(t & -t);
    }
}

DBOY_COLD bool Instrument::guides(int p) const {
    return onlyLane_ >= 0 && (loudLanes(sound(onlyLane_).movers) | loudLanes(pj_->mixMovers)) >> p & 1;
}

// The lane's hit with the sound on trial. False: its sample has no audio (any more), and the lane plays its own.
__attribute__((noinline)) bool Instrument::trialHit(const NoteStart& ns, const Lock* locks, int nLocks, int pitch,
                                                    SampleHit& h) {
    const Sound& so = trial_[trialAt_].sound;
    const snd::Pages* pg = snd::pagesOf(so);
    if (so.engine != core::unit::Sampler ||
        !makeHit(pg, locks, nLocks, pitch, ns.vel01 * 127.0f, *lib_, sr_, h, pj_->key))
        return false;
    if (ns.slice < 0) {
        loopHit(ns.lane, pg, h);
        return true;
    }
    if (const SliceMap* m = findSlices(*pj_, (int)(h.smp - lib_->items));
        m && applySlice(h, pg, *m, ns.slice, ns.sliceRev, bpm(), ns.lane, ns.sliceAt))
        return true;
    // Not cut into slices yet: a hit plays whole, a loop the same share of itself as the lane's own would. The next
    // slice ends it.
    h.mode = 0;
    h.cutLane = (uint8_t)(ns.lane + 1);
    const SliceMap* own = findSlices(*pj_, pj_->sounds[ns.lane].params[0]);
    if (h.smp->role || !own || ns.slice >= own->count || !own->frames) return true;
    const double share = (double)(h.length - 1) / own->frames;
    h.start = own->s[ns.slice].start * share;
    if (ns.slice + 1 < own->count) h.end = own->s[ns.slice + 1].start * share;
    else h.end = h.length - 1;
    return true;
}

int32_t Instrument::noteOn(const NoteStart& ns, int offset) {
    app::Lock locks[app::kLocksPerStep];   // let go of the handle first, whatever happens to the note
    const int nLocks = reserved_.take(ns.ahead, locks);
    const int p = ns.part;
    if (p >= kSounds) return -1;
    toOthers(ns, locks, nLocks, offset);
    const bool kept = onlyLane_ >= 0 && ns.lane != onlyLane_;
    // a stem: the source plays on for the pump, and the section keeps it out; so does a lane a mover listens to
    if (kept && !(p == duckSource_ && fx_.unheard()) && !guides(p)) return -1;
    if (!kept) fx_.noteHit(offset);
    // the sent note's slot rides in the handle, so the end goes where the start did
    const int sent = rendering_ ? 0 : sendOn(ns);
    const int32_t sentBits = (int32_t)sent << kSentShift;
    if (outOnly(ns.lane)) return sent ? (sentBits | kNoInternal) : -1;
    // a chord step on a sound that is a chord already: only its root (MIDI has the whole chord)
    int pitch = ns.pitch;
    if (ns.toRoot && ns.toRoot != NoteStart::kChordRoot &&
        rootOnly(sound(p), *lib_, locks, p == trialOn_ && otherEngine(p) ? 0 : nLocks) != RootOnly::No) {
        if (ns.toRoot == NoteStart::kChordOther) return sent ? (sentBits | kNoInternal) : -1;
        pitch += ns.toRoot;
    }
    // the part changed type since the step was read
    if (snd::sampler(*pj_, p) != (ns.sampler != 0)) return sent ? (sentBits | kNoInternal) : -1;
    if (p == previewPart_ && preview_[0].state == 0) endPreview();
    if (snd::sampler(*pj_, p)) {
        const snd::Pages* ln = snd::samplerPages(*pj_, ns.pattern, ns.lane);
        SampleHit hit;
        int32_t h = -1;
        const bool tried = p == trialOn_ && trialHit(ns, locks, nLocks, pitch, hit);
        bool played = tried || makeHit(ln, locks, nLocks, pitch, ns.vel01 * 127.0f, *lib_, sr_, hit, pj_->key);
        if (tried) {
        } else if (played && ns.slice >= 0) {   // the slices may have changed since: then nothing, not the whole sample
            const SliceMap* sm = findSlices(*pj_, (int)(hit.smp - lib_->items));
            played = sm && applySlice(hit, ln, *sm, ns.slice, ns.sliceRev, bpm(), ns.lane, ns.sliceAt);
            tp_->hitSlice[ns.lane] = (uint8_t)(ns.slice | (hit.reverse ? 0x80 : 0));
        } else if (played) {
            loopHit(ns.lane, ln, hit);
        }
        if (played) {
            recolour();   // a DRIFT locked on this step must be in the patch before the dice are read
            driftHit(p, hit, ns.hand ? tp_->handAtMs[ns.lane] : ns.tick);
            h = sampler_[p].start(hit, cap_[p], offset);
        }
        if (h >= 0) tellHit(p, hit, (uint32_t)ns.tick, 0);
        // COLOUR's filter envelope, with the step's own ENV lock
        if (h >= 0) {
            recolour();
            lanes_->hit(p, ns.vel01);
            moverHit(p, ns);
            movers_.begin(p, *sampler_[p].noteMove(h));
            struck_ |= 1u << p;
            starts_ |= 1u << p;
        }
        if (h < 0) return sent ? (sentBits | kNoInternal) : -1;
        return (h & ((1 << kSentShift) - 1)) | sentBits;
    }
    const int k = nev_ < kChordNotes - 1 ? allocNote(p, pitch, false) : -1;   // leaves room for an end
    if (k < 0) return sent ? (sentBits | kNoInternal) : -1;
    moverHit(p, ns);
    Ev e;
    e.on = 1;
    e.part = (uint8_t)p;
    e.note = (uint8_t)k;
    e.gen = notes_[p][k].gen;
    e.offset = (int16_t)offset;
    e.vel = ns.vel01;
    e.tick = ns.tick;
    e.hand = ns.hand;
    e.value = ns.value;
    e.nLocks = p == trialOn_ && otherEngine(p) ? 0 : (uint8_t)nLocks;
    for (int i = 0; i < e.nLocks; ++i) e.locks[i] = locks[i];
    queue(e);
    return kLaneTag | sentBits | (int32_t)(notes_[p][k].gen << 5) | k;
}

void Instrument::noteOff(int part, int32_t handle, int offset) {
    if (part >= kSounds || handle < 0) return;
    sendOff((handle >> kSentShift) & 0x3F);
    if (handle & kNoInternal) return;
    handle &= ~(0x3F << kSentShift);
    // by the handle, not the part's type now
    if (!(handle & kLaneTag)) {
        sampler_[part].release(handle, offset);
        return;
    }
    const int k = handle & 31, gen = (handle >> 5) & 0x3FF;
    if (k >= kNotes || !notes_[part][k].used || notes_[part][k].gen != gen) return;
    Ev e;
    e.on = 0;
    e.part = (uint8_t)part;
    e.note = (uint8_t)k;
    e.gen = (uint16_t)gen;
    e.offset = (int16_t)(offset + (maySlide(part) ? kTouch : 0));
    if (!queue(e)) endLaneNote(part, k, gen);   // no room to wait
}

static bool sameLocks(const app::Lock* a, const app::Lock* b, int n) {
    for (int i = 0; i < n; ++i)
        if (a[i].key != b[i].key || a[i].value != b[i].value) return false;
    return true;
}

uint8_t Instrument::reserveAhead(int lane, const app::Lock* locks, int n) { return reserved_.reserve(lane, locks, n); }
void Instrument::releaseAhead(uint8_t handle) { reserved_.release(handle); }
int Instrument::aheadHeld() const { return reserved_.held(); }

bool Instrument::aheadFits(int p, const app::Lock* locks, int n) const {
    const Ahead& a = aheadOf_[p];
    return a.state == 2 && a.n == n && a.gen == res_.generation(p) && a.engine == lanes_->engine(p) &&
        sameLocks(a.locks, locks, n);
}

void Instrument::prebuild() {
    if (!seq_ || !lanes_) return;
    for (int p = 0; p < kSounds; ++p) {
        app::Lock locks[app::kLocksPerStep];
        const int n = p == trialOn_ && otherEngine(p) ? 0 : seq_->locksAhead(p, locks);
        if (n <= 0) continue;
        Ahead& a = aheadOf_[p];
        // read the generation the interrupt moves now, not a value from before
        std::atomic_signal_fence(std::memory_order_seq_cst);
        const uint32_t gen = res_.generation(p);
        if (a.state == 2 && a.n == n && a.gen == gen && a.engine == lanes_->engine(p) && sameLocks(a.locks, locks, n))
            continue;
        a.state = 1;   // the interrupt leaves it alone from here
        std::atomic_signal_fence(std::memory_order_seq_cst);
        res_.resolve(p, locks, n, aheadTable_);
        a.engine = lanes_->compileSpare(p, aheadTable_.params);
        a.n = (uint8_t)n;
        for (int i = 0; i < n; ++i) a.locks[i] = locks[i];
        a.gen = gen;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        // the sound moved meanwhile: this may be half old, half new
        a.state = a.engine && res_.generation(p) == gen ? 2 : 0;
    }
}

// Under load a chord wider than its part's cap loses notes before they start, not after a note-on. A live key and a
// preview always start.
void Instrument::dropSurplusStarts() {
    for (int p = 0; p < kSounds; ++p) {
        if (cap_[p] >= sound(p).voices) continue;
        uint8_t midi[kChordNotes];
        Note* notes[kChordNotes];
        int n = 0;
        for (int i = 0; i < nev_; ++i) {
            const Ev& e = ev_[i];
            if (!e.on || e.part != p || e.live) continue;
            Note& o = notes_[p][e.note];
            if (!o.used || o.gen != e.gen) continue;
            midi[n] = (uint8_t)o.midi;
            notes[n++] = &o;
        }
        const uint64_t kept = chordKept(midi, n, cap_[p]);
        for (int i = 0; i < n; ++i)
            if (!((kept >> i) & 1)) notes[i]->used = false;
    }
}

// The oldest first, their releases still sound
void Instrument::trimNotes(int p, int most) {
    for (;;) {
        int sounding = 0, oldest = -1;
        for (int k = 0; k < kNotes; ++k) {
            const Note& o = notes_[p][k];
            if (!o.used || o.voice < 0) continue;
            ++sounding;
            if (oldest < 0 || o.order < notes_[p][oldest].order) oldest = k;
        }
        if (sounding <= most || oldest < 0) return;
        endLaneNote(p, oldest);
    }
}

// A lock on a step to come counts: it is not laid yet when the note before it ends.
bool Instrument::maySlide(int p) const {
    if (sound(p).colour[engines::colour::SLIDE] > 0) return true;
    const app::Ground& g = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0];
    if (!g.locked[p]) return false;
    int i = 0;
    app::findLocks(g, app::stepPos(p, 0), &i);
    for (; i < g.nLocks && g.locks[i].pos < app::stepPos(p + 1, 0); ++i)
        if (g.locks[i].key == app::kLockColour + engines::colour::SLIDE) return true;
    return false;
}

bool Instrument::slideNote(int p, Note& n) {
    const int ms = slideMs(p);
    if (ms <= 0) return false;
    Note* from = nullptr;
    // a chord under a hand comes within 30 ms, a step's at one tick
    const uint32_t least = n.live ? (uint32_t)(0.03f * (float)sr_) : 1;
    for (Note& o : notes_[p]) {
        if (!o.used || o.voice < 0 || o.live != n.live || n.at - o.at < least) continue;
        // its own pitch again, as in a ratchet: struck
        if (o.midi == n.midi) {
            endLaneNote(p, (int)(&o - notes_[p]));
            return false;
        }
        const int nearer = from ? abs(from->midi - n.midi) - abs(o.midi - n.midi) : 1;
        // a chord's nearest note; of two as near the one struck first, as the page draws it
        if (nearer > 0 || (!nearer && o.order < from->order)) from = &o;
    }
    if (!from || !lanes_->slide(p, (int32_t)(uint32_t)from->group, n.midi - from->midi, (float)ms * 0.001f))
        return false;
    n.voice = 0;
    n.group = from->group;
    from->used = false;
    from->voice = -1;
    return true;
}

static bool playsStrip(uint16_t engine) {
    const engines::EngineDesc* const d = engines::find(engine);
    return d && d->flags & engines::kReadsStrip;
}

// Notes within `within` of each other are a chord; a strum's share a tick. A drum's are no notes, but a LIVE lane's
// steps are, whatever it was before.
void Instrument::tellNote(int p, int midi, uint32_t at, uint32_t within) {
    const int role = sound(p).role;
    const bool drum = role && followOf(p, role) == Follow::Free && !playsStrip(type_[p]);
    fx_.sound(p, drum ? 0 : midi, at - soundAt_[p] <= within);
    soundAt_[p] = at;
}

void Instrument::tellHit(int p, const SampleHit& hit, uint32_t at, uint32_t within) {
    if (!hearsNotes()) return;
    const SampleItem& it = *hit.smp;
    // untagged, on KEY or CHORD: taken to be in the key
    const int note = it.root                         ? it.root
        : followOf(p, sound(p).role) != Follow::Free ? fx::lane::kRootNote + pj_->key
                                                     : 0;
    tellNote(p, note ? (int)((float)note + 12.0f * lean::fastLog2((float)(hit.step * sr_) / (float)it.rate) + 0.5f) : 0,
             at, within);
}

void Instrument::startLaneNote(const Ev& e) {
    const int p = e.part;
    Note& n = notes_[p][e.note];
    if (!n.used || n.gen != e.gen) return;
    n.at = e.live ? (uint32_t)clock_ + (uint32_t)e.offset : (uint32_t)e.tick;
    if (!e.value || !playsStrip(type_[p])) {   // else a sound by its number: no note, for an effect or a SLIDE
        if (hearsNotes()) tellNote(p, n.midi, n.at, n.live ? kTogether : 0);
        if (slideNote(p, n)) return;
    }
    trimNotes(p, cap_[p] - 1);
    float vel = e.vel;
    {
        const uint32_t c0 = cyclesFn_ ? cyclesFn_() : 0;
        const int16_t* values = nullptr;
        bool spare = false;
        if (e.nLocks && aheadFits(p, e.locks, e.nLocks)) {
            spare = true;   // by prebuild(), in the main loop
            ++ahead_.used;
        } else if (e.nLocks) {
            res_.resolve(p, e.locks, e.nLocks, locked_);
            values = locked_.params;
            ++ahead_.late;
        }
        core::NoteEvent ev{};
        const float v01 = vel > 1 ? 1.0f : vel;
        const int v127 = (int)(v01 * 127.0f + 0.5f);
        ev.lane = (uint8_t)p;
        ev.note = (int8_t)trialNote(p, n.midi);
        ev.vel = (uint8_t)(v127 < 1 ? 1 : v127);
        ev.step = core::kNoStep;
        ev.ratchet = 1;
        ev.value = e.value;
        ev.gate = 0xFFFF;   // held until endLaneNote; gate 0 would make PRISM and FM ring as one-shots
        ev.tick = e.live ? n.at : e.hand ? tp_->handAtMs[p] : e.tick;   // for the dice
        ev.origin = e.live ? core::Origin::Live : core::Origin::Step;
        const uint32_t c1 = cyclesFn_ ? cyclesFn_() : 0;
        const int32_t h = lanes_->start(p, ev, values, spare);
        // patch: the lock resolve. noteOn: the rest, a late compile too
        if (cyclesFn_) countStart(cyclesFn_() - c1, c1 - c0, values != nullptr);
        if (h == EngineLanes::kNoVoice) {
            n.used = false;
            return;
        }
        if (NoteMove* m = lanes_->noteMove(p, EngineLanes::slotOf(h))) movers_.begin(p, *m);
        n.voice = 0;   // the lane's handle is the note's group
        n.group = (uint64_t)(uint32_t)h;
        return;
    }
}

void Instrument::countStart(uint32_t on, uint32_t patch, bool built) {
    ++sec_.starts;
    sec_.builds += built ? 1u : 0u;
    sec_.patchSum += patch;
    sec_.noteOnSum += on;
    if (on > sec_.noteOnMax) sec_.noteOnMax = on;
    if (patch > sec_.patchMax) sec_.patchMax = patch;
}

void Instrument::endLaneNote(int part, int k, int gen) {
    if (k < 0 || k >= kNotes) return;
    Note& n = notes_[part][k];
    if (!n.used || (gen >= 0 && n.gen != gen)) return;
    n.used = false;
    if (n.voice >= 0) lanes_->release(part, (int32_t)(uint32_t)n.group);
    n.voice = -1;
}

DBOY_COLD void Instrument::setStrip(const Strip* strip, int late) {
    strip_ = strip;
    late_ = late;
    lanes_->setStrip(strip);
    for (int p = 0; p < kSounds; ++p) {
        if (!playsStrip(sound(p).engine)) continue;
        ++laneGen_[p];   // a patch keeps the pointer
        if (!strip) lanes_->keepOpen(p, false, 0);
    }
    syncAll_ = true;
    if (strip) return;
    seq_->listening(0, 0);
    tp_->staysOpen = 0;
}

DBOY_COLD bool Instrument::listens() const {
    for (int p = 0; p < kSounds; ++p)
        if (playsStrip(pj_->sounds[p].engine)) return !rendering_;
    return false;
}

DBOY_COLD void Instrument::tapLane(int lane, float* left, float* right, int frames) {
    if (take_) take_->inMix(left, right, frames, barNow(frames), fader(lane), main_);
    tapped_ = lane < kSounds && !playsStrip(type_[lane]);   // or it would go round
    if (!tapped_) return;
    for (int i = 0; i < frames; ++i) tap_[i] = 0.5f * (outL_[lane][i] + outR_[lane][i]);
    const float to = goesOut_ ? 1.0f : 0.0f, by = (to - outShare_) / (float)frames;
    if (by == 0.0f && goesOut_) return;
    for (int i = 0; i < frames; ++i) {
        const float g = outShare_ + by * (float)(i + 1);
        outL_[lane][i] *= g;
        outR_[lane][i] *= g;
    }
    outShare_ = to;
}

// While nobody feeds the strip its end stands, and the lanes that read it go on past it into silence.
DBOY_COLD void Instrument::hearStrip(int frames) {
    const bool fed = strip_->end() != stripEnd_;
    stripEnd_ = strip_->end();
    stripAt_ = fed ? stripEnd_ - (uint32_t)frames : stripAt_ + (uint32_t)frames;
    const float beat = tp_->playing ? fmodf(seq_->placeBeat(frames), 4.0f) : 0.0f;
    if (!tp_->playing || beat < beatWas_ || bar_ <= 0.0f) {
        // the last whole bar as it was, or by the tempo
        const int n = strip_->lines();
        bar_ = n > 1 ? (float)(strip_->line(n - 1).at - strip_->line(n - 2).at) : 240.0f / (float)bpm() * (float)sr_;
    }
    beatWas_ = beat;
    lanes_->hear(stripAt_, bar_, tp_->playing ? beat * 0.25f * bar_ : -1.0f);
    const app::Ground& g = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0];
    const uint32_t shut = tp_->playing ? 0 : tp_->shut;
    uint32_t readers = 0, open = 0;
    for (int p = 0; p < kSounds; ++p) {
        const engines::EngineDesc* d = lanes_->engine(p);
        if (!d || !(d->flags & engines::kReadsStrip)) continue;
        readers |= 1u << p;
        const int root = g.lanes[p].root;
        const bool heard = !rendering_ && !app::laneOut(*pj_, *tp_, p) && !(shut >> p & 1);
        const bool free = followOf(p, pj_->sounds[p].role) == Follow::Free;
        open |= (uint32_t)lanes_->keepOpen(p, heard, free ? root : app::laneTonic(root, pj_->key)) << p;
    }
    tp_->staysOpen = (uint16_t)open;
    tellFound(readers);
}

DBOY_COLD void Instrument::tellFound(uint32_t lanes) {
    const int n = strip_->marks();
    seq_->listening(lanes, n ? strip_->mark(n - 1).number : 0);
    // at most one in a block, and only the newest is not judged yet
    if (!n || strip_->mark(0).band == Strip::Unknown || strip_->mark(0).at == toldAt_) return;
    const Strip::Mark& m = strip_->mark(0);
    toldAt_ = m.at;
    const int vel = (int)(127.0f * sqrtf(m.loud) + 0.5f);
    seq_->found((double)(seq_->sampleClock() - blockFrames_) - (double)(int32_t)(stripAt_ - m.at) -
                    (heardLane_ < 0 ? late_ : 0),
                vel < 1         ? 1
                    : vel > 127 ? 127
                                : vel,
                m.number, m.band - Strip::Low, heardLane_);
}

void Instrument::renderLanes(int from, int to) {
    if (to <= from) return;
    for (int p = 0; p < kSounds; ++p) {
        {
            if (!lanes_->busy(p)) {
                lanes_->advance(p, to - from);
                continue;
            }
            lanes_->setGain(p, (useFx_ ? 1.0f : partGain_[p]) * kLaneHeadroom, useFx_ ? partGain_[p] : 1.0f);
            sounding_ |= 1u << p;
            const uint32_t c0 = cyclesFn_ ? cyclesFn_() : 0;
            for (int i = from; i < to; i += EngineLanes::kSeg)
                lanes_->render(p, outL_[p] + i, outR_[p] + i, to - i < EngineLanes::kSeg ? to - i : EngineLanes::kSeg);
            if (cyclesFn_) sec_.part[p] += (uint32_t)(cyclesFn_() - c0);
            continue;
        }
    }
}

// Works out again only what the locked values make (colour::lay).
DBOY_COLD void Instrument::recolour() {
    for (uint32_t t = res_.takeColourTouched(); t; t &= t - 1) {
        const int p = __builtin_ctz(t);
        if (p >= kSounds) continue;
        uint32_t laid = 0;
        const int16_t* c = res_.colour(p, &laid);
        const uint32_t moved = laid | colourLaid_[p];   // held now, or until now
        colourLaid_[p] = laid;
        lanes_->recolour(p, c, moved);
        if ((moved >> engines::colour::LEVEL) & 1)
            partGain_[p] = partGoal_[p] = laneGain(p, (laid >> engines::colour::LEVEL) & 1 ? c : sound(p).colour);
        if ((moved >> engines::colour::DUCK) & 1) layDuck(p);
        // its four; its two corners, LOW CUT, TILT and WIDTH
        constexpr uint32_t kStrip = 15u << engines::colour::LOW | 31u << engines::colour::LOW_FREQ;
        if (moved & kStrip) setStrip(p, c);
    }
}

// a stem takes every lane's: another lane's locked DUCK DEPTH moves this one too
void Instrument::fxSet(int lane, int part, const app::Lock* locks, int n, uint32_t token, int) {
    res_.fxLock(lane, part, locks, n, token);
}

void Instrument::fxRelease(int lane, uint32_t token, int) { res_.fxRelease(lane, token); }

void Instrument::fxReleaseAll() { res_.fxReleaseAll(); }

// noinline: rare, so kept out of render() and ITCM
__attribute__((noinline)) void Instrument::laySwitches() {
    const uint32_t so = slotOffWant_, io = insertOffWant_;
    for (int sl = 0; sl < cap::kSendSlots; ++sl) fx_.setSlotOn(sl, !((so >> sl) & 1u));
    for (int p = 0; p < kSounds; ++p) fx_.setInsertOn(p, !((io >> p) & 1u));
    slotOffOn_ = so;
    insertOffOn_ = io;
}

// The next block binds the new engine: this block has the old one's last output.
// Sounds have landed. A trial on a lane that went from a sampler to a synth, or back, ends with them.
DBOY_COLD uint32_t Instrument::enginesGoing() {
    if (trialOn_ >= 0 && snd::sampler(*pj_, trialOn_) != (sound(trialOn_).engine == core::unit::Sampler)) {
        trialNext_ = -1;
        trialStep_ = kTrialAsked;
    }
    uint32_t m = 0;
    for (int p = 0; p < kSounds; ++p)
        if (type_[p] != sound(p).engine && type_[p] != core::unit::Sampler) m |= 1u << p;
    return m;
}
DBOY_COLD void Instrument::keepLast(int frames) {
    if (!useFx_) {
        leaving_ = 0;
        return;
    }   // the effects are held: the lanes share one buffer
    for (int p = 0; p < kSounds; ++p) {
        last_[p][0] = outL_[p][frames - 1] * partGain_[p];
        last_[p][1] = outR_[p][frames - 1] * partGain_[p];
    }
}

// noinline: kept out of render()'s ITCM; the voices' own loops are the hot part
__attribute__((noinline)) void Instrument::renderSamplers(int frames) {
    if (frames < 1) return;   // told so, the compiler tests a loop's end once a frame, not twice
    float tl[kFxFrames], tr[kFxFrames];
    for (int p = 0; p < kSounds; ++p) {
        // a hit of this block has its voice already
        const bool own = type_[p] == core::unit::Sampler, sounds = sampler_[p].busy();
        if (!own && !sounds) continue;
        float gl = 0.0f, gr = 0.0f;
        const float g = useFx_ ? 1.0f : samplerFader(p);
        const bool plain = own && lanes_->plainGains(p, g, gl, gr);   // a neutral COLOUR is this same gain
        float* const was = samplerGain_[p];
        if (sounds) {
            sounding_ |= 1u << p;
            for (int i = 0; i < frames; ++i) tl[i] = tr[i] = 0.0f;
            sampler_[p].render(tl, tr, frames);
        }
        float* ol = outL_[p];
        float* orr = outR_[p];
        if (!own) {
            lean::add(ol, orr, tl, tr, g, g, frames);
            continue;
        }
        if (!plain) {   // COLOUR may ring on with nothing going in
            wrote_ |= 1u << p;
            lanes_->renderInput(p, sounds ? tl : nullptr, sounds ? tr : nullptr, ol, orr, frames);
        } else if (sounds) {   // LEVEL and PAN glide over the block; a silent lane starts on them
            lean::glide(ol, orr, tl, tr, was[0], was[1], (gl - was[0]) / (float)frames, (gr - was[1]) / (float)frames,
                        frames);
        }
        was[0] = gl;
        was[1] = gr;
    }
}

// Voice units spent before the block's notes start; without a cycle counter, by `queued` notes and sounds `changed`.
// `stays`: what sounds on with them (sampler voices, effects they wake). A line that also changed sounds is not kept as
// the dearest: it won't come again.
float Instrument::spentUnits(int queued, float changed, float* stays) {
    *stays = 0.0f;
    if (!cyclesFn_) return kQueueUnits * (float)queued + changed;
    float u = (float)(uint32_t)(cyclesFn_() - blockFrom_) / (kUnitCycles * (float)blockFrames_);
    int hits = 0;
    for (int p = 0; p < kSounds; ++p) hits += (int)((struck_ >> p) & 1u) & (int)(type_[p] == core::unit::Sampler);
    const float smp = ((float)(samplerPool_.inUse() - samplersIn_) + (float)hits * 0.5f) * cost::kSamplerVoice;
    const float asleep = fx_.asleepUnits();
    if (queued || hits) *stays = smp + 1.15f * asleep;
    // Effects that woke last block ran for part of it: the rest is not in its load yet
    const float climb = fxAsleep_ - asleep - (fxUnits_ - fxWas_);
    if (climb > 0.0f) *stays += climb;
    fxAsleep_ = asleep;
    stepUnits_ -= kStepFade;
    if (u + smp > stepUnits_ && changed <= 0.0f && !seq_->soundsLanded()) stepUnits_ = u + smp;
    return u;
}

// Per block while the note sounds. A lane's first also brings its COLOUR and the engine's setup, hence 1.25.
float Instrument::stays(int part, float voice) const {
    return cyclesFn_ && !lanes_->busy(part) ? voice * 1.25f + desc_[part].laneAt[0] : voice;
}

DBOY_COLD void Instrument::newSong() {
    loudSong_ = (uint8_t)(tp_->song.landed + tp_->song.fresh);
    matched_ = tp_->song.match;
    matchGain_ = powf(10.0f, matched_ / 80.0f);   // quarter dB
    loud_.forget();
}

DBOY_COLD void Instrument::hearSong(const float* left, const float* right, int frames) {
    // Lanes held back by hand: this counts only while there is no better. The song row's own mutes are the song.
    const auto thin = [&] {
        if (seq_->energyLevel() == EN_BREAK) return true;
        const uint32_t idle = snd::idle(*pj_);
        for (int l = 0; l < kLanes; ++l)
            if (!(idle >> l & 1) && laneOut(*pj_, *tp_, l) && !((tp_->songMutes & tp_->songMuted) >> l & 1))
                return true;
        return false;
    };
    if (loud_.take(left, right, frames, matchGain_, thin))
        tp_->song.loud = loud_.thin() && pj_->loud ? 0 : loud_.value();
}

void Instrument::render(float* left, float* right, int frames) {
    blockFrames_ = (uint32_t)frames;
    if (frames > kFxFrames) {
        for (int off = 0; off < frames; off += kFxFrames)
            render(left + off, right + off, frames - off < kFxFrames ? frames - off : kFxFrames);
        return;
    }
    SectionCycles s0;
    fx::FxSection::Cycles f0;
    if (cyclesFn_) {
        s0 = sec_;
        f0 = fx_.cycles();
    }
    for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.0f;
    const uint32_t ms = msFn_ ? msFn_() : 0;
    // engine-lane notes come back as events, sampler hits are scheduled inside the sampler
    const uint32_t cSeq = cyclesFn_ ? cyclesFn_() : 0;
    const int waited = nev_ - lateEnds_;
    seq_->process(frames, ms);
    recolour();
    if (lanes_) lanes_->setSeed(seq_->runSeed());   // a reseed holds from the next PLAY
    if (lanes_) updateMovers(frames);   // after the block's hits are in: PER HIT and EACH NOTE take them
    if (cyclesFn_) sec_.seq += (uint32_t)(cyclesFn_() - cSeq);
    // After the sequencer, so a step's effects locks are on for its own hits.
    bool useFx = false;
    for (int sl = 0; sl < cap::kSendSlots; ++sl) {
        const uint32_t want = throwWant_[sl], diff = want ^ throwOn_[sl];
        for (int p = 0; diff && p < kSounds; ++p)
            if ((diff >> p) & 1u) fx_.setThrow(p, sl, (want >> p) & 1u);
        throwOn_[sl] = want;
    }
    if (slotOffWant_ != slotOffOn_ || insertOffWant_ != insertOffOn_) laySwitches();
    if (!fxHoldReq_) {
        const uint8_t rests = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0].fxOff;
        res_.restFx(rests);
        fx_.flatStrips(rests >> app::OFF_EQ & 1);
        if (tp_->knobs.touched) res_.lookFx();   // a kit or a song landed inside this block
        const app::FxSettings& fx = res_.fx();
        if (fxRuns_ != (tp_->playing != 0)) fx_.run(fxRuns_ = !fxRuns_);
        if (fx_.lanes().timed()) placeFx(frames);
        fx_.setKey(pj_->key, pj_->scale);
        const bool laid = fx_.apply(fx, bpm(), res_.made());
        // also in a block the movers leave out: never the bare knobs
        if (mixDue_ || (laid && moving_ >> app::kMixLane & 1)) moveMix(rests);
        useFx = fx_.active();
    }
    if (meterAsked_) meterStarts();
    else if (meterLeft_ > 0) meterLeft_ -= frames;
    const bool meters = meterLeft_ > 0, looked = fx_.look(frames);
    leaving_ = seq_->soundsLanded() ? enginesGoing() : 0u;
    if (trialStep_ == kTrialAsked) keepTrial();
    // only there has a lane its own buffer
    const int heard = heardLane_;
    if ((meters || looked || leaving_ || heard >= 0 || loudFrom_) && !fxHoldReq_) useFx = true;
    if (useFx != useFx_)   // the fader moves into the section or out of it: its glide goes on from the same level
        for (int p = 0; p < kSounds; ++p) {
            const float g = samplerFader(p);
            for (float& was : samplerGain_[p]) was = useFx ? (g > 0.0f ? was / g : 0.0f) : was * g;
        }
    useFx_ = useFx;
    // its own effects, and a mover on its loudness, hear a lane before it is panned
    if (const uint32_t after = useFx ? fx_.lanes().busy() | loudFrom_ : 0; after != panAfter_) {
        for (int p = 0; p < kSounds; ++p) lanes_->panAfter(p, (after >> p) & 1u);
        panAfter_ = after;
    }
    if (matched_ != tp_->song.match || loudSong_ != (uint8_t)(tp_->song.landed + tp_->song.fresh)) newSong();
    const float match = rendering_ ? 1.0f : matchGain_;
    const float main = pj_->master / 127.0f * kMasterScale * match;
    if (main != main_ || memcmp(partGain_, partGoal_, sizeof partGain_) != 0) glideLevels(frames, main);
    fx_.struck(starts_);
    starts_ = 0;
    // a step line changed the sounds: the next block binds their levels, for these hits
    if (!seq_->soundsLanded()) struck_ = 0;
    sounding_ = 0;
    for (int p = 0; p < kSounds; ++p) {
        if (useFx) {
            outL_[p] = partL_[p];
            outR_[p] = partR_[p];
            if ((wrote_ >> p) & 1u) {
                memset(partL_[p], 0, sizeof partL_[p]);
                memset(partR_[p], 0, sizeof partR_[p]);
            }
        } else {
            outL_[p] = left;
            outR_[p] = right;
        }
    }
    if (useFx) wrote_ = 0;
    if (previewPart_ >= 0) previewNotes(frames);
    if (strip_) hearStrip(frames);
    // into time order
    for (int i = 1; i < nev_; ++i)
        for (int j = i; j > 0 && ev_[j - 1].offset > ev_[j].offset; --j) {
            const Ev t = ev_[j];
            ev_[j] = ev_[j - 1];
            ev_[j - 1] = t;
        }
    if (level_ > 0) dropSurplusStarts();
    lateEnds_ = 0;   // the ends kTouch carries into the next block
    while (lateEnds_ < nev_ && !ev_[nev_ - 1 - lateEnds_].on && ev_[nev_ - 1 - lateEnds_].offset >= frames) ++lateEnds_;
    const int due = nev_ - lateEnds_;
    // Notes without room wait for the next block (0.7 ms). All wait when a step line changed the sounds: the next block
    // binds them, the one after starts the notes, so a kit's downbeat plays the kit.
    if (seq_->soundsLanded()) binding_ = kBinding;
    const bool binds = binding_ > 0;
    if (binds) --binding_;
    int pos = 0, i = 0, starts = 0;
    float wakes = 0.0f;
    startsCost_ = spentUnits(nev_ - waited, lanes_->settleChanges(), &wakes);
    waitUnits_ = 0.0f;
    float room = startRoom_ - startsCost_ - wakes;
    for (; i < due && !binds; ++i) {
        const Ev& e = ev_[i];
        if (e.on) {
            const EngineLanes::StartCost c =
                lanes_->startCost(e.part, e.nLocks > 0, !aheadFits(e.part, e.locks, e.nLocks));
            const float more = stays(e.part, c.stays);
            room -= c.once + more;
            const int always = waited && (!cyclesFn_ || more <= 0.0f || waitBlocks_ >= kStartWait) ? kStartsAlways : 0;
            if (++starts > always && room < 0.0f && nev_ - i < kChordNotes / 2) break;
            startsCost_ += c.once;
        }
        const int at = e.offset < 0 ? 0 : e.offset > frames ? frames : e.offset;
        renderLanes(pos, at);
        pos = at;
        if (e.on) startLaneNote(e);
        else endLaneNote(e.part, e.note, e.gen);
    }
    renderLanes(pos, frames);
    const int waiting = nev_ - i;
    waitBlocks_ = waiting > lateEnds_ && !binds ? waitBlocks_ + 1 : 0;
    for (int j = 0; j < waiting; ++j) {
        ev_[j] = ev_[i + j];
        ev_[j].offset = (int16_t)(ev_[j].offset >= frames ? ev_[j].offset - frames : 0);
        if (ev_[j].on && !binds) waitUnits_ += stays(ev_[j].part, lanes_->startCost(ev_[j].part).stays);
    }
    nev_ = waiting;
    const uint32_t cSmp = cyclesFn_ ? cyclesFn_() : 0;
    if (leaving_) keepLast(frames);
    renderSamplers(frames);
    if (loudFrom_) hearLanes(frames);
    tapped_ = false;
    if (heard >= 0 && useFx) tapLane(heard, left, right, frames);
    if (cyclesFn_) sec_.sampler += (uint32_t)(cyclesFn_() - cSmp);
    const uint32_t cFx = cyclesFn_ ? cyclesFn_() : 0;
    if (useFx) {
        float gain[app::kSounds];
        for (int p = 0; p < app::kSounds; ++p) gain[p] = fader(p);
        uint32_t panned = 0;
        for (uint32_t m = panAfter_; m; m &= m - 1)
            if (const int p = __builtin_ctz(m);
                lanes_->fader(p, frames, !(sounding_ & m & -m) && !fx_.lanes().ringing(p), fx_.lanePan(p)))
                panned |= m & -m;
        fx_.setPanned(panned);
        fx_.process(outL_, outR_, gain, sounding_, left, right, frames);
        wrote_ |= sounding_ | fx_.heard();
        if (meters) meterLanes(frames);
    } else fx_.satOut(sounding_);
    if (cyclesFn_) {
        const uint32_t took = cyclesFn_() - cFx;
        sec_.fx += took;
        fxWas_ = fxUnits_;
        fxUnits_ = (float)took / (kUnitCycles * (float)frames);
    }
    audition_.render(left, right, frames);
    float pl = peak_[0], pr = peak_[1];
    limit_.process(left, right, frames, main_, pl, pr);
    if (tp_->playing && !rendering_) hearSong(left, right, frames);
    peak_[0] = pl;
    peak_[1] = pr;
    samplersIn_ = samplerPool_.inUse();
    for (int p = 0; p < kSounds; ++p)
        active_[p] = type_[p] == core::unit::Sampler ? sampler_[p].active() : lanes_->sounding(p);
    if (!tp_->playing) {
        bool rings = fx_.ringing();
        for (int p = 0; p < kSounds; ++p) rings |= active_[p] > 0;
        seq_->rings(rings);
    }
    ++sec_.blocks;
    if (cyclesFn_) noteWorst(s0, f0);
    clock_ += (uint64_t)frames;
}

// After the lane's fader and DUCK. Every other sample is enough.
__attribute__((noinline)) void Instrument::meterLanes(int frames) {
    const float keep = 1.0f - (float)frames / (kMeterFall * sr_);
    for (int p = 0; p < app::kSounds; ++p) {
        float at = laneLevel_[p] * keep;
        if (((sounding_ >> p) & 1u) || fx_.lanes().busy(p))
            for (int i = 0; i < frames; i += 2) {
                const float l = fabsf(outL_[p][i]), r = fabsf(outR_[p][i]);
                if (l > at) at = l;
                if (r > at) at = r;
            }
        laneLevel_[p] = at < 1e-5f ? 0.0f : at;
    }
}

void Instrument::noteWorst(const SectionCycles& s0, const fx::FxSection::Cycles& f0) {
    SectionCycles d;
    uint64_t total = 0;
    for (int p = 0; p < app::kSounds; ++p) {
        d.part[p] = sec_.part[p] - s0.part[p];
        total += d.part[p];
    }
    d.sampler = sec_.sampler - s0.sampler;
    d.fx = sec_.fx - s0.fx;
    d.seq = sec_.seq - s0.seq;
    total += d.sampler + d.fx + d.seq;
    if (total <= worst_->total) return;
    d.patchSum = sec_.patchSum - s0.patchSum;
    d.noteOnSum = sec_.noteOnSum - s0.noteOnSum;
    d.starts = sec_.starts - s0.starts;
    d.builds = sec_.builds - s0.builds;
    d.blocks = 1;
    const fx::FxSection::Cycles& f = fx_.cycles();
    fx::FxSection::Cycles df;
    df.mix = f.mix - f0.mix;
    df.amp = f.amp - f0.amp;
    df.comp = f.comp - f0.comp;
    for (int e = 0; e < fx::FxSection::EFFECTS; ++e) df.eff[e] = f.eff[e] - f0.eff[e];
    worst_->sec = d;
    worst_->fx = df;
    worst_->total = total;
}

}   // namespace audio
