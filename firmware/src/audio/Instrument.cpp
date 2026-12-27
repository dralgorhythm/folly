#include "core/capacity/Voices.h"
#include "audio/Instrument.h"

#include "audio/WaveBanks.h"
#include "audio/HostRows.h"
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

namespace audio {
static_assert(cost::kLaneFx == cap::kLaneFx, "the ladder has a rung for every slot of a lane");

using namespace app;
namespace snd = sounds;

namespace {
constexpr float kLaneHeadroom = 2.0f;    // the synth parts about 8 dB under the drums, as in the mockup; a full chord meets the limiter
constexpr float kMasterScale = 0.7f;        // the mockup's master gain law: master / 127 x 0.7
constexpr float kAuditionLevel = 0.6f;
constexpr float kTailRung = 0.01f;          // W13 B: a falling voice under -40 dB (after its lane's gain) is the first thing a heavy block gives up
constexpr float kTailPeak = 0.65f;          // tails ring past their lane's VOICES only while the recent peak is under this: the rest of the block stays free for new notes
constexpr float kStartLine = 0.88f;         // the load a block's note starts may bring it to, by the block before; the rest start a block later
constexpr float kStartTrust = 0.9f;         // ... and of the room to it only this share is given out: what a start adds is known to about a tenth
constexpr int kStartWait = 16;              // a note that adds a voice to a full block waits at most this many (12 ms) for what the governor takes off: an effect it gives up is gone by then
constexpr int kStartsAlways = 1;            // ... but never fewer once some wait, so every note starts (none need start in the block a full instrument is still queueing them)
constexpr float kQueueUnits = 0.3f;         // what a note that came this block has cost already, where no cycle counter says: read, priced and queued by the sequencer
constexpr float kUnitCycles = 1.2f * (float)cost::kPlainCycles;   // ... and in cycles a sample
constexpr float kStepFade = 1.0f / 4096.0f; // per block: how long the dearest step line is remembered (a unit in 3 s)
constexpr float kLaneLine = 0.80f;          // under this load a block has room to work a lane out again
constexpr int kLaneWait = 64;               // ... and past this many blocks (46 ms) it is done anyway
constexpr float kNoLimit = 1e9f;
}  // namespace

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
    syncAll_ = true;   // (what desc_ held was another project's)
    seenGoal_ = -1;
    stepUnits_ = waitUnits_ = 0.0f;
    samplerPool_.init(cap::kSamplerVoices);   // the voices every sampler part and the audition draw from
    voicePool_.init(cap::kVoices);   // the voices every synth lane draws from (DTCM on the board)
    if (!lanes_) lanes_ = new EngineLanes;
    lanes_->init((float)sampleRate, &voicePool_, nullptr, &lib, audio::hostArenaBytes());
    lanes_->faderOutside(true);   // COLOUR runs in the lane (filter, drive, bits, rate, pan); LEVEL stays the fader after the amp (FxSection)
    for (int i = 0; i < kSounds; ++i) {
        type_[i] = kTypeUnset;
        cap_[i] = 5;
        seenAmp_[i] = 0xFF;   // nothing seen yet: the first sync works everything out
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
    syncParts();   // the parts' instruments, voices and patches as the project has them, before any request arrives
}

// ---------------------------------------------------------------------------------------------------------------------------------
// main loop -> audio interrupt

bool Instrument::push(const Req& r) {
    const uint32_t h = qHead_;
    if (h - qTail_ >= 32) return false;   // full: a preview more or less does not matter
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
void Instrument::stopReading(const int16_t* lo, const int16_t* hi) {
    readLo_ = lo;
    readHi_ = hi;
    stopsAsked_ = stopsAsked_ + 1;
    if (!push({ReqStopReading, 0, 0})) stopsAsked_ = stopsAsked_ - 1;
}
void Instrument::trySound(int part, const Sound& so, const FxSettings& fx) {
    if (part < 0 || part >= kSounds || snd::sampler(*pj_, part) || !audio::rowOf(so.engine)) return;   // (an engine this build lacks)
    Trial& t = trial_[trialAt_ ^ 1];
    t.sound = so;
    t.fx = fx;
    trialNext_ = (int8_t)part;
    trialStep_ = kTrialAsked;
}
void Instrument::previewPreset(int part, int preset) {
    Sound so;
    FxSettings fx;
    if (part >= 0 && part < kSounds && presetReady(preset) && presetSound(*pj_, part, preset, so, fx)) trySound(part, so, fx);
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
    if (e.on) { struck_ |= 1u << e.part; starts_ |= 1u << e.part; }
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

DBOY_COLD void Instrument::placeFx(int frames) { fx_.setPlace(seq_->placeBeat(frames), tp_->playing != 0 && seq_->begun(), frames); }

// The trial asked for takes over (or the lane's own sound comes back), before this block's sounds are bound.
Follow Instrument::followOf(int lane, int role) const {   // the grid the lane's PITCH counts on, with a sound of that role on it (app/Spelling.h)
    return gridOf(lensOf(pj_->grounds[tp_->pat < kGrounds ? tp_->pat : 0].lanes[lane], (uint8_t)role, false));
}

DBOY_COLD void Instrument::takeTrial() {
    trialStep_ = kTrialRests;
    endPreview();
    const int was = trialOn_, to = trialNext_;
    bool held = false;
    for (int k = 0; k < 2; ++k) {   // count-ok: the lane that had it, the lane that gets it
        const int p = k ? to : was;
        if (p < 0 || (k && to == was)) continue;
        const Sound& a = sound(p);
        const Sound& b = p == to ? trial_[trialAt_ ^ 1].sound : pj_->sounds[p];
        if (a.engine == b.engine && a.trim == b.trim && !memcmp(a.params, b.params, sizeof a.params) && !memcmp(a.colour, b.colour, sizeof a.colour)) { held = true; continue; }   // loaded: it goes on
        for (int i = 0; i < kNotes; ++i) {   // what it holds starts over; its end still finds it
            Note& n = notes_[p][i];
            if (!n.used || n.voice < 0) continue;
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
        trialShift_ = (int8_t)(base(rootWith(h, pj_->sounds[to], t.sound, engines::paramsOf), t.sound.role) - base(h.root, pj_->sounds[to].role));
    }
    if (to < 0) { res_.lift(pj_->fx); return; }
    res_.lay(to, t.sound, !memcmp(&t.fx, &pj_->fx, sizeof t.fx) ? pj_->fx : t.fx);
    if (held) return;
    // three notes where the lane plays, up the key's chord (a drum: its own note three times), unless it plays first
    const LaneHead& h = pj_->grounds[tp_->pat < kGrounds ? tp_->pat : 0].lanes[to];
    const bool drum = roleDesc(t.sound.role).autoFollow == Follow::Free && t.sound.role != 0;
    const int root = drum ? h.root : h.root - h.root % 12 + pj_->key, third = scaleHas(pj_->scale, 3) && !scaleHas(pj_->scale, 4) ? 3 : 4;
    const int up[3] = {0, drum ? 0 : third, drum ? 0 : 7};   // count-ok: the three notes
    const uint64_t from = clock_ + (tp_->playing ? (uint64_t)(60.0 / bpm() * sr_) : 0u);
    previewPart_ = to;
    for (int k = 0; k < 3; ++k) {   // count-ok: the three notes
        preview_[k].midi = (int8_t)(drum ? root : scaleNote(root + up[k], pj_->key, pj_->scale));
        preview_[k].at = from + (uint64_t)(k * 0.18 * sr_);
        preview_[k].off = preview_[k].at + (uint64_t)(0.16 * sr_);
        preview_[k].state = 0;
        preview_[k].slot = -1;
    }
}

// Everything that reads the sample library's memory ends: the samplers, the audition, and the engines that play a sample (the rest play on).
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
            case ReqAudition:
            case ReqAuditionSlice: {
                // the raw sample, straight to the master (the mockup's auditionSample); one that is not loaded plays nothing
                if (r.a < 0 || r.a >= lib_->count) break;
                const SampleItem& it = lib_->items[r.a];
                if (!it.data || it.length < 2 || !it.rate) break;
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
                if (r.type == ReqAuditionSlice) {
                    const SliceMap* sm = findSlices(*pj_, r.a);
                    if (!sm || r.part >= sm->count || sm->frames != it.length) break;
                    h.start = sm->s[r.part].start;
                    h.end = r.part + 1 < sm->count ? sm->s[r.part + 1].start : it.length - 1;
                    h.reverse = (sm->s[r.part].flags & SLICE_REVERSE) != 0;
                    h.step *= pow(2.0, sm->s[r.part].pitch / 12.0);
                    h.level *= sm->s[r.part].level / 127.0f;
                }
                audition_.stopAll();
                audition_.start(h, 2, 0);
                break;
            }
            case ReqStop:
                sendAllOff();
                for (MidiHeld& m : held_) { if (m.used && m.sent) sendOff(m.handle); m.used = false; }   // (a key held for another machine: its slot is free again)
                sustain_ = 0;
                for (int p = 0; p < kSounds; ++p) {   // a wheel or bend held through a load does not detune the next project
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
                endSampleEngines();   // (which memory their notes read is theirs to know)
                stopsTaken_ = stopsTaken_ + 1;
                break;
            default: break;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// the parts follow the project

// The wheel's whole way: two semitones, as keyboards expect. In octaves, ModIn::bend's unit.
constexpr float kWheelOct = 2.0f / 12.0f;
void Instrument::ctlBend(int p, float v) {
    wheelBend_[p] = v * kWheelOct;
    layBend(p);
}
void Instrument::layBend(int p) {   // the wheel's and the movers', as one
    mod_[p].bend = wheelBend_[p] + moverBend_[p];
    lanes_->setMod(p, mod_[p]);
    sampler_[p].setBend(mod_[p].bend);
}
void Instrument::ctlWheel(int p, float v) {
    mod_[p].wheel = v;
    movers_.wheel(p, v);
    lanes_->setMod(p, mod_[p]);
    sampler_[p].setWheel(v);
}
void Instrument::ctlPressure(int p, float v) {
    mod_[p].pressure = v;
    movers_.touch(p, v);
    lanes_->setMod(p, mod_[p]);
}


fx::lane::LaneScope* Instrument::scopeOf(int lane) {
    fx::lane::LaneScope* s = lane >= 0 && lane < fx::lane::LaneScope::kRings ? fx_.scope() : nullptr;
    if (!s) return s;
    s->ask();
    if (lane < kSounds) s->level(lane, snd::levelOf(0, sound(lane).trim));
    return s;
}

float Instrument::laneGain(int p, const int16_t* colour) const { return snd::levelOf(colour[engines::colour::LEVEL], sound(p).trim); }

// One walk of the ladder for all the parts: asked part by part, with every lane's rungs taken, it was a twentieth of a block.
void Instrument::takenAt(int level, Taken& out) {
    for (ActionMask& a : out.actions) a = 0;
    for (int i = 0; i < kSounds; ++i) out.sound[i] = desc_[i];
    for (int s = 0; s < level && s < ladder_.count; ++s) {
        const cost::Step& st = ladder_.steps[s];
        out.actions[st.part] |= cost::bit(st.action);
        if (st.part < kSounds) cost::apply(desc_[st.part], st.action);
    }
    for (int i = 0; i < kSounds; ++i) { const cost::PartState whole = out.sound[i]; out.sound[i] = desc_[i]; static_cast<cost::PartState&>(desc_[i]) = whole; }
}

// The sounds whose values moved since the last block; eff is this block's from here on. The main loop says which it moved (watch), the song's own knobs
// which are theirs, and with neither a block has nothing to compare. Every sound is looked at where the rest must not come late: with a note played now,
// after a step line (it played its cards, TEMP landed) and while TEMP glides home, and when other sounds came. Without a main loop that watches
// (a long pass, a host that has none) the sounds are looked at in turn, and all of them the block before a step's notes: theirs is the dearest there is.
void Instrument::findMoved() {
    const bool soon = seq_ && seq_->lineAhead(2 * (int)blockFrames_), step = soon && seq_->lineAhead((int)blockFrames_);   // in the next block or this one; in this one
    const bool busy = nev_ > 0 || step;
    const uint8_t from = (uint8_t)(tp_->song.landed + tp_->kit.landed + tp_->songKit.on);
    landed_ = from != soundsFrom_;   // another song or kit since the last block
    soundsFrom_ = from;
    if (landed_ || heardRun_ != tp_->playGen) { heardRun_ = tp_->playGen; forgetNotes(~0u); }
    const bool watched = watched_ > 0;
    if (watched) watched_ = (uint8_t)(watched_ - 1);
    const bool every = everywhere_ || res_.laid() || nev_ > 0 || (!watched && (step ? !lookedAhead_ : soon)) || wasStep_ || landed_ || syncAll_ || binding_ > 0 || tp_->temp.spread || tp_->temp.gliding || found_;
    lookedAhead_ = soon && !step;
    wasStep_ = step;
    const uint32_t told = told_ | tp_->knobs.touched, look = every ? Resolver::kEvery : watched ? told : res_.inTurn() | told;
    told_ = 0;
    tp_->knobs.touched = 0;
    // A pedal can move an engine's knob on every lane at once: until all have followed it, a lane a block does, and none in a block that starts a step's
    // notes. (Not while it is parked: a song's own knobs keep their line. Nor when the notes wait for this block's sounds: binding_)
    looked_ = look || step;
    if (!looked_) { moved_ = 0; found_ = false; res_.stand(); return; }
    moved_ = res_.recompose(!tp_->temp.spread || binding_ > 0 ? kSounds : busy ? 0 : 1, look);
    found_ = moved_ & ~told;   // (a card, a pedal or a hand often moves several: the next block looks at them all)
    if (tp_->temp.spread && !res_.waiting()) tp_->temp.spread = 0;
    for (uint32_t m = res_.takeRest(); m; m &= m - 1) {
        const int p = __builtin_ctz(m);
        const bool moves = MoverHost::anyLive(sound(p).movers);
        if (moves && !((movable_ >> p) & 1u)) movers_.skip(p);   // (a hit from before it had one is not its)
        movable_ = (movable_ & ~(1u << p)) | (uint32_t)moves << p;
        slotsDue_ |= 1u << p;
    }
}

void Instrument::watch() {
    if (!seq_) return;
    if (const uint32_t m = res_.moved()) told_ = told_ | m;   // (the interrupt between the two leaves a bit too many, never one too few)
    watched_ = kWatchHolds;
}

void Instrument::syncParts() {
    const int goal = governor_.level() > level_ ? governor_.level() : level_;
    // most blocks: nothing moved, and nobody asks for a pass
    const uint32_t banksGen = banks_ ? banks_->gen() : 0u;
    if (!looked_ && !syncAll_ && !slotsMoved_ && !owed_ && fx_.ampHeld() == seenHeld_ && level_ == seenLevel_ && goal == seenGoal_ && banksGen == banksSeen_ && snd::idle(*pj_) == seenIdle_) return;
    if (!looked_ && !syncAll_) res_.still();   // (another reason brings this pass: the values are as they were)
    // the degrade ladder is rebuilt when what it is made of changes; the governor keeps its level (held to the new ladder), so a
    // knob turned under load does not hand the CPU back all at once
    bool changed[kSounds], anyChanged = false;
    snd::setAmpHeld(*pj_, fx_.ampHeld());   // which parts' amps run (the cost of an amp waiting for a slot is nothing)
    const uint8_t heldMoved = snd::ampHeld(*pj_) ^ seenHeld_;
    seenHeld_ = snd::ampHeld(*pj_);
    // Ten new sounds at once (a song or a kit landed): what each costs is asked by the load control alone, so while it takes nothing they are
    // priced one a block from the next one on, and the ladder is built after the last
    const bool rests = !(level_ | goal) && !syncAll_, later = rests && landed_;
    const uint32_t due = later ? 0u : rests ? owed_ & (0u - owed_) : owed_;   // (the lowest bit, or all)
    for (int i = 0; i < kSounds; ++i) {
        const uint8_t amp = (uint8_t)snd::ampModel(*pj_, i);
        const int16_t trim = sound(i).trim;
        changed[i] = amp != seenAmp_[i] || trim != seenTrim_[i] || ((heldMoved >> i) & 1) || ((moved_ >> i) & 1) || ((slotsMoved_ >> i) & 1);
        const uint32_t bit = 1u << i;
        if (!changed[i] && !(due & bit)) continue;
        seenAmp_[i] = amp;
        seenTrim_[i] = trim;
        const bool whole = syncAll_ || (due & bit) || (res_.dirty(i) & ~Resolver::kColourWords);
        if (whole && later) { desc_[i].voices = sound(i).voices; owed_ |= bit; }   // (all that is read of it with nothing taken)
        else if (whole) { desc_[i] = partDesc(*pj_, i, sound(i)); owed_ &= ~bit; }
        else if (!(owed_ & bit)) recolourDesc(*pj_, i, sound(i), desc_[i]);   // (a card can move every lane's filter in one block: ten patches not compiled only to cost the same)
        if (!(owed_ & bit) && (whole || ((slotsMoved_ >> i) & 1))) {
            fx::lane::Units u = fx::lane::unitsOf(fx_.lanes().settings(i), slotOpened_[i]);
            for (int k = 0; k < cap::kLaneFx; ++k) if ((offOf(i) >> k) & 1) u.full[k] = u.lite[k] = 0.0f;
            cost::setSlots(desc_[i], u.full, u.lite, u.last);
        }
        anyChanged |= changed[i];
    }
    const uint8_t fxMask = fxDesc(*pj_).fx;   // the shared effects in use
    bool ladderMoved = false;
    if (!owed_ && (due || anyChanged || fxMask != seenFx_ || snd::idle(*pj_) != seenIdle_)) {
        seenFx_ = fxMask;
        seenIdle_ = snd::idle(*pj_);
        uint32_t h = cost::kSignatureSeed;
        for (int i = 0; i < kSounds; ++i) h = cost::signature(desc_[i], h);
        h = cost::signature(snd::idle(*pj_), cost::signature(fxMask, h));
        if (h != ladderSig_) {
            ladderSig_ = h;
            buildLadder(*pj_, desc_, ladder_);   // (desc_ is every sound as it is now: working them out again was half of a kit landing's cost)
            if (level_ > ladder_.count) level_ = ladder_.count;
            ladderMoved = true;
        }
    }
    if (level_ != seenLevel_) { seenLevel_ = level_; ladderMoved = true; }
    // what the ladder has taken from the effects (the shared ones are its last part; the amps belong to their parts). They go at once, ahead of
    // the lanes' detail on the way to the governor's level (nextLevel), and so do voices: both save from the block they are gone
    const bool goalMoved = ladderMoved || goal != seenGoal_;
    Taken wanted, taken;   // at the governor's level, and at the one the lanes' detail has reached
    if (goalMoved || anyChanged) takenAt(goal, wanted);
    if (goalMoved) {
        seenGoal_ = goal;
        for (int i = 0; i < kSounds && !ladderMoved; ++i)   // (only a lane that has fewer: a pass over all of them costs a twentieth of a block)
            if (wanted.sound[i].voices != cap_[i]) changed[i] = anyChanged = true;
        fx_.setDegrade(wanted.actions[kSounds], wanted.actions);
    }
    if (goalMoved || slotsMoved_) {
        for (int i = 0; i < kSounds; ++i) fx_.shedLane(i, (uint8_t)(desc_[i].slotsMask[wanted.sound[i].slots] | offOf(i)), wanted.sound[i].slotsLite ? desc_[i].slotsLiteMask : 0);
        slotsMoved_ = 0;
    }
    const bool banksMoved = banksGen != banksSeen_;              // a card bank landed or went: a PRISM lane takes its Ref again
    // Most blocks nothing below would change: no sound's values, amp or held slot moved (anyChanged covers recompose's moved bits, and a
    // sound's engine, voices, LEVEL and DUCK are among its watched words), the ladder and its level stand, no bank came or went. Then
    // every sound's pass would rebind the same values and write the same gains, so it is skipped (W11). syncAll_ forces one whole pass.
    if (pj_->fx.comp[app::kFxDuckSource] != duckSource_) { duckSource_ = pj_->fx.comp[app::kFxDuckSource]; fx_.setDuckSource(duckSource_); syncAll_ = true; }   // the old source pumps too now, the new one never does
    if (!syncAll_ && !anyChanged && !ladderMoved && banksGen == banksSeen_) return;
    const bool all = syncAll_ || ladderMoved || banksMoved, first = syncAll_;
    syncAll_ = false;
    if (goal != level_ && (anyChanged || ladderMoved)) takenAt(level_, taken);
    const Taken& now = goal == level_ ? wanted : taken;
    for (int i = 0; i < kSounds; ++i) {
        if (!all && !changed[i]) continue;   // (a song turns two knobs a block: the other eight lanes are as they were)
        const core::UnitId kind = sound(i).engine;
        // a part that changed instrument lets go of what the old one was playing (its tails ring out)
        if (type_[i] != kind) {
            if (type_[i] == core::unit::Sampler) sampler_[i].stopAll();
            else if (type_[i] != kTypeUnset) for (int k = 0; k < kNotes; ++k) if (notes_[i][k].voice >= 0) endLaneNote(i, k);   // an engine row: its notes end; one still to start is the new one's
            if ((leaving_ >> i) & 1u) lanes_->leave(i, last_[i][0], last_[i][1]);
            type_[i] = kind;
            forgetNotes(1u << i);
        }
        const bool redo = changed[i] || ladderMoved;
        if (redo) {
            actions_[i] = now.actions[i];
            cap_[i] = wanted.sound[i].voices;
            shedColour_[i] = desc_[i].colourMask[now.sound[i].detail];   // the lane's detail rungs the governor has taken (COLOUR's, then an engine row's)
            shedEngine_[i] = desc_[i].engineMask[now.sound[i].detail];
        }
        if (kind == core::unit::Sampler) {   // its voices are the SamplerPool's; the lane's COLOUR is the host's (renderSamplers)
            if (res_.dirty(i) & Resolver::kColourWords) ++laneGen_[i];
            lanes_->bind(i, kind, nullptr, res_.colour(i), 1, laneGen_[i]);
            lanes_->shed(i, 0, shedColour_[i]);
            // a voice the governor took goes now, not at the lane's next hit: with no relief to see it takes one after another. Over 4 ms, so it
            // is gone before the next panic is judged (cost::GovernorConfig::panicHoldBlocks)
            if (cap_[i] < sound(i).voices) sampler_[i].trim(cap_[i], 0.004f);
        }
        else {   // an engine row (DRUM, METAL, FM, MODAL, STRING...): its lane plays it through the C3 host
            if (const engines::EngineDesc* row = audio::rowOf(kind)) {
                const bool patch = (res_.dirty(i) & ~Resolver::kColourWords) || (banksMoved && kind == core::unit::Prism);
                if (patch) ++laneGen_[i];
                lanes_->bind(i, row, res_.eff(i).params, res_.colour(i), cap_[i], laneGen_[i]);   // (the cap is what the governor left of VOICES)
                if (!patch) lanes_->recolour(i, res_.colour(i), res_.dirtyColour(i));   // COLOUR alone moved: no patch to make
            } else lanes_->bind(i, kind, nullptr, nullptr, 1, laneGen_[i]);   // an id this build lacks: silent
            if (redo) trimNotes(i, cap_[i]);   // fewer voices (the knob, the governor's voice rung): held notes go now, not at the next start
            lanes_->shed(i, shedEngine_[i], shedColour_[i]);   // the governor's detail rungs (CostBridge laneDetails: COLOUR's, then the row's own)
        }
        const bool locked = (colourLaid_[i] >> engines::colour::LEVEL) & 1;
        if (changed[i] || locked || first) partGoal_[i] = laneGain(i, locked ? res_.colour(i) : sound(i).colour);   // the sound's level (COLOUR LEVEL; a step's lock on it holds)
        if (locked) partGain_[i] = partGoal_[i];   // (its hit starts on it)
        if (landed_ && partGoal_[i] > partGain_[i] && sampler_[i].busy()) ringsOn(i);
        layDuck(i);   // (what plays, overlays on; the source never ducks itself)
        setStrip(i, res_.colour(i));
    }
    banksSeen_ = banksGen;
}

void Instrument::setStrip(int p, const int16_t* c) { fx_.setStrip(p, c + engines::colour::LOW, c[engines::colour::LOW_FREQ], c[engines::colour::HIGH_FREQ]); fx_.shapeStrip(p, c + engines::colour::LOW_CUT); }

// A song or a kit came in under a sample that rings, on a lane that is turned up further: the lane goes to its level at once, and the sample stays
// as loud as it was.
DBOY_COLD void Instrument::ringsOn(int p) {
    const float by = partGain_[p] / partGoal_[p];
    sampler_[p].turnOld(by);
    for (float& was : samplerGain_[p]) was = useFx_ ? was : was / fmaxf(by, 1e-6f);
    partGain_[p] = partGoal_[p];
}

// A turn of LEVEL or MAIN glides (kLevelMs), a block at a time. Taken at once: a lane that is silent, and a move of 6 dB or more on a lane with a
// hit in this block (a card's or a load's, whose downbeat must not start soft). Without a hit such a move glides too: a step in a held note clicks.
__attribute__((noinline)) void Instrument::glideLevels(int frames, float main) {
    const float k = 1.0f - expf(-(float)frames * 1000.0f / (kLevelMs * (float)sr_));
    const auto glide = [k](float& now, float to, bool heard, bool hit) {
        const bool near = fabsf(to - now) <= 1e-3f * to + 1e-5f, turned = now > 0.5f * to && now < 2.0f * to;
        now = near || !heard || (hit && !turned) ? to : now + k * (to - now);
    };
    for (int p = 0; p < kSounds; ++p) if (partGain_[p] != partGoal_[p]) glide(partGain_[p], partGoal_[p], (sounding_ >> p) & 1u, (struck_ >> p) & 1u);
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
    if (pj_->sounds[n.lane].out.patch) tellPatch(n.lane);   // (a song that came in with this very note)
    for (int s = 0; s < kMidiSent; ++s) {
        if (sent_[s].used) continue;
        const int note = noteOut(*pj_, n.lane, n.pitch, n.sampler);
        int vel = (int)(n.vel01 * 127.0f + 0.5f);
        vel = vel < 1 ? 1 : vel > 127 ? 127 : vel;
        // the same note again while it is still on (a drum retriggered, a chord on a shared channel's trigger note): end it first,
        // so the synth listening starts it again; only its last end goes out (sendOff)
        uint8_t m[6] = {(uint8_t)(0x80 | (ch - 1)), (uint8_t)note, 0, (uint8_t)(0x90 | (ch - 1)), (uint8_t)note, (uint8_t)vel};
        const bool again = soundingOut(ch, note, -1);
        if (thruOn_ && !again && notesOut() >= midi::kMaxNotesOut) return 0;   // (what THRU holds needs room for its ends too)
        if (!sendOwn(again ? m : m + 3, again ? 6 : 3, passed)) return 0;   // the socket is behind: dropped (the retrigger's end with it)
        sent_[s] = MidiSent{true, false, (uint8_t)ch, (uint8_t)note, passed};
        return s + 1;
    }
    return 0;
}

bool Instrument::soundingOut(int ch, int note, int except) const {
    for (int s = 0; s < kMidiSent; ++s)
        if (s != except && sent_[s].used && !sent_[s].flushed && sent_[s].ch == ch && sent_[s].note == note) return true;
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
    // STOP: every note still out ends now; the slots stay taken until the sequencer's ends for them come (MidiSent)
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
    // what plays it: a lane on that channel, or (a channel no lane uses) the synth part on screen
    MidiRoute r;
    int part, pitch;
    const snd::Pages* smp = nullptr;   // a lane's: what a sampler sound's hits are made from
    const bool onScreen = keysOnScreen(ch);
    if (onScreen && livePart_ >= 0 && livePart_ < kLanes && snd::sampler(*pj_, livePart_)) {   // (a sampler lane, as one alone on its channel is played)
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
        return;   // a note no lane on this channel is
    }
    if (part < 0 || part >= kSounds) return;
    tp_->heardNote = tp_->heardNote | (uint32_t)(r.lane >= 0 ? r.lane + 1 : part + 1) << 8;
    if (msFn_) tp_->hitAtMs[part] = msFn_();   // (its window and its key light, as for a hit of its own)
    if (outOnly(part)) { keyOut(part, ch, note, vel, pitch); return; }
    MidiHeld* const place = heldPlace(ch, note);
    if (!place) return;
    MidiHeld& m = *place;
    if (snd::sampler(*pj_, part)) {
        if (!smp) return;   // a sampler part is played through its lanes
        SampleHit hit;
        const SliceMap* sm = snd::smp(smp, PG_SLC, SLC_MODE) != SLICE_OFF ? findSlices(*pj_, snd::smp(smp, PG_SMP, 0)) : nullptr;
        // a sliced lane: the keys play the slices (the note the lane sits on is the first), not the sample at other pitches
        if (!makeHit(smp, nullptr, 0, sm ? 0 : pitch, (float)vel, *lib_, sr_, hit, pj_->key)) return;
        if (sm) {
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
        if (seq_) seq_->handHeard(part, vel);
        m = MidiHeld{true, (uint8_t)ch, (uint8_t)note, (uint8_t)part, false, sh, 0};
        if (!sm) keepKey(m, vel, pitch);   // (a slice is a lock on a step, not its note: not written)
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
    if (!queue(e)) { notes_[part][k].used = false; return; }
    movers_.struck(part, (uint8_t)vel);
    movers_.hit(part, (uint8_t)vel, 0);
    if (seq_) seq_->handHeard(part, vel);
    m = MidiHeld{true, (uint8_t)ch, (uint8_t)note, (uint8_t)part, true, k, notes_[part][k].gen};
    keepKey(m, vel, pitch);
}

// Where a key that goes down is remembered; null: thirty-two are held already
DBOY_COLD Instrument::MidiHeld* Instrument::heldPlace(int ch, int note) {
    for (MidiHeld& m : held_) if (m.used && m.sustained && m.ch == ch && m.note == note) releaseHeld(m);   // (the same key again under the pedal: the note starts over)
    for (MidiHeld& m : held_) if (!m.used) return &m;
    for (MidiHeld& m : held_) if (m.sustained) { releaseHeld(m); return &m; }   // (a pedal must not stop the keys)
    return nullptr;
}

// A key for a lane that another machine plays goes on to it, on that lane's channel. One that came back does not, nor one THRU has sent there already. It came in, so
// it goes out as THRU's do: the same key struck again is a new one, and proves no loop (midi/Echo.h)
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
    if (seq_) seq_->handHeard(lane, vel);
    keepKey(*m, vel, pitch);
}

// ... and so do that key's bend, wheel and pressure
DBOY_COLD void Instrument::ctlOnward(int lane, const midi::Event& e) {
    const int ch = channelOut(*pj_, lane);
    if (!ch || backIn_ || !(tp_->wires.sends() & app::wires::kNotes) || (tp_->wires.get(app::Wire::Thru) && ch == e.channel + 1)) return;
    const uint8_t m[3] = {(uint8_t)((midi::Echo::statusOf(e) & 0xF0) | (ch - 1)), e.data1, e.data2};   // count-ok: a MIDI message
    sendOwn(m, e.type == midi::Type::ChannelPressure ? 2 : 3, true);
}

int Instrument::patchOf(int lane) const {
    const app::LaneOut& o = pj_->sounds[lane].out;
    return o.plays == app::PLAYS_HERE ? 0 : o.patch;
}
DBOY_COLD bool Instrument::ownPatch(const midi::Event& e) const {   // the one its channel was told last, and a lane still has it
    if (patches_[e.channel] != e.data1 + 1) return false;
    for (int l = 0; l < kLanes; ++l) if (patchOf(l) == e.data1 + 1 && channelOut(*pj_, l) == e.channel + 1) return true;
    return false;
}

// PATCH: a lane's machine is told its patch when the song comes in and when the knob turns, and never again by itself: a synth that hears its program once more
// loads it afresh, and what was turned on it since is gone. A lane a block, or right before its note; the first of those that share a channel says it. While
// a hand turns PATCH or SENDS TO it waits (Transport::patchWaits): what the knob passes on its way is nobody's
DBOY_COLD void Instrument::tellPatch(int l) {
    if (tp_->patchWaits) return;
    const int patch = patchOf(l), ch = patch && tp_->wires.sends() & app::wires::kNotes ? channelOut(*pj_, l) : 0;
    if (!ch || patches_[ch - 1] == patch) return;
    for (int i = 0; i < l; ++i) if (patchOf(i) && channelOut(*pj_, i) == ch) return;
    const uint8_t m[] = {(uint8_t)(0xC0 | (ch - 1)), (uint8_t)(patch - 1)};
    if (sendOwn(m, sizeof(m))) patches_[ch - 1] = (uint8_t)patch;
}

// REC is on: the key is written on its lane's steps as a lane key is, and its length when it is let go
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
        if ((sustain_ >> (ch - 1)) & 1) { m.sustained = true; continue; }
        releaseHeld(m);
    }
}

DBOY_COLD void Instrument::releaseHeld(MidiHeld& m) {
    m.used = false;
    m.sustained = false;
    if (m.kept && seq_) seq_->midiKeyUp(m.part, m.pitch);
    if (m.sent) { sendOff(m.handle); return; }
    if (!m.engine) { sampler_[m.part].release(m.handle, 0); return; }
    Ev e;
    e.on = 0;
    e.part = m.part;
    e.note = (uint8_t)m.handle;
    e.gen = m.gen;
    if (!queue(e)) endLaneNote(m.part, m.handle, m.gen);
}

// ---- the clock: who leads, and what goes out (the settings: app/Wires.h; for players: docs/MIDI.md).
// Whoever starts first leads until STOP. A leader's START leads. PLAY joins a MIDI clock that runs, waits for the SYNC socket's first pulse where that one is
// followed, and else plays by itself. What leads doesn't change under a run, but for a socket the player tells Folly to ignore: then it goes on by itself.
// A MIDI clock has 24 ticks to a quarter note, so a step is 6. The SYNC sockets give RATE IN and RATE OUT pulses to a quarter note: under four, the steps a
// pulse has no edge for fall evenly after it. Neither swings: the clock sets the time. The tempo heard follows what comes in (Transport::extBpm), for
// the gates, the delay and the screen; the song keeps its own.
// Leading, Nemesis makes the clock it sends. Following, it passes on what it follows: its own count would drift from the master. PLAY and STOP
// on its own panel go on to the machine after it as well, and SYNC pulses go on as a clock, 24 ticks spread over each beat of them.
// What it sent itself and hears again (OUT cabled into IN: midi/Echo.h) neither leads nor goes on.
static constexpr uint32_t kPulseFrames = 220;   // 5 ms
static constexpr int kTicksABeat = 24;          // count-ok: MIDI's

bool Instrument::sendOwn(const uint8_t* b, int n, bool passed) {
    if (!midiOut_ || !midiOut_(b, n)) return false;
    echo_.sent(b, n, (uint32_t)clock_, passed);
    return true;
}

// A clock, START, CONTINUE or STOP, as SENDS lets it out. `passed`: a leader's own
uint32_t Instrument::stamp() const { return (uint32_t)((double)(uint32_t)(clock_ / 32) * (32.0 * 1000 * app::Arrivals::kFine / sr_)); }   // now, for app/Arrivals.h

void Instrument::sendByte(uint8_t b, bool passed) {
    if (b != 0xF8) lateStart_ = false;   // (a START or a STOP of the run's own)
    if (!(tp_->wires.sends() & (b == 0xF8 ? app::wires::kClock : app::wires::kStart))) return;
    if (b == 0xF8) tp_->ticksOut = app::Arrivals::more(tp_->ticksOut, stamp());
    if (!passed) sendOwn(&b, 1);
    else if (midiOut_) midiOut_(&b, 1);
}

// The SYNC socket's edge for tick `n` of the run, `frames` long (0: not known), at RATE OUT
void Instrument::pulseTick(uint32_t n, uint32_t frames) {
    const int rate = tp_->wires.rateOut();
    if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Never || (rate < kTicksABeat && n % (uint32_t)(kTicksABeat / rate))) return;
    const uint32_t half = frames * kTicksABeat / (uint32_t)rate / 2;   // (each is up for half its time at most, or the next has no edge)
    pulseWide_ = half && half < kPulseFrames ? half : kPulseFrames;
    pulsesDue_ += halfOut_ > 0 ? 2 : 1;   // (a second one that had no time to fall goes out as well)
    halfOut_ = rate > kTicksABeat ? (int32_t)(frames / 2) : 0;   // (two a tick)
}

// SENDS turned while Folly plays. Without its START the machine after this one is stopped, or it would run on past STOP; with it again, it starts on the next bar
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

// STOP while nothing plays: what a key or a pedal still holds ends, here and on the machine THRU goes to. (A cable pulled under a key never brings its end.)
DBOY_COLD void Instrument::letGo() {
    sustain_ = 0;
    for (MidiHeld& m : held_) if (m.used) releaseHeld(m);
    for (int ch = 0; ch < 16; ++ch)   // count-ok: MIDI's channels
        for (int k = 0; thruOn_ > 0 && k < 4; ++k)   // count-ok: thruKeys_' words
            for (uint32_t w = thruKeys_[ch][k]; w; w &= w - 1) passThru({midi::Type::NoteOff, (uint8_t)ch, (uint8_t)(32 * k + __builtin_ctz(w)), 0});   // (as many as are held, and no walk over every key)
    restThru();
}

// The pedals and bends THRU has passed on go back to rest: with THRU off, theirs would never come
DBOY_COLD void Instrument::restThru() {
    for (int ch = 0; ch < 16 && midiOut_; ++ch) {   // count-ok: MIDI's channels
        const uint8_t pedal[] = {(uint8_t)(0xB0 | ch), 64, 0}, bend[] = {(uint8_t)(0xE0 | ch), 0, 64};   // count-ok: MIDI's sustain pedal, a bend's middle
        const uint16_t bit = (uint16_t)(1u << ch);
        if (thruPedals_ & bit && sendOwn(pedal, 3)) thruPedals_ &= (uint16_t)~bit;   // (the socket is behind: the next STOP tries again)
        if (thruBends_ & bit && sendOwn(bend, 3)) thruBends_ &= (uint16_t)~bit;
    }
}

// A leader that Folly follows leads until STOP, or until it falls silent, whatever its knob says by then: a slip of CLOCK IN doesn't part it from the drummer
bool Instrument::ledStill(int source) const {
    if (!clockIn_ || rendering_ || source != source_ || !tp_->playing || runSeen_ != tp_->playGen) return false;
    return source == 1 ? clockRuns() : source == 2 && pulsePeriod_ && sincePulse_ < 3 * pulsePeriod_;
}

bool Instrument::hears(app::Wire w) const { return clockIn_ && !rendering_ && tp_->wires.get(w) != 0; }

// What PLAY would follow now: 0 nothing, 1 the MIDI clock, 2 the pulses
int Instrument::mayLead() const {
    if (hears(app::Wire::ClockIn) && clockRuns()) return 1;
    return hears(app::Wire::PulsesIn) ? 2 : 0;
}

void Instrument::addExtStep() {
    if (tp_->playing) tp_->extSteps = (uint16_t)(tp_->extSteps + 1);
}

void Instrument::setFollowed(int bpm) {
    bpm = bpm < 40 ? 40 : bpm > 240 ? 240 : bpm;   // (past the ends of the tempo knob the steps still follow; gates and delays go by the end)
    const int was = tp_->extBpm;
    if (bpm > was + 1 || bpm < was - 1 || bpm == 40 || bpm == 240) tp_->extBpm = (uint16_t)bpm;   // (a flicker of one is not a change of tempo)
}

// A run's first step, or one after STOP and PLAY here: the machine after this one starts with it.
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
    // the tempo over a whole beat, leaving out a gap: a master that stopped and came back says nothing about its speed
    const uint32_t gap = sinceTick_;
    sinceTick_ = 0;
    if (tp_->playing) pulseTick(tick_, tickSeen_ ? gap : 0);
    else if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always) pulseTick(idle_++, tickSeen_ ? gap : 0);
    if (beatTicks_ > 0 && gap > 3 * (beatFrames_ / beatTicks_ + (int)blockFrames_)) { beatFrames_ = 0; beatTicks_ = 0; }
    else if (tickSeen_) {
        beatFrames_ += gap;
        if (++beatTicks_ == 24) {
            setFollowed((int)(60.0 * sr_ / beatFrames_ + 0.5));
            beatFrames_ = 0;
            beatTicks_ = 0;
        }
    }
    tickSeen_ = true;
    if (!tp_->playing) return;   // (the master's place does not move while it is stopped)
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

// Another leads from here on, or nobody
DBOY_COLD void Instrument::leadBy(int source) {
    if (source == source_) return;
    if (source_ == 1) outTicks_ = tick_;
    source_ = source;
    clockReset();
    pulsesIn_ = (outTicks_ * (uint32_t)tp_->wires.rateIn() + kTicksABeat - 1) / kTicksABeat;   // (what is left of this pulse still goes out)
    sincePulse_ = 0x10000000u;   // (longer than any pulse: the first one is not a bounce, and gives no period)
    pulsePeriod_ = 0;
    tp_->extBpm = 0;   // (the last clock's tempo is not this one's)
}

// The SYNC socket at the head of a block
DBOY_COLD void Instrument::hearPulses() {
    const int rate = tp_->wires.rateIn(), steps = rate < cap::kStepsPerBeat ? cap::kStepsPerBeat / rate : 1;   // the steps a pulse gives
    const auto rest = [&] { for (; restIn_ > 0; --restIn_) addExtStep(); };
    if (rate != rateIn_) {   // RATE IN turned under a run: the clock out goes on from its last tick, and the tempo is measured afresh
        rateIn_ = rate;
        pulsesIn_ = (outTicks_ * (uint32_t)rate + kTicksABeat - 1) / kTicksABeat;
        pulseAt_ = beatFrames_ = beatTicks_ = 0;
    }
    sincePulse_ += (int)blockFrames_;
    const bool high = syncIn_();
    if (high && !syncHigh_ && sincePulse_ > (rate < kTicksABeat ? 256u : 64u)) {   // (a bounce is not a pulse. At 24 a beat and more they come from gates, which have none)
        // The SYNC socket has no START: pulses that come back after three or more left out are a leader that begins again, and so does the run here
        const bool silence = pulsePeriod_ && sincePulse_ > pulsePeriod_ * 7 / 2 && sincePulse_ > (uint32_t)(sr_ / 5);
        const bool lost = silence || sincePulse_ < pulsePeriod_ / 3;   // (or an edge that is no pulse)
        if (silence && tp_->playing && tp_->gstep >= 0) fromTheTop();
        if (!lost && sincePulse_ < 8 * sr_) {
            pulsePeriod_ = sincePulse_;
            beatFrames_ += sincePulse_;
            if (++beatTicks_ >= (uint32_t)(rate > 2 ? rate / 2 : 1)) {   // the tempo, over half a beat where that is more than a pulse
                setFollowed((int)(60.0 * sr_ * beatTicks_ / ((double)rate * beatFrames_) + 0.5));
                beatFrames_ = 0;
                beatTicks_ = 0;
            }
        } else beatFrames_ = beatTicks_ = 0;
        sincePulse_ = 0;
        if (rate == tp_->wires.rateOut() && tp_->wires.get(app::Wire::PulsesOut) != app::wires::Never && (tp_->playing || tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always)) {
            pulseWide_ = pulsePeriod_ && pulsePeriod_ / 2 < kPulseFrames ? pulsePeriod_ / 2 : kPulseFrames;
            pulsesDue_ = 1;
            halfOut_ = 0;
        }
        rest();   // (those that had no time to fall: this run stays on the grid)
        nextIn_ = 0;
        if (tp_->playing) {
            if (pulseAt_ == 0) { addExtStep(); restIn_ = steps - 1; }
            if (++pulseAt_ >= (uint32_t)(rate > cap::kStepsPerBeat ? rate / cap::kStepsPerBeat : 1)) pulseAt_ = 0;
            chainRun();
            ++pulsesIn_;
            if (pulsePeriod_ && restIn_) nextIn_ = (int32_t)(pulsePeriod_ / (uint32_t)steps);
        }
        if (lost) pulsePeriod_ = 0;   // (measured afresh from this one: by the old one, a tempo far from it would look like a new start at every pulse)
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
    const auto hearsIt = [this](int s) { return ledStill(s) || (s == 1 ? hears(app::Wire::ClockIn) : s == 2 && hears(app::Wire::PulsesIn)); };
    int source = 0;
    if (begins) source = mayLead();
    else if (on || wasPlaying_) source = hearsIt(source_) ? source_ : 0;
    else source = hearsIt(1) ? 1 : hearsIt(2) ? 2 : 0;   // stopped: whose clock goes on to the machine after this one
    const bool inside = on && !begins && source == 0 && was != 0, owed = tp_->extSteps != 0;   // (owed: a step that has come and is not played yet)
    const uint32_t had = tick_;
    leadBy(source);
    if (begins) {
        pulseAt_ = 0;
        nextIn_ = restIn_ = 0;
    }
    tp_->clockExt = (uint8_t)(on ? source : mayLead());
    tp_->mayBeLed = hears(app::Wire::ClockIn) || source == 2;
    if (inside && seq_) {   // it goes on by itself, and so does the clock it sends, from the tick after the last one passed on
        const int in = owed ? 6 : (int)((had + 5) % 6) + 1;   // how many of the step's six came
        seq_->clockInside(6 - in);
        if (!outOn_) wasPlaying_ = false;   // (it still waited: START goes with its first step)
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
    if (playing) { idle_ = 0; idleAt_ = 0.0f; }
    else if (tp_->wires.get(app::Wire::PulsesOut) == app::wires::Always && !(source == 1 && clockRuns()) && !(source == 2 && tp_->wires.rateIn() == tp_->wires.rateOut())) {
        const float tick = 60.0f * (float)sr_ / (float)(bpm() * kTicksABeat);   // pulses while it is stopped, at the tempo it would play
        if (idleAt_ <= 0.0f) { idleAt_ += tick; pulseTick(idle_++, (uint32_t)tick); }
        idleAt_ -= (float)blockFrames_;
    }
    if (source == 0) {   // what goes out: clock, start and stop at the MIDI socket, and pulses at the SYNC socket
        const bool again = playing && wasPlaying_ && outRun_ != tp_->playGen;   // (STOP and PLAY between two blocks)
        if (again) sendByte(0xFC);
        if (again || playing != wasPlaying_) {
            sendByte(playing ? 0xFA : 0xFC);
            outTicks_ = 0;
            outRun_ = tp_->playGen;
        }
        if (playing) {
            // each tick where the sequencer places it, so no change of tempo leaves the two apart. The first goes with START: the sequencer
            // begins the run in this block
            // (one a block at most, and the next one's place worked out a block later: a step line has enough to do)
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
        // STOP here stops the machine after this one. A song that ends while a MIDI leader plays on doesn't: that one is the leader's
        if (outOn_ && wasPlaying_ && !playing && (source == 2 || tp_->songEnds == endsHeard_)) {
            sendByte(0xFC);
            outOn_ = false;
        }
        // the ticks of a pulse, spread over it (before a second pulse has come: at the song's tempo)
        const uint32_t rate = (uint32_t)tp_->wires.rateIn();
        if (source == 2 && playing && outOn_ && outTicks_ * rate < pulsesIn_ * kTicksABeat) {
            const uint32_t period = pulsePeriod_ ? pulsePeriod_ : (uint32_t)(60.0f / (float)rate * (float)sr_ / (float)app::tempoHeard(*pj_, *tp_, pj_->grounds[tp_->pat].bpm));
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
    if (pulsesDue_ && pulseLeft_ <= 0 && !pulseUp_) {   // (each has an edge of its own: several at once, as when a leader's tempo is not known yet, go out short, one after another)
        --pulsesDue_;
        tp_->pulsesOut = app::Arrivals::more(tp_->pulsesOut, stamp());
        pulseLeft_ = (int32_t)(pulsesDue_ ? blockFrames_ : pulseWide_);
    }
    pulseUp_ = pulseLeft_ > 0;
    if (syncOut_) syncOut_(pulseUp_);
    if (pulseLeft_ > 0) pulseLeft_ -= (int)blockFrames_;
}

// A keyboard's note that sets the chord and not a lane's: true, the lanes don't get it. A note-off goes on to them as well: a key struck before
// HARMONY went down is still a lane's to let go.
DBOY_COLD bool Instrument::chordNote(const midi::Event& e) {
    volatile uint32_t& w = chordDown_[(e.data1 >> 5) & 3];   // count-ok: 128 notes in words
    const uint32_t bit = 1u << (e.data1 & 31);
    if (e.type != midi::Type::NoteOn || !e.data2) { w = w & ~bit; return false; }
    const int ch = tp_->wires.get(app::Wire::ChordsOn);
    if (!ctlOut_ || !(chordAll_ || (e.channel + 1 == ch && lanesOnChannel(*pj_, ch) == 0))) return false;
    if (ctlOut_->push(e)) w = w | bit;
    return true;
}

// The leader's STOP, its place in the song (sixteenths: our steps) and its CONTINUE. A song goes on where it stopped or where the leader says; with
// no song on, the Ground does.
DBOY_COLD void Instrument::leaderStops() {
    if (tp_->playing) {
        tp_->ranSong = tp_->songPlaying;
        tp_->startAt = -1;
        const int slot = tp_->playRow;
        if (tp_->songPlaying && tp_->gstep >= 0 && slot < pj_->rowLen) {   // (a Ground the hand cut in with is let go: the time round that waits for it starts)
            const int pass = pj_->row[slot].times - tp_->repLeft;
            tp_->startAt = (int32_t)app::rowSongPlace(*pj_, app::RowCursor{(uint8_t)slot, (uint8_t)(pass < 0 ? 0 : pass)}, tp_->songAside ? 0 : tp_->pstep);
        }
    }
    tp_->playing = 0;
    tp_->songPlaying = 0;
    tp_->nextPat = -1;
    tp_->extSteps = 0;
}

DBOY_COLD void Instrument::fromTheTop() {   // the leader begins: a new run, from its first step
    clockReset();
    tp_->pstep = 0;
    tp_->gstep = -1;
    tp_->startAt = -1;
    tp_->playGen = tp_->playGen + 1;   // (what waits for a bar line comes with that step: Sequencer::rowBegins)
    runSeen_ = tp_->playGen;
}

DBOY_COLD void Instrument::locate(uint32_t step) {
    tick_ = step * 6;
    tp_->extSteps = 0;
    tp_->startAt = (int32_t)step;
    tp_->gstep = (int32_t)step - 1;
    tp_->pstep = (uint16_t)(step % ((uint32_t)pj_->grounds[tp_->pat].bars * cap::kStepsPerBar));   // (a song finds its own: Sequencer::rowGoTo)
    if (!tp_->playing) return;
    tp_->playGen = tp_->playGen + 1;   // (a leader that jumps while it plays: a new run, from there)
    runSeen_ = tp_->playGen;
    if (tp_->songPlaying && songOver()) {
        leaderStops();
        tp_->startAt = (int32_t)step;
    }
}

DBOY_COLD bool Instrument::songOver() const {   // the place the leader gave is past the end of a song that stops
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

// The MIDI socket's clock, START, STOP and place are Folly's to follow: always while it is stopped, and while it plays if that one leads
DBOY_COLD bool Instrument::follows() {
    if (!(hears(app::Wire::ClockIn) || ledStill(1)) || (tp_->playing && source_ != 1)) return false;
    leadBy(1);
    return true;
}

// A keyboard on channel `ch` plays the lane on screen. Pads on the drums' channel play their lanes either way
bool Instrument::keysOnScreen(int ch) const { return tp_->wires.get(app::Wire::KeysPlay) == 0 && (ch != app::kDrumChannel || lanesOnChannel(*pj_, ch) == 0); }

// THRU: notes and controls as they came. Not a clock: Folly sends its own, or the one it follows. A note goes on only with room for its end (midi/MidiOutRing.h),
// and THRU switched off under held keys still ends them
DBOY_COLD void Instrument::passThru(const midi::Event& e) {
    const bool start = e.type == midi::Type::NoteOn && e.data2, end = e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2);
    uint32_t& word = thruKeys_[e.channel][e.data1 >> 5];   // count-ok: a bit a key, 32 to a word
    const uint32_t bit = 1u << (e.data1 & 31);             // count-ok: the same
    if (end ? !(word & bit) : !tp_->wires.get(app::Wire::Thru)) return;   // (an end goes on if its start did, whatever THRU is now)
    if (start && !(word & bit) && notesOut() >= midi::kMaxNotesOut) return;
    const uint8_t m[3] = {midi::Echo::statusOf(e), e.data1, e.data2};   // count-ok: a MIDI message
    const int n = e.type == midi::Type::ProgramChange || e.type == midi::Type::ChannelPressure ? 2 : 3;
    if (end ? !midiOut_ || !midiOut_(m, n) : !sendOwn(m, n, true)) return;   // (an end that comes back finds its start ended: nothing has to know it again)
    if (start && !(word & bit)) ++thruOn_;
    if (end) --thruOn_;
    if (start || end) word ^= (word & bit) ? (end ? bit : 0) : bit;
    const uint16_t channel = (uint16_t)(1u << e.channel);
    if (e.type == midi::Type::ControlChange && e.data1 == 64) thruPedals_ = (uint16_t)(e.data2 ? thruPedals_ | channel : thruPedals_ & ~channel);   // count-ok: MIDI's sustain pedal
    if (e.type == midi::Type::PitchBend) thruBends_ = (uint16_t)(e.data1 || e.data2 != 64 ? thruBends_ | channel : thruBends_ & ~channel);           // count-ok: a bend's middle
    if (e.type == midi::Type::ControlChange && (e.data1 == 120 || e.data1 == 123))   // count-ok: MIDI's: that ended every note of the channel
        for (uint32_t& w : thruKeys_[e.channel]) { thruOn_ -= __builtin_popcount(w); w = 0; }
}

DBOY_COLD void Instrument::takeMidi() {
    if (!midiIn_) return;
    if (hush_ != tp_->hush) { hush_ = tp_->hush; letGo(); }
    const bool thru = tp_->wires.get(app::Wire::Thru);
    if (thruWas_ && !thru) restThru();
    thruWas_ = thru;
    midi::Event e;
    while (midiIn_->pop(e)) {
        if (rendering_) {   // (a note's end dropped here would hold its chord for good, and the note on the machine THRU goes to)
            for (volatile uint32_t& w : chordDown_) w = 0;
            if (e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2)) passThru(e);
            continue;
        }
        // (counted before the echo is looked for: leading, Folly's own ticks and another machine's are the same byte)
        if (e.type == midi::Type::Clock && !echo_.looped()) tp_->ticksIn = app::Arrivals::more(tp_->ticksIn, stamp());
        // OUT cabled into IN: what comes back never leads and never goes out again, and once that is sure it isn't heard twice either: on LANE ON SCREEN the
        // whole song would play that one lane. Only a start can be held back. An end always counts, as a key's (its start may have come back before it
        // was sure). A leader that is followed is another machine whatever it says
        const bool end = e.type == midi::Type::NoteOff || (e.type == midi::Type::NoteOn && !e.data2), back = echo_.came(e, (uint32_t)clock_);
        backIn_ = back && (echo_.looped() || !echo_.own());
        if (back && !end && (echo_.looped() || e.type == midi::Type::ProgramChange || (e.type >= midi::Type::Clock && !(tp_->playing && source_ == 1)))) continue;
        if (e.type == midi::Type::ProgramChange && ownPatch(e)) continue;   // (a lane's PATCH, back by a way too slow for the echo to know it: no song change)
        if ((!back || end) && e.type < midi::Type::Clock) passThru(e);
        if (midi::ControlMap::is(e)) {   // a switcher's or controller's message (midi/ControlMap.h): the main loop acts on it
            if (ctlOut_) ctlOut_->push(e);
            continue;
        }
        if (e.type <= midi::Type::NoteOn && chordNote(e)) continue;
        const int ch = e.channel + 1;
        // the synth parts the message is for: those of the lanes on its channel, or the part on screen
        auto forParts = [&](auto fn) {
            const auto each = [&](int p) { if (p >= 0 && p < kLanes && outOnly(p)) ctlOnward(p, e); else fn(p); };
            bool any = false;
            for (int i = 0; i < kLanes && !keysOnScreen(ch); ++i)
                if (snd::midiCh(*pj_, i) == ch) { each(snd::ofLane(*pj_, tp_->pat, i)); any = true; }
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
                forParts([&](int p) { if (p >= 0 && p < kSounds) ctlBend(p, bend); });
                break;
            }
            case midi::Type::ChannelPressure:
                forParts([&](int p) { if (p >= 0 && p < kSounds) ctlPressure(p, e.data1 / 127.0f); });
                break;
            case midi::Type::ControlChange:
                if (e.data1 == 1) forParts([&](int p) { if (p >= 0 && p < kSounds) ctlWheel(p, e.data2 / 127.0f); });
                else if (e.data1 == 64) {   // the sustain pedal: keys let go while it is down ring on until it comes up
                    const uint16_t bit = (uint16_t)(1u << e.channel);
                    if (e.data2 >= 64) sustain_ |= bit;
                    else {
                        sustain_ &= (uint16_t)~bit;
                        for (MidiHeld& m : held_) if (m.used && m.sustained && m.ch == ch) releaseHeld(m);
                    }
                }
                else if (e.data1 == 121) {   // reset all controllers
                    forParts([&](int p) {
                        if (p < 0 || p >= kSounds) return;
                        ctlBend(p, 0.0f);
                        ctlWheel(p, 0.0f);
                        ctlPressure(p, 0.0f);
                    });
                    sustain_ &= (uint16_t)~(1u << e.channel);
                    for (MidiHeld& m : held_) if (m.used && m.sustained && m.ch == ch) releaseHeld(m);
                }
                else if (e.data1 == 120 || e.data1 == 123) {   // all sound / all notes off: the notes this channel started
                    sustain_ &= (uint16_t)~(1u << e.channel);
                    for (MidiHeld& m : held_) if (m.used && m.ch == ch) releaseHeld(m);
                }
                break;
            case midi::Type::Clock:
                if (follows()) clockTick();
                else sinceTick_ = 0;
                break;
            case midi::Type::Start:
                if (!follows()) { if (clockIn_ && (!tp_->playing || (source_ != 1 && tp_->wires.get(app::Wire::ClockIn)))) tp_->startsIgnored = (uint8_t)(tp_->startsIgnored + 1); break; }
                sendByte(0xFA, true);
                outOn_ = true;
                if (!tp_->playing) {   // (else as it was: PLAY waited for this, or it starts over)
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
                const uint8_t on[3] = {0xF2, e.data1, e.data2};   // count-ok: a MIDI message
                if (midiOut_ && tp_->wires.sends() & app::wires::kStart) midiOut_(on, 3);
                locate((uint32_t)e.data1 | (uint32_t)e.data2 << 7);
                outRun_ = tp_->playGen;   // (the machine after this one goes on: no STOP and START,
                if (!tp_->playing) wasPlaying_ = false;   // nor a STOP where the song here has ended)
                break;
            }
            default: break;
        }
    }
}

void Instrument::clearFx() {
    fxHoldReq_ = 1;
    // the audio interrupt acknowledges at its next block (< 1 ms); with nothing rendering (a host test) the wait is just a short spin
    for (uint32_t spin = 0; !fxHoldAck_ && spin < 4000000u; ++spin) __atomic_signal_fence(__ATOMIC_SEQ_CST);
    for (int l = 0; l < kSounds; ++l) setLaneFx(l, pj_->sounds[l].slots);   // a loaded song's, before the lines are emptied: or the last song's take them back and its own wait (#1284)
    fx_.clear();
    limit_.reset();
    fxHoldReq_ = 0;
}

void Instrument::stampBlock() {
    const uint32_t c = blockStartFn_ ? blockStartFn_() : cyclesFn_ ? cyclesFn_() : 0;
    bc_.seq = bc_.seq + 1;   // odd: a reader that sees it, or sees it change, reads again
    bc_.period = bc_.n ? c - bc_.cycle : 0;
    bc_.cycle = c;
    bc_.frames = blockFrames_;
    bc_.n = bc_.n + 1;
    bc_.seq = bc_.seq + 1;
}

uint32_t Instrument::blockAt(uint32_t cycles, uint16_t* frame) const {
    uint32_t s, n, start, period, frames;
    do {   // (the audio interrupt may stamp the next block while this reads: read until a whole stamp is seen)
        s = bc_.seq;
        n = bc_.n;
        start = bc_.cycle;
        period = bc_.period;
        frames = bc_.frames;
    } while ((s & 1u) || s != bc_.seq);
    *frame = 0;
    if (!period || !cyclesFn_) return n;
    // whole blocks of `period` cycles either side of the last start (the counter wraps: differences in unsigned maths)
    uint32_t k, into;
    const uint32_t after = cycles - start;
    if (after < 0x80000000u) {   // at or after the last start (a stamp this late is the block still running, or a later one)
        k = n + after / period;
        into = after % period;
    } else {                     // before it: the queue drained a block or more after the input
        const uint32_t before = start - cycles, back = (before + period - 1) / period;
        k = n > back ? n - back : 1;
        into = back * period - before;
    }
    *frame = (uint16_t)((uint64_t)into * frames / period);
    return k;
}

// The rungs a panic takes: as many as bring a block at `load` back under the peak a descent must fit, by what each saves of what sounds next (a rung
// is priced with every voice of its lane held; a detail rung thins only the notes still to start), and no more voices than land before the next panic.
DBOY_COLD int Instrument::rungsFor(float load) const {
    int heard[kSounds], cap[kSounds], coming[kSounds] = {}, rungs = 0, voices = 0;
    for (int i = 0; i < nev_; ++i) coming[ev_[i].part] += ev_[i].on;
    for (int p = 0; p < kSounds; ++p) { heard[p] = active_[p] + coming[p]; cap[p] = cap_[p]; }
    const int from = governor_.level();
    for (float over = load - governor_.config().peakExit; over > 0.0f && from + rungs < ladder_.count; ++rungs) {
        const cost::Step& s = ladder_.steps[from + rungs];
        float saved = s.saved();
        if (s.part < kSounds && s.action == cost::Action::StealVoice) {
            if (--cap[s.part] >= heard[s.part]) continue;   // (no voice to end)
            if (++voices > governor_.config().panicHoldBlocks) break;
        } else if (s.part < kSounds && s.action == cost::Action::Detail && coming[s.part] < desc_[s.part].voices)
            saved *= (float)coming[s.part] / (float)desc_[s.part].voices;
        over -= saved * onceLoad_;
    }
    return rungs;
}

// The level this block plays at, on the way up to the governor's: one lane's detail a block, because a changed lane is worked out again (up to a
// tenth of a block). It thins only notes still to start, so while the block has no room for that work it waits, kLaneWait blocks at most.
DBOY_COLD int Instrument::nextLevel(int goal, float load) {
    if (goal <= level_) { laneWait_ = 0; return goal; }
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
    // the governor judges the block that just finished: quick to give things up, slow to take them back
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
    const int was = level_;
#endif
    if (autoDegrade_ && loadFn_) {
        // what descending would give back, as a share of a block, so the governor only descends if the recent peak has room
        const int at = governor_.level();
        const float giveBack = at > 0 && at <= ladder_.count ? ladder_.steps[at - 1].saved() * onceLoad_ : 0.0f;
        float load = loadFn_();
        const float steady = steadyFn_ ? steadyFn_() : 0.0f;
        // the tail rung, the ladder's first (W13 B): a block over the line ends falling voices under -40 dB after their lane's gain, the
        // quietest first and through the steal fade, only as many as the overshoot needs; what it gave back is off the load the ladder judges
        const float line = governor_.config().enter;
        if (load > line) load -= voicePool_.endQuiet(kTailRung, (load - line) / onceLoad_) * onceLoad_;
        // where the load is going: what sounds now, with the notes still waiting for room, on the dearest step line of late. A block is late from
        // about 93% (K9), so what a line needs is given up before the line comes, not after it was late
        const float ahead = cyclesFn_ ? load + (stepUnits_ - startsCost_ + waitUnits_) * onceLoad_ : 0.0f;
        const float most = ahead > load ? ahead : load;
        level_ = nextLevel(governor_.update(load, ladder_.count, giveBack, most >= governor_.config().panic ? rungsFor(most) : 0, ahead, steady), load);
        const bool tight = level_ > 0 || load > line;
        float tails = (kTailPeak - governor_.recentPeak()) / onceLoad_;
        if (const float kept = (kTailPeak - steady) / (kUnitLoad * AheadLoad::kKept); steadyFn_ && kept < tails) tails = kept;
        lanes_->setTailRoom(tight ? 0.0f : tails);
        startRoom_ = ((kStartLine - load) / onceLoad_ + startsCost_) * kStartTrust;   // (that block's own starts are not in this one)
        if (tight) lanes_->trimOne();   // a cap taken from a lane counts at once, not when its tails have rung out (syncParts gives the caps after this: the next block's)
    }
    else if (!autoDegrade_) { governor_.reset(); level_ = 0; lanes_->setTailRoom(0.0f); startRoom_ = kNoLimit; }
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

// The lanes' own effects as the song has them (a sound on trial in SOUNDS: through them, and the amp it brings). Only those findMoved()
// found, and every lane when sounds have just landed. An effect that stays in its record keeps its echoes over a song change; a new one starts on a clean line
// at once while the pool has any, else as soon as an old one is emptied.
void Instrument::laySlots() {
    if (fxHoldReq_) return;   // (clearFx, in the main loop, has them)
    uint32_t off = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0].laneFxOff;
    if (tp_->songKit.on) off &= ~app::v10::marksLost(tp_->songKit.lanes);   // (the song's kit has another effect there: the mark rests, as that one's locks do)
    for (uint32_t m = insertOffOn_ & ((1u << kSounds) - 1); m; m &= m - 1) {   // MIDI's switch for a lane's AMP, wherever the lane has it
        const int l = __builtin_ctz(m);
        for (int k = 0; k < cap::kLaneFx; ++k) if (sound(l).slots.rec[k].effect == core::unit::LaneAmp) off |= app::v10::laneFxBit(l, k);
    }
    if (off != slotsOff_) {   // another Ground, or SHIFT + the three bars
        for (int l = 0; l < kSounds; ++l) if (((off ^ slotsOff_) >> (l * cap::kLaneFx)) & ((1u << cap::kLaneFx) - 1)) slotsMoved_ |= 1u << l;
        slotsOff_ = off;
    }
    const uint32_t due = binding_ > 0 ? (1u << kSounds) - 1 : slotsDue_ | res_.takeSlotsTouched();
    slotsDue_ = 0;
    for (uint32_t m = due; m; m &= m - 1) {
        const int l = __builtin_ctz(m);
        fx::lane::Settings s = sound(l).slots;
        const uint8_t opened = app::opensSlots(sound(l).movers);
        if (opened != slotOpened_[l]) { slotOpened_[l] = opened; slotsMoved_ |= 1u << l; }   // (its effect counts from here on)
        res_.laySlots(l, s);   // (what a step holds)
        setLaneFx(l, s);
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------
// notes

// How far a sampler hit's start drifts at full DRIFT: little enough that a drum keeps its attack, enough that no two hits are the same cut.
static constexpr float kDriftStartSecs = 0.0015f;

void Instrument::driftHit(int part, SampleHit& h, core::Tick t) {
    // how much: the lane's own DRIFT knob (GRIT's, which also has the pitch wander inside a note), and COLOUR's where something moved it
    float amount = h.drift + lanes_->driftAmount(part);
    if (!(amount > 0.0f)) return;
    if (amount > 1.0f) amount = 1.0f;
    engines::colour::Drift d;
    uint32_t rStart = 0;
    lanes_->drift(part, t, amount, d, rStart);
    h.level *= d.gain;
    h.step *= (double)lean::fastExp2((float)d.cents * (1.0f / 1200.0f));
    const float tone = lean::fastExp2(d.oct);   // (the sampler's own filter: the lane's COLOUR may have none running)
    h.cutoff = h.cutoff * tone > 18000.0f ? 18000.0f : h.cutoff * tone;
    h.peak = h.peak * tone > 18000.0f ? 18000.0f : h.peak * tone;
    if (h.peak < h.cutoff) h.peak = h.cutoff;
    // the start: later only, by a share of the region at most, and never on a loop (its points were fitted) or a hit that plays backwards
    if (h.mode == 2 || h.reverse || h.cutLane) return;   // a slice meets the one before it: its start stays
    const double room = (h.end - h.start) * 0.125;
    double by = (double)(amount * kDriftStartSecs * ((float)(rStart >> 8) * (1.0f / 16777216.0f))) * sr_ * h.step;
    if (by > room) by = room;
    if (by > 0.0) h.start += by;
}

// A loop at rest plays as its knobs say, with a hard join if XFADE is OFF. While they move, or something but the player's own project holds them,
// nobody has listened to the join, so it gets a short one (joinLoop); so does every hit until a second after the last change.
__attribute__((noinline)) void Instrument::loopHit(int lane, const snd::Pages* smp, SampleHit& h) {
    if (h.mode != 2) return;
    LoopSeen& was = loopSeen_[lane];
    const int16_t now[] = {snd::smp(smp, PG_SMP, 0), snd::smp(smp, PG_SMP, 1), snd::smp(smp, PG_SMP, 2), snd::smp(smp, PG_LOOP, LP_XFADE), snd::smp(smp, PG_LOOP, LP_SFINE), snd::smp(smp, PG_LOOP, LP_EFINE), snd::smp(smp, PG_LOOP, LP_IN)};
    static_assert(sizeof now == sizeof was.knob, "one of each");
    if (memcmp(was.knob, now, sizeof now)) {
        if (was.any && was.knob[0] == now[0]) was.moved = clock_ + (uint64_t)(uint32_t)sr_;   // (another sample is another loop, not a turn)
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

// Three notes for a sound on trial, on a lane with none. (As moveMix)
__attribute__((noinline)) void Instrument::previewNotes(int frames) {
    const uint64_t end = clock_ + (uint64_t)frames;
    bool live = false;
    for (PreviewNote& pn : preview_) {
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
                if (queue(e)) { pn.slot = (int8_t)k; pn.gen = e.gen; pn.state = 1; }
                else { notes_[previewPart_][k].used = false; pn.state = 2; }
            } else {
                pn.state = 2;   // no slot: this note is skipped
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
__attribute__((noinline)) void Instrument::keepTrial() {   // (as moveMix)
    trialStep_ = kTrialKept;
    if (trialOn_ >= 0) leaving_ |= 1u << trialOn_;
    if (trialNext_ >= 0) leaving_ |= 1u << trialNext_;
}
__attribute__((noinline)) void Instrument::meterStarts() {   // (as moveMix)
    meterAsked_ = false;
    meterLeft_ = (int)(kMeterRest * sr_);
}
__attribute__((noinline)) void Instrument::moveMix(uint8_t rests) {   // (out of render(), which lies in ITCM)
    fx_.moveMix(res_.fx(), rests, mixMoved_);
    mixDue_ = false;
}
void Instrument::layDuck(int p) {   // what the pump takes of a lane: its knob, a lock's, and its movers' on top. The lane that pushes has none
    fx_.setDuckAmount(p, p == duckSource_ ? 0.0f : lean::fclamp((float)res_.colour(p)[engines::colour::DUCK] * 0.001f + duckMoved_[p], 0.0f, 1.0f));
}
void Instrument::moverHit(int p, const NoteStart& ns) {   // VEL, VALUE, PER HIT and EACH NOTE go by the lane's latest hit
    movers_.hit(p, vel127(ns.vel01), ns.value);
}

// The source starts. Which sound it is, is asked here and not where one can change (a pick, a kit, a card, a song, SOURCE): a line that changes it starts it too.
void Instrument::duckStart(int offset) {
    const app::Sound& s = sound(duckSource_);
    const uint32_t sample = s.engine == core::unit::Sampler ? (uint16_t)s.params[0] : 0u;   // (one picked by hand has no preset's number)
    uint32_t now = (uint32_t)(duckSource_ + 1);
    for (const uint32_t v : {(uint32_t)s.engine, (uint32_t)(uint16_t)s.preset, (uint32_t)(uint16_t)s.trim, sample, (uint32_t)loudSong_}) now = (now ^ v) * 16777619u;
    if (now != duckSound_) { duckSound_ = now; fx_.duckSourceIsNew(); }
    fx_.duckHit(offset);
}

int32_t Instrument::noteOn(const NoteStart& ns, int offset) {
    app::Lock locks[app::kLocksPerStep];   // (the start names its locks by handle: let go of them first, whatever happens to the note)
    const int nLocks = reserved_.take(ns.ahead, locks);
    const int p = ns.part;
    if (p >= kSounds) return -1;
    movers_.struck(p, vel127(ns.vel01));   // (as DUCK's: also one a stem leaves out)
    if (p == duckSource_) duckStart(offset);   // DUCK: the source's starts, not its audio (a start that then finds no voice still pumps, and so does one a stem leaves out)
    const bool kept = onlyLane_ >= 0 && ns.lane != onlyLane_;
    if (kept && !(p == duckSource_ && fx_.unheard())) return -1;   // (a stem: the source still plays where the pump listens to it, and the section keeps it out)
    if (!kept) fx_.noteHit(offset);
    // the lane's MIDI channel hears it too: the sent note's slot rides in the handle, so the end goes out where the start did
    const int sent = rendering_ ? 0 : sendOn(ns);
    const int32_t sentBits = (int32_t)sent << kSentShift;
    if (outOnly(ns.lane)) return sent ? (sentBits | kNoInternal) : -1;   // (another machine plays it. It still pumps, as one a stem leaves out)
    // a chord step on a sound that is a chord already: its root alone (the MIDI channel above has the whole chord)
    int pitch = ns.pitch;
    if (ns.toRoot && ns.toRoot != NoteStart::kChordRoot && rootOnly(sound(p), *lib_, locks, p == trialOn_ && otherEngine(p) ? 0 : nLocks) != RootOnly::No) {
        if (ns.toRoot == NoteStart::kChordOther) return sent ? (sentBits | kNoInternal) : -1;
        pitch += ns.toRoot;
    }
    // the part changed type between the step being read and now (a strum, an arp): its pitch means something else, so it does not sound
    if (snd::sampler(*pj_, p) != (ns.sampler != 0)) return sent ? (sentBits | kNoInternal) : -1;
    if (snd::sampler(*pj_, p)) {
        const snd::Pages* ln = snd::samplerPages(*pj_, ns.pattern, ns.lane);
        SampleHit hit;
        int32_t h = -1;
        bool played = makeHit(ln, locks, nLocks, pitch, ns.vel01 * 127.0f, *lib_, sr_, hit, pj_->key);
        if (played && ns.slice >= 0) {   // (the table may have changed since the note was queued: then nothing, not the whole sample)
            const SliceMap* sm = findSlices(*pj_, (int)(hit.smp - lib_->items));
            played = sm && applySlice(hit, ln, *sm, ns.slice, ns.sliceRev, bpm(), ns.lane, ns.sliceAt);
            tp_->hitSlice[ns.lane] = (uint8_t)(ns.slice | (hit.reverse ? 0x80 : 0));
        } else if (played) {
            loopHit(ns.lane, ln, hit);
        }
        if (played) {
            recolour();   // (a DRIFT locked on this step is in the patch before the dice are read)
            driftHit(p, hit, ns.hand ? tp_->handAtMs[ns.lane] : ns.tick);
            h = sampler_[p].start(hit, cap_[p], offset);
        }
        if (h >= 0) tellHit(p, hit, (uint32_t)ns.tick, 0);
        if (h >= 0) { recolour(); lanes_->hit(p, ns.vel01); moverHit(p, ns); movers_.begin(p, *sampler_[p].noteMove(h)); struck_ |= 1u << p; starts_ |= 1u << p; }   // COLOUR's filter envelope follows the lane's latest hit (with the step's own ENV lock, which came just before it)
        if (h < 0) return sent ? (sentBits | kNoInternal) : -1;
        return (h & ((1 << kSentShift) - 1)) | sentBits;
    }
    if (p == previewPart_ && preview_[0].state == 0) endPreview();   // the lane plays: its own notes show the sound on trial
    const int k = nev_ < kChordNotes - 1 ? allocNote(p, pitch, false) : -1;   // (room is kept for an end)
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
    if (!(handle & kLaneTag)) { sampler_[part].release(handle, offset); return; }   // by the handle, not the part's type now
    const int k = handle & 31, gen = (handle >> 5) & 0x3FF;
    if (k >= kNotes || !notes_[part][k].used || notes_[part][k].gen != gen) return;
    Ev e;
    e.on = 0;
    e.part = (uint8_t)part;
    e.note = (uint8_t)k;
    e.gen = (uint16_t)gen;
    e.offset = (int16_t)(offset + (maySlide(part) ? kTouch : 0));
    if (!queue(e)) endLaneNote(part, k, gen);   // no room to wait for its sample: end it now rather than never
}

static bool sameLocks(const app::Lock* a, const app::Lock* b, int n) {
    for (int i = 0; i < n; ++i) if (a[i].key != b[i].key || a[i].value != b[i].value) return false;
    return true;
}

uint8_t Instrument::reserveAhead(int lane, const app::Lock* locks, int n) { return reserved_.reserve(lane, locks, n); }
void Instrument::releaseAhead(uint8_t handle) { reserved_.release(handle); }
int Instrument::aheadHeld() const { return reserved_.held(); }

bool Instrument::aheadFits(int p, const app::Lock* locks, int n) const {
    const Ahead& a = aheadOf_[p];
    return a.state == 2 && a.n == n && a.gen == res_.generation(p) && a.engine == lanes_->engine(p) && sameLocks(a.locks, locks, n);
}

void Instrument::prebuild() {
    if (!seq_ || !lanes_) return;
    for (int p = 0; p < kSounds; ++p) {
        app::Lock locks[app::kLocksPerStep];
        const int n = p == trialOn_ && otherEngine(p) ? 0 : seq_->locksAhead(p, locks);
        if (n <= 0) continue;
        Ahead& a = aheadOf_[p];
        std::atomic_signal_fence(std::memory_order_seq_cst);   // (read the generation the interrupt moves now, not a value from before)
        const uint32_t gen = res_.generation(p);
        if (a.state == 2 && a.n == n && a.gen == gen && a.engine == lanes_->engine(p) && sameLocks(a.locks, locks, n)) continue;   // already built
        a.state = 1;   // the interrupt leaves it alone from here
        std::atomic_signal_fence(std::memory_order_seq_cst);
        res_.resolve(p, locks, n, aheadTable_);
        a.engine = lanes_->compileSpare(p, aheadTable_.params);
        a.n = (uint8_t)n;
        for (int i = 0; i < n; ++i) a.locks[i] = locks[i];
        a.gen = gen;
        std::atomic_signal_fence(std::memory_order_seq_cst);
        a.state = a.engine && res_.generation(p) == gen ? 2 : 0;   // the sound moved while it was read: what was built may be half old, half new
    }
}

// Under load: a chord wider than the voices the governor left its part loses notes before they start (each would pay its note-on only to be ended
// by the next); chordKept says which. A key played live and a preview always start.
void Instrument::dropSurplusStarts() {
    for (int p = 0; p < kSounds; ++p) {
        if (cap_[p] >= sound(p).voices) continue;
        uint8_t midi[kChordNotes];   // (as many as a block can queue)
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
        for (int i = 0; i < n; ++i) if (!((kept >> i) & 1)) notes[i]->used = false;
    }
}

// No more than `most` of a lane's notes held (its voices, or what the governor left it): the oldest go first, their releases still sound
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

// By the lane's value, or by a lock on a step to come: that one is not laid yet when the note before it ends.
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
    const uint32_t least = n.live ? (uint32_t)(0.03f * (float)sr_) : 1;   // a chord under a hand comes within 30 ms, a step's at one tick
    for (Note& o : notes_[p]) {
        if (!o.used || o.voice < 0 || o.live != n.live || n.at - o.at < least) continue;
        if (o.midi == n.midi) { endLaneNote(p, (int)(&o - notes_[p])); return false; }   // its own pitch again, as each hit of a ratchet: struck
        const int nearer = from ? abs(from->midi - n.midi) - abs(o.midi - n.midi) : 1;
        if (nearer > 0 || (!nearer && o.order < from->order)) from = &o;   // of a chord's, the nearest: each goes the shortest way (two as near: the one struck first, as the page draws it)
    }
    if (!from || !lanes_->slide(p, (int32_t)(uint32_t)from->group, n.midi - from->midi, (float)ms * 0.001f)) return false;
    n.voice = 0;
    n.group = from->group;
    from->used = false;   // (its own end comes later and finds nothing)
    from->voice = -1;
    return true;
}

// The lane's effects that play along hear which notes it plays (fx::lane::Place): those struck within `within` of each other are a chord. A strum's share a tick
void Instrument::tellNote(int p, int midi, uint32_t at, uint32_t within) {
    const int role = sound(p).role;
    fx_.sound(p, role && followOf(p, role) == Follow::Free ? 0 : midi, at - soundAt_[p] <= within);
    soundAt_[p] = at;
}

void Instrument::tellHit(int p, const SampleHit& hit, uint32_t at, uint32_t within) {   // a sample's note, played as fast as the hit plays it
    if (!hearsNotes()) return;
    const SampleItem& it = *hit.smp;
    const int note = it.root ? it.root : followOf(p, sound(p).role) != Follow::Free ? fx::lane::kRootNote + pj_->key : 0;   // (untagged, on KEY or CHORD: it is taken to be the key's own)
    tellNote(p, note ? (int)((float)note + 12.0f * lean::fastLog2((float)(hit.step * sr_) / (float)it.rate) + 0.5f) : 0, at, within);
}

void Instrument::startLaneNote(const Ev& e) {
    const int p = e.part;
    Note& n = notes_[p][e.note];
    if (!n.used || n.gen != e.gen) return;
    n.at = e.live ? (uint32_t)clock_ + (uint32_t)e.offset : (uint32_t)e.tick;
    if (hearsNotes()) tellNote(p, n.midi, n.at, n.live ? kTogether : 0);
    if (slideNote(p, n)) return;
    trimNotes(p, cap_[p] - 1);   // room for this one
    float vel = e.vel;
    {   // the C3 lane: the note carries its own values (p-locks over eff) or plays the lane's patch
        const uint32_t c0 = cyclesFn_ ? cyclesFn_() : 0;
        const int16_t* values = nullptr;
        bool spare = false;
        if (e.nLocks && aheadFits(p, e.locks, e.nLocks)) {
            spare = true;   // built a step ahead in the main loop (prebuild)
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
        ev.gate = 0xFFFF;   // held: the note ends at endLaneNote (a step's gate, a key's release); gate 0 makes PRISM and FM ring as one-shots
        ev.tick = e.live ? n.at : e.hand ? tp_->handAtMs[p] : e.tick;   // (what the dice go by)
        ev.origin = e.live ? core::Origin::Live : core::Origin::Step;
        const uint32_t c1 = cyclesFn_ ? cyclesFn_() : 0;
        const int32_t h = lanes_->start(p, ev, values, spare);
        if (cyclesFn_) countStart(cyclesFn_() - c1, c1 - c0, values != nullptr);   // patch: the lock resolve; noteOn: the lane's start (a late build compiles in it; a prebuilt patch is copied)
        if (h == EngineLanes::kNoVoice) { n.used = false; return; }
        movers_.begin(p, *lanes_->noteMove(p, EngineLanes::slotOf(h)));
        n.voice = 0;   // sounding: the lane's handle is the note's group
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

void Instrument::renderLanes(int from, int to) {
    if (to <= from) return;
    for (int p = 0; p < kSounds; ++p) {
        {
            if (!lanes_->busy(p)) { lanes_->advance(p, to - from); continue; }
            lanes_->setGain(p, (useFx_ ? 1.0f : partGain_[p]) * kLaneHeadroom, useFx_ ? partGain_[p] : 1.0f);
            sounding_ |= 1u << p;
            const uint32_t c0 = cyclesFn_ ? cyclesFn_() : 0;
            for (int i = from; i < to; i += EngineLanes::kSeg) lanes_->render(p, outL_[p] + i, outR_[p] + i, to - i < EngineLanes::kSeg ? to - i : EngineLanes::kSeg);
            if (cyclesFn_) sec_.part[p] += (uint32_t)(cyclesFn_() - c0);
            continue;
        }
    }
}

// ---------------------------------------------------------------------------------------------------------------------------------

// A step's COLOUR locks took hold or let go in this block (they ride the effects set): the lanes they touch follow, once a block however
// many sets came and went. Only what the locked values make is worked out again (colour::lay: PAN and LEVEL cost no libm call).
DBOY_COLD void Instrument::recolour() {
    for (uint32_t t = res_.takeColourTouched(); t; t &= t - 1) {
        const int p = __builtin_ctz(t);
        if (p >= kSounds) continue;
        uint32_t laid = 0;
        const int16_t* c = res_.colour(p, &laid);
        const uint32_t moved = laid | colourLaid_[p];   // what a lock holds now, and what one held until now (those go home)
        colourLaid_[p] = laid;
        lanes_->recolour(p, c, moved);
        if ((moved >> engines::colour::LEVEL) & 1) partGain_[p] = partGoal_[p] = laneGain(p, (laid >> engines::colour::LEVEL) & 1 ? c : sound(p).colour);
        if ((moved >> engines::colour::DUCK) & 1) layDuck(p);
        constexpr uint32_t kStrip = 15u << engines::colour::LOW | 31u << engines::colour::LOW_FREQ;   // count-ok: its four; its two corners, LOW CUT, TILT and WIDTH
        if (moved & kStrip) setStrip(p, c);
    }
}

// (a stem takes every lane's: a DUCK DEPTH or a DECAY locked on another lane's step moves this lane in the mix too)
void Instrument::fxSet(int lane, int part, const app::Lock* locks, int n, uint32_t token, int) {
    res_.fxLock(lane, part, locks, n, token);
}

void Instrument::fxRelease(int lane, uint32_t token, int) { res_.fxRelease(lane, token); }

void Instrument::fxReleaseAll() { res_.fxReleaseAll(); }

// MIDI's slot and insert switches onto the section (rare: kept out of render, and out of ITCM)
__attribute__((noinline)) void Instrument::laySwitches() {
    const uint32_t so = slotOffWant_, io = insertOffWant_;
    for (int sl = 0; sl < cap::kSendSlots; ++sl) fx_.setSlotOn(sl, !((so >> sl) & 1u));
    for (int p = 0; p < kSounds; ++p) fx_.setInsertOn(p, !((io >> p) & 1u));
    slotOffOn_ = so;
    insertOffOn_ = io;
}

// The lanes whose engine this block's step line changed (a kit): the next block binds the new one, so what they put out now is the old one's last.
DBOY_COLD uint32_t Instrument::enginesGoing() const {
    uint32_t m = 0;
    for (int p = 0; p < kSounds; ++p) if (type_[p] != sound(p).engine && type_[p] != core::unit::Sampler) m |= 1u << p;   // (a sampler fades its own)
    return m;
}
DBOY_COLD void Instrument::keepLast(int frames) {
    if (!useFx_) { leaving_ = 0; return; }   // (the effects are held: the lanes share one buffer)
    for (int p = 0; p < kSounds; ++p) {
        last_[p][0] = outL_[p][frames - 1] * partGain_[p];
        last_[p][1] = outR_[p][frames - 1] * partGain_[p];
    }
}

// The samplers, each through its lane's COLOUR and its fader (out of render(), which runs from ITCM: the voices' own loops are the hot part)
__attribute__((noinline)) void Instrument::renderSamplers(int frames) {
    if (frames < 1) return;   // (told, the compiler tests a loop's end once a frame, not twice)
    float tl[kFxFrames], tr[kFxFrames];
    for (int p = 0; p < kSounds; ++p) {
        const bool own = type_[p] == core::unit::Sampler, sounds = sampler_[p].busy();   // (a hit of this block has its voice already)
        if (!own && !sounds) continue;
        float gl = 0.0f, gr = 0.0f;
        const float g = useFx_ ? 1.0f : samplerFader(p);
        const bool plain = own && lanes_->plainGains(p, g, gl, gr);   // (a neutral COLOUR is this same gain)
        float* const was = samplerGain_[p];
        if (sounds) {
            sounding_ |= 1u << p;
            for (int i = 0; i < frames; ++i) tl[i] = tr[i] = 0.0f;
            sampler_[p].render(tl, tr, frames);
        }
        float* ol = outL_[p];
        float* orr = outR_[p];
        if (!own) {
            for (int i = 0; i < frames; ++i) { ol[i] += tl[i] * g; orr[i] += tr[i] * g; }
            continue;
        }
        if (!plain) {   // through the lane's COLOUR, which may ring on with nothing going in
            wrote_ |= 1u << p;
            lanes_->renderInput(p, sounds ? tl : nullptr, sounds ? tr : nullptr, ol, orr, frames);
        } else if (sounds) {   // (a turn of LEVEL or PAN glides over the block; a lane that was silent starts on it)
            const float dl = (gl - was[0]) / (float)frames, dr = (gr - was[1]) / (float)frames;
            float l = was[0], r = was[1];
            for (int i = 0; i < frames; ++i) { ol[i] += tl[i] * (l += dl); orr[i] += tr[i] * (r += dr); }
        }
        was[0] = gl;   // (neutral again, or a hit after silence: it goes on from here)
        was[1] = gr;
    }
}

// What this block has cost before its notes start, in voice units: by the cycle counter (without one, by `queued` notes and the sounds `changed`), so
// a step line is counted at what it is. `stays`: what else starts with the notes and sounds on: the sampler's new voices, the effects they wake. The
// dearest line of late is kept for the governor; one that also changed sounds is not, it will not come again.
float Instrument::spentUnits(int queued, float changed, float* stays) {
    *stays = 0.0f;
    if (!cyclesFn_) return kQueueUnits * (float)queued + changed;
    float u = (float)(uint32_t)(cyclesFn_() - blockFrom_) / (kUnitCycles * (float)blockFrames_);
    int hits = 0;
    for (int p = 0; p < kSounds; ++p) hits += (int)((struck_ >> p) & 1u) & (int)(type_[p] == core::unit::Sampler);
    const float smp = ((float)(samplerPool_.inUse() - samplersIn_) + (float)hits * 0.5f) * cost::kSamplerVoice;   // (a hit fades out the one before it)
    const float asleep = fx_.asleepUnits();
    if (queued || hits) *stays = smp + 1.15f * asleep;   // (the block that wakes them costs a little more)
    // Effects that woke in the block before ran for a part of it at most: what they still have to climb is not in the load that block left
    const float climb = fxAsleep_ - asleep - (fxUnits_ - fxWas_);
    if (climb > 0.0f) *stays += climb;
    fxAsleep_ = asleep;
    stepUnits_ -= kStepFade;
    if (u + smp > stepUnits_ && changed <= 0.0f && !seq_->soundsLanded()) stepUnits_ = u + smp;
    return u;
}

// What a note adds to every block while it sounds, its voice priced at `voice`: a lane's first brings the lane's COLOUR, and has no second voice to share
// the engine's setting up with (the prices are fitted on full lanes; the six dearest sounds played one note each ran 1.23 x theirs).
float Instrument::stays(int part, float voice) const { return cyclesFn_ && !lanes_->busy(part) ? voice * 1.25f + desc_[part].laneAt[0] : voice; }

DBOY_COLD void Instrument::newSong() {   // it is turned to its own level, and heard afresh
    loudSong_ = (uint8_t)(tp_->song.landed + tp_->song.fresh);
    matched_ = tp_->song.match;
    matchGain_ = powf(10.0f, matched_ / 80.0f);   // count-ok: quarter dB
    loud_.forget();
}

DBOY_COLD void Instrument::hearSong(const float* left, const float* right, int frames) {
    // A set thins out before each change, so what plays with lanes held back by hand is the song's level only while there is no better (a mute the
    // song's row makes is the song).
    const auto thin = [&] {
        if (seq_->energyLevel() == EN_BREAK) return true;
        const uint32_t idle = snd::idle(*pj_);
        for (int l = 0; l < kLanes; ++l)
            if (!(idle >> l & 1) && !laneHeard(tp_->solo, l, laneMuted(*pj_, *tp_, l)) && !((tp_->songMutes & tp_->songMuted) >> l & 1)) return true;
        return false;
    };
    if (loud_.take(left, right, frames, matchGain_, thin)) tp_->song.loud = loud_.thin() && pj_->loud ? 0 : loud_.value();
}

void Instrument::render(float* left, float* right, int frames) {
    blockFrames_ = (uint32_t)frames;
    if (frames > kFxFrames) {   // (the board renders 32; a longer block goes in pieces of the board's size)
        for (int off = 0; off < frames; off += kFxFrames) render(left + off, right + off, frames - off < kFxFrames ? frames - off : kFxFrames);
        return;
    }
    SectionCycles s0;
    fx::FxSection::Cycles f0;
    if (cyclesFn_) { s0 = sec_; f0 = fx_.cycles(); }
    for (int i = 0; i < frames; ++i) left[i] = right[i] = 0.0f;
    const uint32_t ms = msFn_ ? msFn_() : 0;
    // the sequencer: engine-lane notes come back as events with their offsets; sampler hits are scheduled inside the sampler
    const uint32_t cSeq = cyclesFn_ ? cyclesFn_() : 0;
    const int waited = nev_ - lateEnds_;
    seq_->process(frames, ms);
    recolour();
    if (lanes_) lanes_->setSeed(seq_->runSeed());   // DRIFT's dice follow the run's (a reseed holds from the next PLAY, as the steps' do)
    if (lanes_) updateMovers(frames);       // after the block's hits are in: PER HIT and EACH NOTE take this block's
    if (cyclesFn_) sec_.seq += (uint32_t)(cyclesFn_() - cSeq);
    // after the sequencer, so a step's effects locks are on for its own hits (a DUCK DEPTH locked on the kick's step is that kick's depth).
    // Effects in use (an amp, DUCK, a send, the compressor, a tail still ringing): every part renders into its own buffers, which the section
    // mixes; otherwise the parts add straight into the output, as they always did
    bool useFx = false;
    for (int sl = 0; sl < cap::kSendSlots; ++sl) {   // THROW: the panel's holds, laid on the section's sends
        const uint32_t want = throwWant_[sl], diff = want ^ throwOn_[sl];
        for (int p = 0; diff && p < kSounds; ++p)
            if ((diff >> p) & 1u) fx_.setThrow(p, sl, (want >> p) & 1u);
        throwOn_[sl] = want;
    }
    if (slotOffWant_ != slotOffOn_ || insertOffWant_ != insertOffOn_) laySwitches();   // MIDI's switches (#400)
    if (!fxHoldReq_) {
        const uint8_t rests = pj_->grounds[tp_->pat < app::kGrounds ? tp_->pat : 0].fxOff;
        res_.restFx(rests);
        fx_.flatStrips(rests >> app::OFF_EQ & 1);
        if (tp_->knobs.touched) res_.lookFx();   // (a kit or a song that landed inside this block brought its effects)
        const app::FxSettings& fx = res_.fx();
        if (fx_.lanes().timed()) placeFx(frames);
        fx_.setKey(pj_->key, pj_->scale);
        const bool laid = fx_.apply(fx, bpm(), res_.made());   // the project's effects, with the steps' effects locks laid on (audio/Resolver.h)
        if (mixDue_ || (laid && moving_ >> app::kMixLane & 1)) moveMix(rests);   // (also in a block the movers leave out: never the bare knobs)
        useFx = fx_.active();
    }
    if (meterAsked_) meterStarts();
    else if (meterLeft_ > 0) meterLeft_ -= frames;
    const bool meters = meterLeft_ > 0, looked = fx_.look(frames);
    leaving_ = seq_->soundsLanded() ? enginesGoing() : 0u;
    if (trialStep_ == kTrialAsked) keepTrial();
    if ((meters || looked || leaving_) && !fxHoldReq_) useFx = true;   // (a lane has a buffer of its own to look at only there)
    if (useFx != useFx_)   // a sampler's fader moves into the section or out of it: its glide goes on from the same level
        for (int p = 0; p < kSounds; ++p) {
            const float g = samplerFader(p);
            for (float& was : samplerGain_[p]) was = useFx ? (g > 0.0f ? was / g : 0.0f) : was * g;
        }
    useFx_ = useFx;
    if (const uint32_t after = useFx ? fx_.lanes().busy() : 0; after != panAfter_) {   // a lane's own effects hear it before it is panned
        for (int p = 0; p < kSounds; ++p) lanes_->panAfter(p, (after >> p) & 1u);
        panAfter_ = after;
    }
    if (matched_ != tp_->song.match || loudSong_ != (uint8_t)(tp_->song.landed + tp_->song.fresh)) newSong();
    const float match = rendering_ ? 1.0f : matchGain_;   // (a song is exported as it is)
    const float main = pj_->master / 127.0f * kMasterScale * match;
    if (main != main_ || memcmp(partGain_, partGoal_, sizeof partGain_) != 0) glideLevels(frames, main);
    fx_.struck(starts_);
    starts_ = 0;
    if (!seq_->soundsLanded()) struck_ = 0;   // (a step line that changed the sounds: the next block binds their levels, for these hits)
    sounding_ = 0;
    for (int p = 0; p < kSounds; ++p) {
        if (useFx) {
            outL_[p] = partL_[p];
            outR_[p] = partR_[p];
            if ((wrote_ >> p) & 1u) {   // (a lane that said nothing is as empty as it was left)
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
    // events in time order (they arrive in order per source; the previews may interleave)
    for (int i = 1; i < nev_; ++i)
        for (int j = i; j > 0 && ev_[j - 1].offset > ev_[j].offset; --j) { const Ev t = ev_[j]; ev_[j] = ev_[j - 1]; ev_[j - 1] = t; }
    if (level_ > 0) dropSurplusStarts();
    lateEnds_ = 0;   // the ends kTouch carries past this block: the next one's
    while (lateEnds_ < nev_ && !ev_[nev_ - 1 - lateEnds_].on && ev_[nev_ - 1 - lateEnds_].offset >= frames) ++lateEnds_;
    const int due = nev_ - lateEnds_;
    // A block starts the notes it has room for; the rest of a big chord, and what comes after it, waits for the next one (0.7 ms). All of it
    // waits when a step line changed the sounds, so a kit's downbeat plays the kit: the next block binds them, the one after starts the notes.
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
            const EngineLanes::StartCost c = lanes_->startCost(e.part, e.nLocks > 0, !aheadFits(e.part, e.locks, e.nLocks));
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
    if (cyclesFn_) sec_.sampler += (uint32_t)(cyclesFn_() - cSmp);
    const uint32_t cFx = cyclesFn_ ? cyclesFn_() : 0;
    if (useFx) {
        float gain[app::kSounds];
        for (int p = 0; p < app::kSounds; ++p) gain[p] = type_[p] == core::unit::Sampler ? samplerFader(p) : partGain_[p];
        uint32_t panned = 0;
        for (uint32_t m = panAfter_; m; m &= m - 1) if (const int p = __builtin_ctz(m); lanes_->fader(p, frames, !(sounding_ & m & -m) && !fx_.lanes().ringing(p), fx_.lanePan(p))) panned |= m & -m;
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
    // the master, its limiter, the meters
    float pl = peak_[0], pr = peak_[1];
    limit_.process(left, right, frames, main_, pl, pr);
    if (tp_->playing && !rendering_) hearSong(left, right, frames);
    peak_[0] = pl;
    peak_[1] = pr;
    samplersIn_ = samplerPool_.inUse();
    for (int p = 0; p < kSounds; ++p) active_[p] = type_[p] == core::unit::Sampler ? sampler_[p].active() : lanes_->sounding(p);
    if (!tp_->playing) {
        bool rings = fx_.ringing();
        for (int p = 0; p < kSounds; ++p) rings |= active_[p] > 0;
        seq_->rings(rings);
    }
    ++sec_.blocks;
    if (cyclesFn_) noteWorst(s0, f0);
    clock_ += (uint64_t)frames;
}

// The lanes' buffers after the section: what each adds to the mix, after its fader and DUCK. Every other sample, left and right: enough for a meter.
__attribute__((noinline)) void Instrument::meterLanes(int frames) {
    const float keep = 1.0f - (float)frames / (kMeterFall * sr_);
    for (int p = 0; p < app::kSounds; ++p) {
        float at = laneLevel_[p] * keep;
        if (((sounding_ >> p) & 1u) || fx_.lanes().busy(p))   // (its slots ring on when it has stopped)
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
    for (int p = 0; p < app::kSounds; ++p) { d.part[p] = sec_.part[p] - s0.part[p]; total += d.part[p]; }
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

}  // namespace audio
