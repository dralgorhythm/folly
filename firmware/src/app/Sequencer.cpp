#include "app/Sequencer.h"
#include "app/Accent.h"
#include "app/ChordSound.h"
#include "app/Take.h"
#include "app/KitSwap.h"
#include "app/Print.h"
#include "app/Roles.h"

#include <string.h>

#include <type_traits>

#include "core/NoteEvent.h"
#include "worlds/Registry.h"
#include "core/Cold.h"
#include "memory/FirstFast.h"

namespace app {

#ifdef __arm__
alignas(Sequencer) static uint8_t room[sizeof(Sequencer)];   // .bss: RAM_D1
#else
constexpr uint8_t* room = nullptr;
#endif
static memory::FirstFast first{room, sizeof(Sequencer), alignof(Sequencer)};
DBOY_COLD void* Sequencer::operator new(size_t bytes) { return first.take(bytes); }
DBOY_COLD void Sequencer::operator delete(void* p) { first.give(p); }

using core::posOf;
using core::kPosPerStep;
using core::ProbeKind;
using core::Why;

// play()'s chord: a hit played again (kAgainThere: its note is a position), or the lane's own step at its SPEED
static constexpr int kAgain = -1, kOwnStep = -2, kAgainThere = -3;
static constexpr uint8_t kStepOrigin = (uint8_t)core::Origin::Step;
static constexpr uint8_t kWorldOrigin = (uint8_t)core::Origin::World;
static constexpr uint8_t kFollowOrigin = (uint8_t)core::Origin::Follow;

uint32_t Sequencer::draw(int li, uint8_t purpose, uint32_t k) const {
    return core::nth(core::rnd(runSeed_, (uint8_t)li, core::tickOf(dice_, 0), purpose), k);
}

// Under 2^32 (27 hours) one instruction on the M7; the 64-bit conversion is a library call.
static uint64_t down(double s) { return s > 0 ? (s < 4294967296.0 ? (uint64_t)(uint32_t)s : (uint64_t)s) : 0; }
static double up(uint64_t s) { return s < 4294967296ull ? (double)(uint32_t)s : (double)s; }

#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
namespace {
struct Span {
    uint32_t (*f)();
    uint32_t& sum;
    uint16_t& n;
    uint32_t t0;
    Span(uint32_t (*fn)(), uint32_t& s, uint16_t& c) : f(fn), sum(s), n(c), t0(fn ? fn() : 0) {}
    ~Span() {
        if (f) {
            sum += f() - t0;
            ++n;
        }
    }
};
}   // namespace
#define SEQ_SPAN(sum, count) Span seqSpan_(cyc_, cur_.sum, cur_.count)
#else
#define SEQ_SPAN(sum, count) (void)0
#endif

// An Ev is over a hundred bytes: the compiler's copy would be a library call.
template <class T>
__attribute__((always_inline)) static inline void copyWhole(T& to, const T& from) {
    static_assert(std::is_trivially_copyable<T>::value, "");
    constexpr size_t kPart = 32, kWhole = sizeof(T) / kPart * kPart;
    uint8_t* d = reinterpret_cast<uint8_t*>(&to);
    const uint8_t* s = reinterpret_cast<const uint8_t*>(&from);
    for (size_t i = 0; i < kWhole; i += kPart)
        memcpy(__builtin_assume_aligned(d + i, alignof(T)), __builtin_assume_aligned(s + i, alignof(T)), kPart);
    if (kWhole < sizeof(T))
        memcpy(__builtin_assume_aligned(d + kWhole, alignof(T)), __builtin_assume_aligned(s + kWhole, alignof(T)),
               sizeof(T) - kWhole);
}

uint64_t Sequencer::lineSample(core::TickPos line) {
    // every change to ticks_ must clear the key
    if (line != lineKey_) {
        lineKey_ = line;
        lineSampled_ = ticks_.sampleOf(line);
        lineAt_ = down(lineSampled_);
    }
    return lineAt_;
}

uint64_t Sequencer::timeOf(const Ev& e) const {
    SEQ_SPAN(place, nPlace);
    const double s = ticks_.sampleOf(e.pos);
    uint64_t at;
    if (e.rule == Fixed || e.rule == Live) return e.at;
    if (e.rule == After) {
        const uint64_t d = down(s - (e.from == lineKey_ ? lineSampled_ : ticks_.sampleOf(e.from)));
        at = e.base + (d > 0 ? d : 1);
    } else if (e.rule == Near) {
        at = down(s + 0.5);
    } else {
        const double b = ticks_.sampleOf(e.from);
        at = down(b) + down(s - b + 0.5) + e.lag;
    }
    return at < e.minAt ? e.minAt : at;
}

DBOY_COLD void Sequencer::retime(core::TickPos from) {
    worlds_.newAnchor();   // every new anchor comes through here
    bool moved = false;
    for (int i = 0, n = q_.count(); i < n; ++i) {
        Ev& e = q_.at(i);
        if (e.pos >= from) {
            e.at = timeOf(e);
            moved = true;
        }
    }
    if (moved) q_.reorder();
}

void Sequencer::enter(uint8_t slot) {
    SEQ_SPAN(queue, nQueue);
    q_.enter(slot);
}

DBOY_COLD void Sequencer::removeAt(int i) {
    SEQ_SPAN(queue, nQueue);
    q_.removeAt(i);
}

// C1 rule 4. An end that can't wait is delivered now: an early release, never a hanging note. A start drops the queued
// start of the highest rank above its own, else itself. A queue mostly of ends lets go of the oldest.
DBOY_COLD __attribute__((noinline, cold)) bool Sequencer::makeRoom(const Ev& in) {
    if (in.fx != 0) {
        forget(in);
        return false;
    }
    if (!in.start) {
        sink_.noteOff(in.note.part, in.handle, 0);
        return false;
    }
    int worst = -1, oldest = -1, ends = 0;
    for (int i = 0, n = q_.count(); i < n; ++i) {
        const Ev& q = q_.at(i);
        if (q.fx == 0 && !q.start) {
            ++ends;
            if (oldest < 0 || q.base < q_.at(oldest).base) oldest = i;
        }
        if (q.fx == 0 && q.start && q.note.rank > in.note.rank && (worst < 0 || q.note.rank > q_.at(worst).note.rank))
            worst = i;
    }
    if (ends > kQueue / 2) {
        sink_.noteOff(q_.at(oldest).note.part, q_.at(oldest).handle, 0);
        removeAt(oldest);
        return true;
    }
    const Ev& gone = worst < 0 ? in : q_.at(worst);
    probe(ProbeKind::Silenced, gone.note.tick, gone.note.lane, gone.ghost & ~kLights ? kWorldOrigin : kStepOrigin,
          (int)Why::QueueFull);
    if (worst < 0) {
        forget(in);
        return false;
    }
    forget(q_.at(worst));
    removeAt(worst);
    return true;
}

void Sequencer::push(const Ev& in) {
    if (q_.full() && !makeRoom(in)) return;
    const uint8_t slot = q_.take();
    copyWhole(q_[slot], in);
    enter(slot);
}

void Sequencer::again() {
    SEQ_SPAN(queue, nQueue);
    q_.again();
}

uint8_t Sequencer::pop() {
    SEQ_SPAN(queue, nQueue);
    return q_.pop();
}

DBOY_COLD void Sequencer::dropStarts() {
    // Notes not yet started are dropped; sounding ones end at their time, within four steps at most. A key's lasts
    // until the key is up, but is written no longer than the music played.
    const double step = stepSamples();
    const uint64_t last = clock_ + (uint64_t)(4 * step + 0.5);
    for (KeyHeld& k : keyHeld_)
        if (k.on) keyLength(k, clock_);
    uint8_t keep[kQueue];
    int n = 0;
    for (int i = 0, c = q_.count(); i < c; ++i) {
        const uint8_t slot = q_.slotAt(i);
        if (!q_[slot].start && q_[slot].fx == 0) {
            Ev& e = q_[slot];
            e.rule = Fixed;
            if (!e.token && e.at > last) e.at = last;
            keep[n++] = slot;
        } else {
            forget(q_[slot]);
            q_.give(slot);
        }
    }
    q_.unheap();
    for (int i = 0; i < n; ++i) enter(keep[i]);
    sink_.fxReleaseAll();
    for (int li = 0; li < kLanes; ++li)
        if (sliceMode(li) == SLICE_SYNC) sink_.sliceCut((uint8_t)li, li);
}

// KEYS: a lane a hand plays starts no note of its own before `end`
DBOY_COLD void Sequencer::restLanes(uint64_t end) {
    for (int i = 0, n = q_.count(); i < n; ++i) {
        Ev& e = q_.at(i);
        if (e.at < end && e.start && !e.fx && e.rule != Live && tp_.rests >> e.note.lane & 1) e.side = kRests;
    }
}

void Sequencer::deliver(uint64_t end, uint32_t nowMs) {
    if (tp_.rests) restLanes(end);
    while (q_.count() > 0 && q_.top().at < end) {
        const uint8_t slot = q_.slotAt(0);
        Ev& e = q_[slot];   // it stays on top until popped or entered again: no sink queues anything
        const int off = e.at > clock_ ? (int)(e.at - clock_) : 0;
        if (e.fx == 1) {
            sink_.fxSet(e.note.lane, e.note.part, fxShelf_.locks(e.note.ahead), fxShelf_.count(e.note.ahead), e.token,
                        off);
            fxShelf_.release(e.note.ahead);
        } else if (e.fx == 2) {
            sink_.fxRelease(e.note.lane, e.token, off);
        } else if (e.start) {
            if (e.side) {
                if (e.side == kRests || !worlds_.sidePlays(e.side, e.note.tick)) {
                    forget(e);
                    q_.give(pop());
                    continue;
                }
                const int li = e.note.lane;
                probe(ProbeKind::Hit, e.note.tick, li, kWorldOrigin,
                      clampi((int)(e.note.vel01 * 127.0f + 0.5f), 1, 127));
                if (ring_)
                    ring_->keep(li, e.note.tick, e.note.pattern, e.notch, (int)(e.note.vel01 * 127.0f + 0.5f),
                                pj_.grounds[e.note.pattern].lanes[li].gate, kNoStep, 1, true);
                tp_.hitAtMs[li] = nowMs;
                counted(li);
            }
            if (e.ghost) {
                if (e.ghost & kLights) tp_.hitAtMs[e.note.lane] = nowMs;
                if (e.ghost & ~kLights) ghost_[e.note.lane] |= 1ull << ((e.ghost & ~kLights) - 1);
            }
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
            int32_t h;
            if (laneSampler(e.note.lane)) {
                SEQ_SPAN(onSampler, nOnSampler);
                h = sink_.noteOn(e.note, off);
            } else {
                SEQ_SPAN(onSynth, nOnSynth);
                h = sink_.noteOn(e.note, off);
            }
#else
            const int32_t h = sink_.noteOn(e.note, off);
#endif
            if (h >= 0) {
                e.start = false;
                e.handle = h;
                if (e.rule == Live) {
                    e.at = e.at + e.gate;
                    e.rule = Fixed;
                } else {
                    e.from = e.pos;
                    e.pos = e.pos + e.gate;
                    e.rule = After;
                    e.base = e.at;
                    e.lag = 0;
                    e.at = timeOf(e);
                }
                again();
                continue;
            }
        } else {
            SEQ_SPAN(off, nOff);
            sink_.noteOff(e.note.part, e.handle, off);
        }
        q_.give(pop());
    }
}

// A key is up, or the music has stopped: REC's note gets that length
DBOY_COLD void Sequencer::keyLength(KeyHeld& k, uint64_t end) {
    if (!k.rec) return;
    const uint8_t rate = ownRate(pj_.grounds[k.ground].lanes[k.lane]);
    const double step = stepSamples() * (rate == PR_HALF ? 2.0 : rate == PR_DOUBLE ? 0.5 : 1.0);
    if (end > k.at + (uint64_t)(step + 0.5))
        tp_.recorded.push(RecHit{k.lane, 0, 0, k.place, k.sp.note,
                                 gateOf((int)((double)(end - k.at) * kGatePerStep / step)), k.ground,
                                 (uint8_t)(&k - keyHeld_), k.sp.marks});
    k.rec = false;
}

DBOY_COLD void Sequencer::keyUp(const LiveHit& h, uint64_t at) {
    if (h.key >= cap::kLanes || !keyHeld_[h.key].on) return;
    KeyHeld& k = keyHeld_[h.key];
    k.on = false;
    const uint64_t step = (uint64_t)(stepSamples() + 0.5), end = at > k.at + step ? at : k.at + step;
    heldEnds(1u + h.key, end);
    keyLength(k, end);
}

DBOY_COLD void Sequencer::heldEnds(uint32_t mine, uint64_t end) {
    for (int i = 0, n = q_.count(); i < n; ++i) {
        Ev& e = q_.at(i);
        if (e.fx != 0 || e.token != mine) continue;
        if (e.start) e.gate = end > e.at ? (uint32_t)(end - e.at) : 1;   // two keys of one pass may come out of order
        else e.at = end;
        e.token = 0;
    }
    q_.reorder();
}

DBOY_COLD __attribute__((noinline)) Sequencer::Reading Sequencer::reading(int li, uint8_t home, const HeardChord& c) {
    Reading r{laneLens(pj_, head(li), li), c.lens()};
    r.lane.home = home;
    return r;
}

DBOY_COLD void Sequencer::spelt(LaneNote& n, int li, int pitch, const HeardChord& c) {
    const Reading r = reading(li, noteHome(pj_, ground(), li), c);
    n.home = r.lane.home;
    n.sp = lens::spell(pitch, r.lane, laneRoot(li), pj_.key, false, &r.chord);
}

DBOY_COLD int Sequencer::read(int li, const LaneNote& n, const HeardChord& c) {
    const Reading r = reading(li, n.home, c);
    return lens::pitchOf(n.sp, r.lane, laneRoot(li), pj_.key, &r.chord);
}

// In ticks of the song, less the lane's LEAN
DBOY_COLD __attribute__((noinline)) int64_t Sequencer::tickPlayed(int li, uint64_t at) const {
    const double into = intoStep(at);
    return (int64_t)tp_.gstep * cap::kTicksPerStep + (int64_t)(into * cap::kTicksPerStep + (into >= 0 ? 0.5 : -0.5)) -
        head(li).lean;
}

// The chord its step will play in, so a key just before a bar line is heard as REC keeps it
DBOY_COLD const HeardChord& Sequencer::chordOver(int li, uint64_t at, bool rec) {
    if (!rec || !running_ || tp_.gstep < 0) return harm_.sounding();
    return harm_.chordAt(
        core::tickOf((uint32_t)((tickPlayed(li, at) + cap::kTicksPerStep / 2) / cap::kTicksPerStep), 0));
}

// REC is on: where a key played at `at` fell, for the main loop to write. `pitch`: as heard, a MIDI note (kLiveBase: a
// tap)
DBOY_COLD __attribute__((noinline)) void Sequencer::keepHit(int li, int vel, int pitch, uint64_t at, uint8_t key,
                                                            bool exact) {
    if (!running_ || tp_.gstep < 0) return;
    const uint32_t g = (uint32_t)tp_.gstep;
    const int64_t t = tickPlayed(li, at);
    const int64_t slot = (t + cap::kTicksPerStep / 2) / cap::kTicksPerStep;
    if (exact && sliceMode(li) != SLICE_OFF) {
        tp_.recorded.push(RecHit{(uint8_t)li, (uint8_t)vel, 0, 0, kLiveLost});
        return;
    }
    LaneNote n{{kLiveBase, 0}, 0};
    if (pitch != kLiveBase) spelt(n, li, pitch, chordOver(li, at, true));
    int64_t ps = (int64_t)tp_.pstep - 1 + (slot - (int64_t)g);   // pstep is one past the step played
    const bool wrapped = ps < 0;
    if (wrapped && !groundPass_) return;   // round to another Ground: the tap was the last one's
    if (wrapped) ps += groundLen();
    // Played ahead of its line, it is the lane's next step and has sounded: the line must skip it, unless the step
    // isn't written there (a song, a World's lane, a Ground that waits).
    const LaneHead& h = head(li);
    uint32_t place = (uint32_t)ps;
    int micro = (int)(t - slot * cap::kTicksPerStep);
    bool onLine = true;
    if (const uint8_t rate = ownRate(h); rate != PR_NORMAL) {   // the nearest step at the lane's SPEED
        const int64_t gl = groundLen(), pass = rate == PR_HALF ? (groundPass_ - (wrapped ? 1 : 0)) & 1 : 0;
        const int64_t in = (pass * gl + ps) * cap::kTicksPerStep + micro, own = rate == PR_HALF ? in / 2 : in * 2;
        const int64_t near = (own + cap::kTicksPerStep / 2) / cap::kTicksPerStep;
        place = (uint32_t)(near % gl);
        micro = (int)(own - near * cap::kTicksPerStep);
        onLine = rate == PR_HALF || !(near & 1);
    }
    if (onLine && slot > (int64_t)g && !rowOn_ && !tp_.draft.on &&
        (playedBy(li, h) == SRC_STEPS || (playedBy(li, h) == SRC_WORLD && h.combine == COMB_BOTH)) &&
        placeAfter((int)tp_.pstep - 1) >= 0)
        early_ |= (uint16_t)(1u << li);
    if (key < cap::kLanes * 2) {
        keyHeld_[key].place = (uint16_t)place;
        keyHeld_[key].sp = n.sp;
        keyHeld_[key].rec = true;
    }
    tp_.recorded.push(RecHit{(uint8_t)li, (uint8_t)vel, (int8_t)micro, (uint16_t)place, n.sp.note, 0, tp_.pat, key,
                             n.sp.marks, n.home});
}

DBOY_COLD void Sequencer::midiKeyDown(int li, int vel, int pitch) {
    KeyHeld& k = keyHeld_[cap::kLanes + li];
    if (k.on) keyLength(k, clock_);   // a step holds one note
    k.on = false;
    if (pitch == kLiveBase) {
        keepHit(li, vel, kLiveBase, clock_, LiveHit::kNoKey);
        return;
    }
    k = {clock_, 0, (uint8_t)li, tp_.pat, true, false, {}};
    midiPitch_[li] = (int8_t)pitch;
    pitch += under(li);
    // a MIDI key sounds the note it names; kept as it was before the part moved
    if (moves(li)) pitch = harm_.carried(pitch, core::tickOf(tp_.gstep >= 0 ? (uint32_t)tp_.gstep : 0u, 0), -1);
    keepHit(li, vel, pitch, clock_, (uint8_t)(cap::kLanes + li));
}

DBOY_COLD void Sequencer::midiKeyUp(int li, int pitch) {
    KeyHeld& k = keyHeld_[cap::kLanes + li];
    if (!k.on || midiPitch_[li] != pitch) return;
    k.on = false;
    keyLength(k, clock_);
}

DBOY_COLD void Sequencer::handHeard(int li, int vel, int pitch) {
    LaneNote n{};   // as REC would write it
    spelt(n, li, pitch + under(li), harm_.sounding());
    handOn(li, vel, lens::notchOf(n.sp.note, n.sp.marks, gridOf(lensOf(li)), n.home));
}

DBOY_COLD void Sequencer::handOn(int li, int vel, int notch) {
    if (tp_.gstep >= 0 && !(finds_ >> li & 1))
        hear(li, core::tickOf((uint32_t)tp_.gstep, 0), vel, worlds::heightOf(notch), 0, WorldSlots::kFromSteps);
}

DBOY_COLD uint8_t Sequencer::heightAt(int li, int i, int note) const {
    return worlds::heightOf(i == kNoStep ? note : stepNotch(pj_, *gr_, li, stepAt(*gr_, li, i)));
}
DBOY_COLD void Sequencer::hearStep(int li, core::Tick t, int vel, int i, int note) {
    hear(li, t, vel, heightAt(li, i, note), 0, WorldSlots::kFromSteps);
}

// out of line: most blocks have no taps
DBOY_COLD __attribute__((noinline)) void Sequencer::playLive(int frames) {
    LiveHit h;
    while (tp_.live.pop(h)) {
        const int li = h.lane;
        if (li >= LiveHit::kHands && li < LiveHit::kHands + cap::kWorldSlots) {
            handKey(h, clock_ + (uint64_t)(h.frame < frames ? h.frame : frames - 1));
            continue;
        }
        // `key`: the slot it was written in, or none
        if (li == LiveHit::kChord && !tp_.playing) harm_.hear(h.notch, h.key);
        if (li >= kLanes) continue;
        const uint64_t at = clock_ + (uint64_t)(h.frame < frames ? h.frame : frames - 1);
        if (h.up) {
            keyUp(h, at);
            continue;
        }
        if (h.lit) {
            light(h, at);
            continue;
        }
        if (!tp_.playing) rowKit(0, 0);   // a song's kit may still ring
        const bool holds = h.key < cap::kLanes;
        if (holds) keyHeld_[h.key] = {at, 0, (uint8_t)li, tp_.pat, true, false, {}};
        const HeardChord& over = chordOver(li, at, h.rec);
        const int pitch = pressed(h, over);
        strike(h, at, holds ? 1u + h.key : 0, pitch);
        if (h.rec) keepHit(li, h.vel, h.notch == kLiveBase ? kLiveBase : pitch, at, h.key, h.exact);
    }
}

DBOY_COLD int Sequencer::pressed(const LiveHit& h, const HeardChord& over) {
    const int li = h.lane, up = h.notch == kLiveBase ? 0 : h.notch;
    const uint8_t role = pj_.sounds[li].role;
    const Follow f = Harmony::followOf(head(li), role);
    // a note key on STEP: positions over BASE; on a lane that follows nothing, semitones over ROOT
    if (f != Follow::Free)
        return h.exact ? PlayKeys::tonic(head(li), role, pj_.key, pj_.scale) + up
                       : harm_.note(laneRoot(li), f, head(li).base + up, over);
    // a sample's key note is its own pitch
    const int semis = h.exact && !laneSampler(li) ? smpTonic(li) - laneRoot(li) + up : up;
    return read(li, {{lens::held8(semis), lens::kTagBits}, 0}, over);
}

DBOY_COLD void Sequencer::strike(const LiveHit& h, uint64_t at, uint32_t token, int pitch) {
    const int li = h.lane;
    const bool smp = laneSampler(li);
    Ev e;
    e.pos = 0;
    e.from = 0;
    e.base = 0;
    e.minAt = 0;
    e.lag = 0;
    e.rule = Live;
    e.start = true;
    e.handle = -1;
    e.fx = 0;
    e.ghost = 0;
    e.side = 0;   // deliver would drop a TEMP shadow's hit on the wrong side of a landing
    e.notch = 0;
    e.token = token;
    e.base = at;
    // A block late: the main loop reads keys between frames, so every tap must wait the same one block.
    e.at = at;
    // A lit one lasts till the next is struck (twice as long, if that never comes); a tap, one step; a held one, until
    // the key is up (kHeldSteps: if its release is lost).
    e.gate = (uint32_t)(stepSamples() * (token == kLitToken ? 2 * lit_.every() : token ? kHeldSteps : 1) + 0.5);
    e.note = NoteStart{};
    e.note.part = (uint8_t)li;
    e.note.pattern = tp_.pat;
    e.note.lane = (uint8_t)li;
    e.note.vel01 = (float)(h.vel / 127.0);
    e.note.slice = -1;
    e.note.sampler = smp ? 1 : 0;
    if (moves(li)) pitch = harm_.carried(pitch, core::tickOf(tp_.gstep >= 0 ? (uint32_t)tp_.gstep : 0u, 0));
    e.note.pitch = (int8_t)clampi(pitch - under(li), smp ? -48 : 0, smp ? 48 : 127);
    e.note.hand = 1;
    e.note.tick = core::tickOf(tp_.gstep >= 0 ? (uint32_t)tp_.gstep : 0u, 0);
    tp_.hitAtMs[li] = tp_.handAtMs[li] = lastMs_;
    probe(ProbeKind::Hit, e.note.tick, li, (uint8_t)core::Origin::Live, h.vel);
    push(e);
    if (h.exact) handHeard(li, h.vel, e.note.pitch);
    else handOn(li, h.vel, h.notch == kLiveBase ? 0 : h.notch);
}

DBOY_COLD void Sequencer::light(const LiveHit& h, uint64_t at) {
    if (at <= litAt_) at = litAt_ + 1;
    const int i = lit_.find(h.notch);
    if (h.lit == LiveHit::kLights && i < 0 && lit_.n < Lit::kMost) {
        lit_.lane = h.lane;
        litVel_ = h.vel;
        spelt(litAs_[lit_.n], h.lane, pressed(h, harm_.sounding()), harm_.sounding());
        lit_.add(h.notch);
        litTurn_ = (uint8_t)(lit_.n - 1);
        litStrike(at);
        return;
    }
    if (h.lit == LiveHit::kLights || !lit_.n) return;
    const bool sounds = h.lit == LiveHit::kAllOut || i == litTurn_;
    if (h.lit == LiveHit::kAllOut) lit_.n = 0;
    else if (i >= 0) {
        memmove(litAs_ + i, litAs_ + i + 1, (size_t)(lit_.n - 1 - i) * sizeof litAs_[0]);
        lit_.drop(i);
        if (i <= litTurn_) litTurn_ = (uint8_t)(litTurn_ ? litTurn_ - 1 : lit_.n ? lit_.n - 1 : 0);
    }
    if (sounds) {
        heldEnds(kLitToken, at);
        litSoon_ = true;
    }
}

DBOY_COLD void Sequencer::litStrike(uint64_t at) {
    heldEnds(kLitToken, at);
    if (!tp_.playing) rowKit(0, 0);
    LiveHit h{lit_.lane, litVel_, 0, 0, 0};
    strike(h, at, kLitToken, read(h.lane, litAs_[litTurn_], harm_.sounding()));
    litAt_ = at;
    litSoon_ = false;
}

// By the Ground's lines while it plays, by the tempo while stopped. One struck by hand just before its line is not
// struck again on it.
DBOY_COLD void Sequencer::litTurns(uint64_t end, bool stepped) {
    if (running_ && !stepped) return;
    const int every = litSoon_ ? Lit::kTurn : lit_.every();
    uint64_t at = litAt_ + (uint64_t)(stepSamples() * every + 0.5);
    if (running_) {
        if ((tp_.pstep - 1) % every) return;
        const double line = ticks_.sampleOfStep((uint32_t)tp_.gstep);
        at = line > (double)clock_ ? (uint64_t)line : clock_;
        if (at < litAt_ + (uint64_t)stepSamples()) return;
    }
    if (at >= end) return;
    litTurn_ = (uint8_t)((litTurn_ + 1) % lit_.n);
    if (running_ && laneMuted(lit_.lane)) {
        heldEnds(kLitToken, clock_);
        return;
    }
    litStrike(at < clock_ ? clock_ : at);
}

void Sequencer::process(int frames, uint32_t nowMs) {
#if defined(DBOY_SEQ_CYCLES) && DBOY_SEQ_CYCLES
    struct Block {
        Sequencer& q;
        uint32_t t0;
        explicit Block(Sequencer& s) : q(s), t0(0) {
            if (q.cyc_) {
                q.cur_ = Cycles{};
                t0 = q.cyc_();
            }
        }
        ~Block() {
            if (!q.cyc_) return;
            q.cur_.total = q.cyc_() - t0;
            if (q.cur_.total > q.worst_.total) q.worst_ = q.cur_;
        }
    } block(*this);
#endif
    const uint64_t end = clock_ + (uint64_t)frames;
    soundsLanded_ = false;
    lastMs_ = nowMs;
    if (running_ && cuts_.waits()) thinWork();   // never in PLAY's own block
    if (tp_.live.waiting()) playLive(frames);   // before the steps: a tap and a step on one sample keep that order
    tp_.due.take(tp_.landings);
    if (tp_.due.waiting()) {
        if (tp_.staysOpen) openFlips();
        tempEarly(end);
    }
    if (tp_.knobs.n && rowOn_ && (performers_.knobs().leaping() || tp_.pstep == 0)) knobsLeap(end);
    if (performers_.gliding()) {
        performers_.glide(clock_);
        moved();
    }
    if (performers_.knobs().gliding() && running_) knobsGlide(frames);
    const bool over = running_ && tp_.playGen != gen_;
    if (over) {
        dropStarts();
        running_ = false;
        ending_ = false;
        songGone();
        land(0, 0, true);   // what waited for this run's bar line lands before the new run
        if (rowOn_ || tp_.knobs.n) rowHome(0);
    }
    if (!tp_.playing) {
        readTempo(false);
        tp_.extSteps = 0;
        if (running_) {
            dropStarts();
            running_ = false;
            ending_ = false;
            tp_.shownStep = -1;
            rings_ = true;
        }
        songGone();
        land(0, 0, true);
        // after what the hand had posted: a mute flipped by hand stays
        if (rowOn_ || tp_.knobs.n || tp_.songKit.on) rowStops();
        if (performers_.gliding()) {
            performers_.glidesEnd();
            moved();
        }
        tp_.energy = ground().rest;
        if (!cuts_.waits()) cuts_.allAgain();
        thinWork();
        if (lit_.n) litTurns(end, false);
        deliver(end, nowMs);
        clock_ = end;
        return;
    }
    if (!running_) {
        running_ = true;
        thin_.clear();
        cuts_.allAgain();
        ending_ = false;
        gen_ = tp_.playGen;
        songGone();
        runSeed_ = seed_;   // a reseed during a run waits for the next PLAY
        rowBegins(over);   // before the tempo is read: the row's first Ground is the one that plays
        if (!rowOn_) rowKit(0, 0);   // the last song's may still ring
        if (tp_.startAt >= 0) rowGoTo();
        readTempo(false);
        ramp_.reset();
        energy_ = ground().rest;
        ticks_.start((uint32_t)(tp_.gstep + 1), (double)clock_, stepSamples(), swing());
        lineKey_ = kNoLine;
        clockBpm_ = bpm();
        clockSwing_ = swing();
        worlds_.newAnchor();
        worlds_.start(core::tickOf((uint32_t)(tp_.gstep + 1), 0));
        handsAtPlay();
        memset(ghost_, 0, sizeof(ghost_));
        harm_.start(core::tickOf((uint32_t)(tp_.gstep + 1), 0), runSeed_);
        early_ = 0;
        seatGround_ = 0xff;
        turnAt_ = ~0u;
        heardEarly_ = heardNow_ = 0;
        groundPass_ = rowOn_ ? row_.pass : 0;
        if (ring_) ring_->restart();
        held_ = 0;
        memset(replayFrom_, 0, sizeof(replayFrom_));
    }
    if (tp_.reseat) {
        seatNow(tp_.reseat);
        tp_.reseat = 0;
    }
    if (tp_.reread) rereadNext(nowMs);   // its next step may start before its line
    const int32_t stepBefore = tp_.gstep;
    const double endAt = up(end);
    for (;;) {
        const uint32_t next = (uint32_t)(tp_.gstep + 1);
        if (!tp_.clockExt && (clockBpm_ != bpm() || clockSwing_ != swing()) && next >= ticks_.anchorStep()) {
            // a tempo or swing edit takes hold at the next step; what is queued from there on moves with it
            ticks_.setTempoAt(next, stepSamples(), swing());
            lineKey_ = kNoLine;
            clockBpm_ = bpm();
            clockSwing_ = swing();
            retime(posOf(core::tickOf(next, 0)));
        }
        const double at = ticks_.sampleOfStep(next);
        if (ending_) {
            if (at < endAt) {
                tp_.playing = 0;
                tp_.songPlaying = 0;
                tp_.pstep = 0;
                tp_.gstep = -1;
                tp_.shownStep = -1;
                tp_.songEnds = tp_.songEnds + 1;
                // not a STOP: a strum's last notes still play
                running_ = false;
                ending_ = false;
                for (int i = 0, n = q_.count(); i < n; ++i) q_.at(i).rule = Fixed;
            }
            break;
        }
        // an outside clock: the step falls on this block
        if (tp_.clockExt) {
            if (tp_.extSteps == 0) break;
            tp_.extSteps = (uint16_t)(tp_.extSteps - 1);
            ticks_.start(next, (double)clock_, stepSamples(), 0);
            lineKey_ = kNoLine;
            clockBpm_ = bpm();
            clockSwing_ = 0;
            retime(posOf(core::tickOf(next, 0)));
            step(nowMs);
            continue;
        }
        if (at >= endAt) break;
        step(nowMs);
    }
    const bool stepped = tp_.gstep != stepBefore;
    const bool again = !stepped && again_;
    if (__builtin_expect(again, 0)) rideAgain(nowMs);
    again_ = 0;
    // rideAgain costs as much as a step: the worlds' ticks wait a block
    if (!again && tp_.gstep >= 0 && (uint32_t)tp_.gstep >= worlds_.firstStep())
        worlds_.run(end, frames, stepped, running_, worldTap, this, nowMs);
    if (lit_.n) litTurns(end, stepped);
    deliver(end, nowMs);
    clock_ = end;
}

DBOY_COLD void Sequencer::clockInside(int ticks) {
    const uint32_t next = (uint32_t)(tp_.gstep + 1);
    if (!begun()) return;
    ticks_.start(next, (double)clock_ + ticks * stepSamples() / 6.0, stepSamples(), swing());
    lineKey_ = kNoLine;
    clockBpm_ = bpm();
    clockSwing_ = swing();
    retime(posOf(core::tickOf(next, 0)));
}

// A lane's SPEED with a card that halves (-1) or doubles (1) it: no quarter, no four times
static int withCard(int speed, int card) {
    const int by = (speed == PR_HALF ? -1 : speed == PR_DOUBLE ? 1 : 0) + card;
    return by < 0 ? PR_HALF : by > 0 ? PR_DOUBLE : PR_NORMAL;
}

DBOY_COLD void Sequencer::seated() {
    inWorlds_ = 0;
    for (int li = 0; li < kLanes; ++li) {
        tp_.seat[li] = seats_.on[li];
        inWorlds_ |= (uint16_t)((seats_.on[li] != 0) << li);
    }
}

DBOY_COLD void Sequencer::seatNow(uint32_t lanes) {
    if (seatGround_ >= kGrounds) return;   // the next step takes them all
    for (uint32_t m = lanes & ((1u << kLanes) - 1u); m; m &= m - 1) {
        const int li = __builtin_ctz(m);
        const LaneHead& h = pj_.grounds[seatGround_].lanes[li];
        seats_.on[li] = coming_.on[li] = seatOf(h);
        seats_.channel[li] = coming_.channel[li] = h.channel;
        turns_ &= (uint16_t) ~(1u << li);
    }
    if (tp_.seatsSet) tp_.seatsSet = (uint16_t)(kSeatsSet | turns_);
    seated();
}

// The lanes that go into or out of a World on this line or, shortly before it, on the next bar line
inline void Sequencer::seat(uint32_t g, int ps) {
    const int in = ps % cap::kStepsPerBar;
    if (__builtin_expect(
            in != 0 && tp_.pat == seatGround_ && (in < cap::kStepsPerBar - worlds_.settles() || turnAt_ != ~0u), 1))
        return;
    seatLine(g, in);
}
DBOY_COLD void Sequencer::seatLine(uint32_t g, int in) {
    if (in == 0) tp_.breakOut = tp_.breakWant;
    const LaneHead* const lanes = ground().lanes;
    const auto read = [&](Seats& to) {
        uint32_t other = 0;
        for (int li = 0; li < kLanes; ++li) {
            const uint8_t on = seatOf(lanes[li]);
            other |= (uint32_t)(on != seats_.on[li]) << li;
            to.on[li] = on;
            to.channel[li] = lanes[li].channel;
        }
        return (uint16_t)other;
    };
    if (in == 0 || tp_.pat != seatGround_) {
        if (tp_.pat == seatGround_ && turnAt_ == core::tickOf(g, 0)) seats_ = coming_;
        else read(seats_);
        seated();
        seatGround_ = tp_.pat;
        turnAt_ = ~0u;
        turns_ = 0;
        tp_.seatsSet = 0;
    }
    // once a line, and not again when a QUANTIZE turned down moves the place: hits for it are out
    if (in < cap::kStepsPerBar - worlds_.settles()) return;
    // a hand is still picking lanes: they turn on the line after it lets go
    if (tp_.seatsHeld) {
        coming_ = seats_;
        turns_ = 0;
    } else turns_ = read(coming_);   // on a FILL's fullest step, so in one pass
    turnAt_ = core::tickOf(g + (uint32_t)(cap::kStepsPerBar - in), 0);
    tp_.seatsSet = (uint16_t)(kSeatsSet | turns_);
}

void Sequencer::step(uint32_t nowMs) {
    SEQ_SPAN(step, nStep);
    tp_.gstep = tp_.gstep + 1;
    const uint32_t g = (uint32_t)tp_.gstep;
    const core::Tick tick = core::tickOf(g, 0);
    const core::TickPos at = posOf(tick);
    line_ = at;
    const int ps = tp_.pstep;
    // before the landings: a card landing here counts its steps from the next
    cardsStep(tick, (uint32_t)ps);
    land(tick, (uint32_t)ps, false);   // before the step is read: a change on this line plays from it
    if (songDue_) songLand(tick);   // after the hand's, which were for the old song
    if (rowOn_) rowStep(tick, (uint32_t)ps);   // last: on one line, the row wins over the hand
    if (tp_.cards.replays | held_) replayStep(g);
    energize(tick, (uint32_t)ps);
    harm_.step(tick, ps);   // after land(): a Ground that landed on this line starts its progression
    tp_.shownPass = (uint8_t)(groundPass_ & 1u);
    tp_.shownStep = (int16_t)ps;
    if (ring_) ring_->mark(tp_.gstep, ps, tp_.pat);
    cuts_.step(tp_.pat);
    heardLanes_ = 0;
    static_assert(kLanes <= 32, "heardLanes_ is a lane mask");
    for (int s = 0; s < cap::kWorldSlots; ++s)
        if (ground().worlds[s].hear < kLanes) heardLanes_ |= 1u << ground().worlds[s].hear;
    heardLanes_ &= ~finds_;
    heardNow_ = heardEarly_;
    heardEarly_ = 0;
    askRide(tick);
    seat(g, ps);
    stepLanes(g, at, ps, (1u << kLanes) - 1u, nowMs);
    tp_.pstep = (uint16_t)(ps + 1);
    if (turnsAt(tp_.pstep)) rowTurns();
    else if (wraps(tp_.pstep) && !patternEnd()) ending_ = true;
    if (tp_.draft.on) tp_.draft.at = tp_.pstep;
    readTempo(true);
}

// The lanes in `only` read what they play on the line `at`, and what of the next line starts before it
__attribute__((noinline))  // rideAgain reads a line a second time
void Sequencer::stepLanes(uint32_t g, core::TickPos at, int ps, uint32_t only, uint32_t nowMs) {
    const core::Tick tick = core::tickOf(g, 0);
    const int nextPs = placeAfter(ps);
    const Ground& gr = ground();
    gr_ = &gr;
    const bool fill = energy_ >= EN_LIFT;
    peak_ = energy_ < EN_PEAK ? kBelowPeak : gr.rest < EN_PEAK ? kFillPeak : kRestPeak;
    uint32_t follow = 0;
    int lean = 0, accent = 0;
    for (int li = 0; li < kLanes; ++li) {
        follow |= (uint32_t)(gr.lanes[li].under == SRC_FOLLOW) << li;
        lean |= gr.lanes[li].lean;
        accent |= gr.lanes[li].accent;
    }
    leans_ = (lean | accent) != 0;
    const uint32_t inWorlds = inWorlds_;
    if (follow | followLanes_) findFollowers(follow);
    follow &= ~inWorlds;
    dice_ = g;
    if (ps % cap::kStepsPerBar == 0)   // a muted lane's too: unmuted inside the bar it plays on at once
        for (int li = 0; li < kLanes; ++li)
            if ((only >> li & 1) && gr.lanes[li].under == SRC_PHRASE) latchPhrase(li);
    const uint32_t cardLanes = tp_.cards.carded;
    // its first step in or out of a World is not read ahead
    const uint16_t turning = (ps + 1) % cap::kStepsPerBar == 0 ? turns_ : (uint16_t)0;
    for (int li = 0; li < kLanes; ++li) {
        if (!(only >> li & 1)) continue;
        const int len = gr.lanes[li].len;
        const int mode = sliceMode(li);
        const bool syncing = mode == SLICE_SYNC;
        const uint8_t part = (uint8_t)li;
        bool playedEarly = false;
        if (early_) {
            const uint16_t bit = (uint16_t)(1u << li);
            playedEarly = (early_ & bit) != 0;
            early_ &= (uint16_t)~bit;
        }
        if (follow >> li & 1) continue;
        if (laneMuted(li) || len == 0) {
            if (syncing) sink_.sliceCut(part, li);
            else if (len > 0 && ownRate(gr.lanes[li]) == PR_NORMAL && app::stepPlays(gr, li, ps % len, fill))
                probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted);
            continue;
        }
        if (held_ >> li & 1) {
            replayLane(li, (uint32_t)ps, nextPs, at, playedEarly, nowMs);
            continue;
        }
        const int clock = ps % len;
        int i = clock;
        ghost_[li] &= ~(1ull << i);
        const LaneHead& h = gr.lanes[li];
        const auto ahead = [&] { return turning >> li & 1 ? -1 : nextPs; };
        const bool over = inWorlds >> li & 1;
        if (over || h.under == SRC_PHRASE) {
            if (over && (h.combine != COMB_BOTH || h.under == SRC_FOLLOW)) continue;
            if (h.under == SRC_PHRASE) {
                phraseLane(li, len, (uint32_t)ps, ahead(), at, mode, playedEarly, nowMs);
                continue;
            }
        }
        if (syncing) {
            syncLane(li, nowMs, i);
            continue;
        }
        const bool carded = cardLanes >> li & 1;
        if (const int speed = ownRate(h); __builtin_expect(speed != PR_NORMAL, 0)) {
            if (const int rate = withCard(speed, carded ? tp_.cards.rate[li] : 0); rate != PR_NORMAL) {
                speedLane(li, len, rate, ahead(), at, mode, playedEarly, fill, carded, nowMs);
                continue;
            }
        } else if (carded && tp_.cards.rate[li]) {
            ratedStep(li, len, mode, at, (uint32_t)ps, fill, nowMs);
            continue;
        }
        // the content is the step named; the place stays the clock's
        if (__builtin_expect(rideOf(h), 0)) i = ridden(li, (uint32_t)ps, 0, nullptr);
        if (!playedEarly && app::stepPlays(gr, li, i, fill) && !(carded && cardMasked(li, (uint32_t)ps, tick))) {
            const StepCore& sc = stepAt(gr, li, i);
            const int micro = sc.micro > 0 ? sc.micro : 0;
            // a negative offset not read ahead plays on the line
            if (passes(li, sc.cond, (uint32_t)ps, at, micro) &&
                !(__builtin_expect(h.rests, 0) && thinSilences(li, i, sc, at, micro)))
                playStep(li, i, mode, at, micro, (uint32_t)ps, nowMs);
        }
        if (heardNow_) heardNow_ &= ~(1u << li);
        if (nextPs < 0 || (turning >> li & 1)) continue;
        int j = nextPs == 0 || clock + 1 >= len ? 0 : clock + 1;
        if (__builtin_expect(rideOf(h), 0)) j = ridden(li, (uint32_t)nextPs, 1, nullptr);
        const StepCore& sj = stepAt(gr, li, j);
        const int early = sj.micro;
        // masked by a card: traced on its own line
        if (early >= 0 && (!lean || early + earliestLean(li) >= 0)) {
            if ((heardLanes_ >> li & 1) &&
                !(carded && (tp_.cards.mask[li] >> ((uint32_t)(ps + 1) % cap::kStepsPerBar) & 1)))
                hearAhead(li, j, (uint32_t)ps + 1, at + kPosPerStep + (core::TickPos)early * core::kPosPerTick, g + 1,
                          fill);
            continue;
        }
        readEarly(li, j, mode, at + kPosPerStep, early, (uint32_t)ps + 1, g, fill, carded, nowMs);
    }
}

void Sequencer::energize(core::Tick t, uint32_t place) {
    const uint8_t was = energy_;
    energy_ = ramp_.step(place, tp_.fillLanded, ground().rest);
    tp_.energy = energy_;
    if (energy_ != was) {
        const uint32_t v = energy_ * 65535u / EN_PEAK;
        probe(ProbeKind::Energy, t, energy_, (int)(v >> 8), (int)(v & 0xff));
    }
}

DBOY_COLD bool Sequencer::lastHitOfBar(int li, uint32_t place, bool lift) const {
    const int len = laneLen(li);
    // the world decides what the bar still holds: its last step rolls
    if (rideOf(head(li))) return (place + 1) % cap::kStepsPerBar == 0;
    for (uint32_t p = place + 1; p % cap::kStepsPerBar != 0 && p < (uint32_t)groundLen(); ++p) {
        const int i = (int)(p % (uint32_t)len);
        const StepCore& sc = core(li, i);
        if (stepPlays(li, i, lift) && !belowWindow(sc, energy_) && !aboveWindow(sc, energy_) &&
            condPlays(sc.cond, energy_) && !thinned(li, i, sc))
            return false;
    }
    return true;
}

// FIRST and A of B; any other condition passes here.
static bool passPlays(uint8_t cond, uint32_t pass) {
    if (cond == COND_FIRST) return pass == 0;
    if (cond < kCondAofB) return true;
    const uint32_t b = (uint32_t)condB(cond);
    return pass % b == (uint32_t)(condA(cond) - 1);
}

void Sequencer::findFollowers(uint32_t lanes) {
    const Ground& g = ground();
    followLanes_ = lanes;
    memset(followers_, 0, sizeof(followers_));
    memset(followersAt_, 0, sizeof(followersAt_));
    for (const bool after : {false, true}) {
        const uint8_t* const in = after && turnAt_ != ~0u ? coming_.on : seats_.on;
        for (uint32_t fl = lanes; fl; fl &= fl - 1) {
            const int f = __builtin_ctz(fl), t = in[f] ? -1 : echoes(g, f, [&](int l) { return in[l] != 0; });
            if (t < 0) continue;
            followersAt_[after][t] |= (uint16_t)(1u << f);
            followers_[t] |= (uint16_t)(1u << f);
        }
    }
}

DBOY_COLD __attribute__((noinline)) int Sequencer::earliestLean(int li) const {
    int early = head(li).lean < 0 ? head(li).lean : 0;
    for (uint32_t fl = followers_[li]; fl; fl &= fl - 1)
        if (const int l = head(__builtin_ctz(fl)).lean; l < early) early = l;
    return early;
}

DBOY_COLD __attribute__((noinline)) core::TickPos Sequencer::leantBy(int li, core::TickPos at) const {
    const int64_t l = (int64_t)head(li).lean * core::kPosPerTick;
    if (l >= 0) return (core::TickPos)l;
    if ((tp_.cards.carded >> li & 1) && tp_.cards.rate[li] && ownRate(head(li)) == PR_NORMAL) return 0;
    return noSooner((int64_t)at + l) - at;
}

DBOY_COLD __attribute__((noinline)) void Sequencer::pushLeaning(const Ev& src, core::TickPos at) {
    Ev e = src;
    if (const core::TickPos by = leantBy(e.note.lane, at)) {
        e.pos += by;
        if (e.pos < e.from) e.from = e.pos;
        e.at = timeOf(e);
    }
    if (head(e.note.lane).lean) e.ghost |= kLights;   // flash left it dark
    // the trace, PRINT and the worlds keep the hit's own velocity
    if (const int a = head(e.note.lane).accent; a && e.start && !e.fx)
        e.note.vel01 = accented(a, core::stepOf(core::tickAt(at) + cap::kTicksPerStep / 2), e.note.vel01);
    push(e);
}

DBOY_COLD __attribute__((noinline)) void Sequencer::toTonic(int li, int* notes, int n) const {
    const int t = smpTonic(li);
    for (int k = 0; k < n; ++k) notes[k] -= t;
}

// A chord on a KEY lane, stacked from where its single note would go. Returns the position to stack it on and, in the
// low kAboveBits, the semitones every note moves by: one number, to keep `above` in a register.
DBOY_COLD __attribute__((noinline)) int Sequencer::keyChord(int li, const LaneHead& lane, int note, uint8_t marks,
                                                            core::Tick t) {
    const lens::Stacked on = lens::stackedOn(harm_.moved(li, lane, Follow::Key, note, marks, t), pj_.scale);
    return (on.degree - lane.base) * (1 << kAboveBits) + on.above;
}

// Sets the first note's NoteStart::toRoot (before STRAY and the tonic, which move the root with it). A sound that is a
// chord takes the step's own (takesChord) as one more of its `ns` locks; returns how many there are.
DBOY_COLD __attribute__((noinline)) int Sequencer::chordStep(NoteStart& first, int li, Follow f, bool scale, int notch,
                                                             int above, core::Tick t, const int* notes, int n, Lock* sl,
                                                             int ns) {
    const bool smp = laneSampler(li);
    const auto heard = [&](int k) { return scale ? scaled(notes[k]) : notes[k]; };
    const int root = heard(harm_.rootAmong(head(li), f, smp, notch, above, t, notes, n, moves(li)));
    first.toRoot = root == heard(0) ? NoteStart::kChordRoot : (int8_t)(root - heard(0));
    const Sound& s = pj_.sounds[li];
    const engines::ChordKnob* const knob = ns < kLocksPerStep ? takesChord(s, sl, ns) : nullptr;
    if (!knob) return ns;
    uint32_t classes = 0;
    for (int k = 0; k < n; ++k) classes |= 1u << (((heard(k) - root) % 12 + 12) % 12);
    const int now = s.params[knob->param], own = knob->forStep(now, classes);
    if (own == now) return ns;
    sl[ns] = Lock{knob->param, 0, (int16_t)own};
    return ns + 1;
}

DBOY_COLD void Sequencer::echoNote(const Ev& src, int target, int raw, core::TickPos at) {
    for (uint32_t fl = followersAt_[core::tickAt(at) >= turnAt_][target]; fl; fl &= fl - 1) {
        const int f = __builtin_ctz(fl);
        if (laneMuted(f)) continue;
        Ev e = src;
        const bool smp = laneSampler(f);
        int pitch = raw - rootOf(target) + rootOf(f);
        if (!smp && lensOf(f) != Follow::Free) pitch = scaled(pitch);   // but OWN NOTES, which nothing fits
        e.note.part = (uint8_t)f;
        e.note.lane = (uint8_t)f;
        e.note.pitch = (int8_t)clampi(pitch, smp ? -48 : 0, smp ? 48 : 127);
        e.note.sampler = smp ? 1 : 0;
        e.note.slice = -1;
        e.note.sliceRev = 0;
        e.note.ahead = NoteStart::kNoAhead;   // the target's locks name its engine's parameters, not f's
        e.ghost = 0;
        pushLeant(e, at);
    }
}

DBOY_COLD void Sequencer::hitFollowers(int li, const HitInfo& h, uint32_t nowMs) {
    for (uint32_t fl = followersAt_[h.t >= turnAt_][li]; fl; fl &= fl - 1) {
        const int l = __builtin_ctz(fl);
        if (laneMuted(l)) {
            probe(ProbeKind::Silenced, h.t, l, kFollowOrigin, (int)Why::Muted);
            continue;
        }
        probe(ProbeKind::Hit, h.t, l, kFollowOrigin, h.vel);
        flash(l, nowMs);
        counted(l);
        if (ring_) ring_->keep(l, h.t, h.ground, h.note, h.vel, h.gate, kNoStep, 1, true);
        if (heardLanes_ >> l & 1) hear(l, h.t, h.vel, h.value, h.rank, h.from);
    }
}

bool Sequencer::condPasses(int li, uint8_t cond, uint32_t place, core::TickPos line, int micro) {
    if (passPlays(cond, lanePass(li, place))) return true;
    probe(ProbeKind::Silenced, core::tickAt(line + (core::TickPos)((int64_t)micro * (int64_t)core::kPosPerTick)), li,
          kStepOrigin, (int)Why::Condition);
    return false;
}

// Lane li's next step j, starting before its line (micro < 0). Its dice are its own step's; its line must skip it.
DBOY_COLD void Sequencer::readEarly(int li, int j, int mode, core::TickPos line, int micro, uint32_t place, uint32_t g,
                                    bool fill, bool carded, uint32_t nowMs) {
    if (!stepPlays(li, j, fill) || (carded && cardMasked(li, place, core::tickOf(g, 0)))) return;
    if (!passes(li, stepAt(*gr_, li, j).cond, place, line, micro) ||
        thinSilences(li, j, stepAt(*gr_, li, j), line, micro))
        return;
    dice_ = g + 1;
    playStep(li, j, mode, line, micro, place, nowMs);
    dice_ = g;
    early_ |= (uint16_t)(1u << li);
}

// Lanes the main loop rewrote: a next step that now starts before its line is read here, on its tick or, if that has
// gone, at once. The conditions are stepLanes()'s.
DBOY_COLD void Sequencer::rereadNext(uint32_t nowMs) {
    const uint16_t lanes = tp_.reread;
    tp_.reread = 0;
    if (!running_ || tp_.gstep < 0 || tp_.clockExt) return;
    const int ps = tp_.pstep - 1;
    const int nextPs = placeAfter(ps);
    if (ps < 0 || nextPs < 0) return;
    const uint32_t g = (uint32_t)tp_.gstep;
    const core::TickPos next = posOf(core::tickOf(g + 1, 0));
    const Ground& gr = ground();
    gr_ = &gr;
    const bool fill = energy_ >= EN_LIFT;
    for (int li = 0; li < kLanes; ++li) {
        if (!((lanes & ~held_) >> li & 1) || (early_ >> li & 1)) continue;
        const int len = gr.lanes[li].len;
        if (len == 0 || playedBy(li, gr.lanes[li]) == SRC_FOLLOW || laneMuted(li)) continue;
        const LaneHead& h = head(li);
        if (h.under == SRC_PHRASE) continue;   // UNDO marks every lane: a phrase's hits aren't the lane's own steps
        if ((inWorlds_ >> li & 1) && h.combine != COMB_BOTH) continue;
        if (nextPs % cap::kStepsPerBar == 0 && (turns_ >> li & 1)) continue;
        const int mode = sliceMode(li);
        if (mode == SLICE_SYNC) continue;
        const bool carded = tp_.cards.carded >> li & 1;
        if (ownRate(h) != PR_NORMAL || (carded && tp_.cards.rate[li])) continue;
        const int i = ps % len;
        int j = nextPs == 0 || i + 1 >= len ? 0 : i + 1;
        if (rideOf(h)) j = ridden(li, (uint32_t)nextPs, 1, nullptr);
        const int micro = stepAt(gr, li, j).micro;
        if (micro + earliest(li) < 0) readEarly(li, j, mode, next, micro, (uint32_t)ps + 1, g, fill, carded, nowMs);
    }
}

// The body of a step that sounds. kPhrase: a phrase's step `sc` on lane step i, without locks, `span` long, as chord
// `chord`; or a hit played again (kAgain), with the locks of step i (kNoStep: none). Inline in both, so the lane path
// pays nothing for phrases.
template <bool kPhrase>
__attribute__((always_inline)) inline void Sequencer::play(int li, int i, const StepCore& sc, int mode,
                                                           core::TickPos line, int micro, uint32_t place,
                                                           core::TickPos span, int chord, uint32_t nowMs) {
    const core::TickPos at = micro ? line + (core::TickPos)((int64_t)micro * (int64_t)core::kPosPerTick) : line;
    const core::Tick tick = core::tickAt(at);
    const LaneHead& lane = gr_->lanes[li];
    const int pat = tp_.pat;
    const uint8_t part = (uint8_t)li;
    const bool sliced = mode != SLICE_OFF;
    // A step read early is judged at this line's Energy.
    const int energy = energy_;
    if (!playsAtAnyEnergy(sc)) {
        if (belowWindow(sc, energy) || aboveWindow(sc, energy)) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin,
                  (int)(belowWindow(sc, energy) ? Why::BelowEnergy : Why::AboveEnergy));
            return;
        }
        if (!condPlays(sc.cond, energy)) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Condition);
            return;
        }
    }
    Lock all[kLocksPerStep];
    int nAll = 0;
    StepRead st;
    const bool again = kPhrase && (chord == kAgain || chord == kAgainThere);
    const bool there = kPhrase && chord != kOwnStep && chord != kAgain;
    if (kPhrase) {
        st = StepRead{stepNote(sc), sc.vel, sc.gate, sc.prob, 0, 0, 0, 0};
        if (chord == kOwnStep) st = stepRead(*gr_, li, i, all, &nAll);
        else if (!again) st.chord = chord;
        else if (i != kNoStep) {
            const StepRead was = stepRead(*gr_, li, i, all, &nAll);
            st.chord = was.chord;
            st.inv = was.inv;
            st.spread = was.spread;
            st.strum = was.strum;
        }
    } else {
        SEQ_SPAN(read, nRead);
        st = stepRead(*gr_, li, i, all, &nAll);
    }
    // A single note's only: a chord or an arpeggio would leave the harmony.
    const int beside = there && st.chord <= 0 &&
            !(lane.arp.mode && gridOf(app::lensOf(lane, pj_.sounds[li].role, laneSampler(li))) == Follow::Chord)
        ? phraseAbove(sc)
        : 0;
    int ratchets = ratchet(again && i != kNoStep ? stepAt(*gr_, li, i) : sc);
    if ((tp_.cards.carded >> li & 1) && tp_.cards.repeat[li] > ratchets) ratchets = tp_.cards.repeat[li];
    if (__builtin_expect(twice_ >> li & 1, 0) && ratchets < kTwice) ratchets = kTwice;
    if (peak_ && !again) {
        const uint8_t resp = lane.energy;
        // chosen by ear
        if (resp & ER_ACCENT) st.vel = st.vel * 5 / 4 < 127 ? st.vel * 5 / 4 : 127;
        if (peak_ == kFillPeak && (resp & ER_RATCHET) && ratchets < kFillRatchets &&
            (!kPhrase                ? lastHitOfBar(li, place, true)
                 : chord == kOwnStep ? lastSpeedHit(li, place, line)
                                     : (place + 1) % cap::kStepsPerBar == 0))
            ratchets = kFillRatchets;
    }
    if (st.prob < 100 && !chance(li, core::purpose::Probability, 0, st.prob, 100)) {
        probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
        return;
    }
    int slice = -1;
    uint8_t sliceRev = 0;
    if (sliced) {
        int sample = laneSample(li);
        for (int k = 0; k < nAll; ++k)
            if (all[k].key == lockKey(PG_SMP, 0)) {
                sample = all[k].value;
                break;
            }
        const SliceMap* m = findSlices(pj_, sample);
        if (m) {
            slice = pickSlice(*m, li, i, i, 0, sliceRev);
            if (m->s[slice].flags & SLICE_MUTED) {
                probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted);
                return;
            }
        }
    }
    flash(li, nowMs);
    counted(li);
    // For PRINT. A roll at another SPEED or RATE isn't a step wide: its hits go in one by one.
    if (ring_) {
        const int ground = pat < kGrounds ? pat : 0;
        if (!kPhrase || span == kPosPerStep || ratchets == 1)
            ring_->keep(li, tick, ground, st.note, st.vel,
                        kPhrase && chord == kOwnStep ? gateOf((int)(span * gateLen(st.gate) / kPosPerStep)) : st.gate,
                        i, ratchets, there, beside);
        else {
            const uint32_t ticks = (uint32_t)(span / core::kPosPerTick), n = (uint32_t)ratchets,
                           len = (uint32_t)(span * gateLen(st.gate) / kPosPerStep);
            for (uint32_t r = 0; r < n; ++r)
                ring_->keep(li, tick + ticks * r / n, ground, st.note, st.vel, gateOf((int)(len / n)), i, 1, there,
                            beside);
        }
    }
    const bool smp = laneSampler(li);
    const Follow lens = app::lensOf(lane, pj_.sounds[li].role, smp), f = gridOf(lens);
    const uint8_t marks = there ? 0 : stepMarks(sc);
    int notes[kMaxChordNotes];
    int nn = 1, notch = st.note, above = beside;
    if (__builtin_expect(!there && st.chord <= 0 && f == Follow::Free, 1)) notes[0] = (smp ? 0 : lane.root) + st.note;
    else if (!there && st.chord <= 0 && !(f == Follow::Chord && lane.arp.mode))
        notes[0] = laneTonic(lane.root, pj_.key) + harm_.heard(li, lane, lens, st.note, marks, core::tickAt(line));
    else {
        if (!there && f == Follow::Key) {
            const int on = keyChord(li, lane, st.note, marks, core::tickAt(line));
            notch = on >> kAboveBits;   // an arithmetic shift: a position below 0 stays below
            above = on & ((1 << kAboveBits) - 1);
        } else if (!there) notch = lens::notchOf(st.note, marks, f, laneHome(lane));
        if (f != Follow::Free) {
            nn = harm_.stepNotes(li, lane, f, notch, st.chord, st.inv, st.spread, harm_.chordAt(core::tickAt(line)),
                                 notes);
            for (int k = 0; above && k < nn; ++k) notes[k] += above;
        } else if (st.chord <= 0) notes[0] = (smp ? 0 : lane.root) + notch + beside;
        else
            nn = chordNotes((smp ? 0 : lane.root) + notch, clampi(st.chord, 0, kChordCount - 1), st.inv, st.spread,
                            notes);
    }
    const bool fits = !(marks & lens::kKept);   // a kept note is moved by no lens
    const bool scale = lens == Follow::InKey && fits && pj_.scale;
    const bool toChord = lens == Follow::ToChord && fits && !moves(li);   // a part that MOVES is fitted already
    if (__builtin_expect(harm_.carries(), 0)) harm_.carryNotes(li, lens, fits, core::tickAt(line), notes, nn);
    const float vel01 = (float)(st.vel / 127.0);
    const int hitVel = clampi((int)(vel01 * 127.0f + 0.5f), 1, 127);
    // once, on its tick; heardNow_: it was heard a step ahead
    if ((heardLanes_ & ~heardNow_) >> li & 1) hearStep(li, tick, st.vel, there ? kNoStep : i, st.note);
    const bool followed = followers_[li] != 0;
    const uint8_t height = __builtin_expect(followed, 0) ? heightAt(li, there ? kNoStep : i, st.note) : (uint8_t)0;
    auto hitAt = [&](core::Tick t) {
        return HitInfo{t,
                       (uint8_t)hitVel,
                       0,
                       height,
                       kStepOrigin,
                       WorldSlots::kFromSteps,
                       (uint8_t)(pat < kGrounds ? pat : 0),
                       (int8_t)st.note,
                       (uint8_t)st.gate,
                       (uint8_t)i};
    };
    Ev e;
    e.lag = 0;
    e.minAt = 0;
    e.base = 0;
    // a step read early places from its own start: OnStep never places a note before `from`
    e.from = at < line ? at : line;
    e.rule = OnStep;
    e.start = true;
    e.handle = -1;
    e.note.part = part;
    e.note.pattern = (uint8_t)pat;
    e.note.lane = (uint8_t)li;
    e.note.vel01 = vel01;
    e.note.slice = (int8_t)slice;
    e.note.sliceRev = sliceRev;
    e.note.rank = 0;
    e.note.value = 0;
    e.fx = 0;
    e.ghost = 0;
    e.side = 0;
    e.notch = 0;
    e.token = 0;
    Lock fxl[kLocksPerStep], sl[kLocksPerStep];
    int nf = 0, ns = 0;
    for (int k = 0; k < nAll; ++k) {
        const Lock& lk = all[k];
        if (lockIsFx(lk.key)) fxl[nf++] = lk;
        else sl[ns++] = lk;
    }
    if (nf) {
        const core::TickPos leant = leans_ ? leantBy(li, at) : 0;
        pushFxLocks(li, part, fxl, nf, noSooner((int64_t)((at < line ? at : line) + leant)), line + span + leant);
    }
    const uint64_t lineAt = lineSample(line);   // read once per step for every lane: step is memory-bound
    // `lag` in samples (a strum's); `pos` and `gate` in musical time, so the tick clock swings them
    auto emit = [&](core::TickPos pos, uint32_t lag, int pitch, uint32_t gate) {
        if (scale) pitch = scaled(pitch);
        // a note a little before a bar line belongs to the chord it rings in
        else if (__builtin_expect(toChord, 0)) pitch = harm_.toChord(pitch, core::tickAt(line));
        e.note.pitch = (int8_t)clampi(pitch, smp ? -48 : 0, smp ? 48 : 127);
        e.note.sampler = smp ? 1 : 0;
        e.note.tick = core::tickAt(pos);
        e.pos = pos;
        e.lag = lag;
        e.gate = gate;
        // on the line, timeOf's OnStep rule is down(b) + down(0.5) + lag, and minAt is 0
        e.at = pos == line ? lineAt + e.lag : timeOf(e);
        if (ns) reserve(e, sl, ns);
        pushLeant(e, at);
    };
    const auto strum = [&](int k) { return (uint32_t)(k * st.strum / 1000.0 * sr_ + 0.5); };
    const Arp& arp = lane.arp;
    if (arp.mode > 0) {
        const int count = kArpRates[clampi(arp.rate, 0, kArpRateCount - 1)];
        const core::TickPos sub = span / (core::TickPos)count;   // 24 ticks hold every rate: 1 2 3 4 6 8
        int seq[kMaxArpNotes];
        uint32_t k = 0;
        arpSeq(
            notes, nn, arp.mode, clampi(arp.oct, 1, 4), count,
            [&]() { return draw(li, core::purpose::Arp, k++) / 4294967296.0; }, seq);
        if (f != Follow::Free) {
            if (lane.stray)
                for (int n = 0; n < count; ++n)
                    seq[n] = harm_.strayed(li, lane.stray, f, seq[n], core::tickAt(at + n * sub), 0);
            if (smp) toTonic(li, seq, count);
        }
        probe(ProbeKind::Hit, tick, li, kStepOrigin, hitVel);
        if (followed) hitFollowers(li, hitAt(tick), nowMs);
        for (int n = 0; n < count; ++n) {
            emit(at + n * sub, 0, seq[n], (uint32_t)(sub * arp.gate / 100));
            if (followed) echoNote(e, li, seq[n], at);
        }
    } else {
        uint32_t gate = (uint32_t)(span * gateLen(st.gate) / kGatePerStep);
        if (__builtin_expect(nn > 1, 0))
            ns = chordStep(e.note, li, f, scale, notch, above, core::tickAt(line), notes, nn, sl, ns);
        if (f != Follow::Free) {
            if (lane.stray)   // note k on its k-th dice; a ratchet repeats them
                for (int k = 0; k < nn; ++k) notes[k] = harm_.strayed(li, lane.stray, f, notes[k], tick, (uint32_t)k);
            if (smp) toTonic(li, notes, nn);
        }
        if (ratchets == 1) {
            probe(ProbeKind::Hit, tick, li, kStepOrigin, hitVel);
            if (followed) hitFollowers(li, hitAt(tick), nowMs);
            uint32_t lag = 0;
            for (int k = 0;;) {
                emit(at, lag, notes[k], gate);
                if (followed) echoNote(e, li, notes[k], at);
                if (++k >= nn) break;
                e.note.toRoot = NoteStart::kChordOther;
                lag = strum(k);
            }
        } else {   // even hits, none longer than its share (32-bit: no division call)
            const uint32_t sub = (uint32_t)span / (uint32_t)ratchets;
            if (gate > sub) gate = sub;
            const int8_t first = e.note.toRoot;
            for (int r = 0; r < ratchets; ++r) {
                const core::TickPos pos = at + (core::TickPos)(r * sub);
                if (probe_) probe(ProbeKind::Hit, core::tickAt(pos), li, kStepOrigin, hitVel);
                if (followed) hitFollowers(li, hitAt(core::tickAt(pos)), nowMs);
                e.note.toRoot = first;
                uint32_t lag = 0;
                for (int k = 0;;) {
                    emit(pos, lag, notes[k], gate);
                    if (followed) echoNote(e, li, notes[k], at);
                    if (++k >= nn) break;
                    e.note.toRoot = NoteStart::kChordOther;
                    lag = strum(k);
                }
            }
        }
    }
}

DBOY_COLD __attribute__((noinline)) bool Sequencer::thinWorld(int li, int gi, int s, const worlds::TimedHit& h,
                                                              core::Tick at, int place, bool home) {
    const Ground& g = pj_.grounds[gi];
    if (!home)
        thin_.heard(
            li, h.vel, (uint32_t)place,
            (uint32_t)(gi + 1) << 24 | (uint32_t)g.worlds[s].type << 8 | (uint32_t)h.channel << 1 | (uint32_t)s);
    if (!thin_.rests(li, g.lanes[li].rests, h.vel, (uint32_t)place)) return false;
    if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::Thinned);
    return true;
}

// One cut a block while playing; stopped, all in turn
DBOY_COLD __attribute__((noinline)) void Sequencer::thinWork() {
    const int li = cuts_.due();
    const Ground& g = pj_.grounds[tp_.pat];
    if (!tp_.playing && g.lanes[li].under == SRC_PHRASE) latchPhrase(li);
    cuts_.work(g, tp_.pat, li, g.lanes[li].under == SRC_PHRASE ? phraseFor(li) : nullptr);
}

DBOY_COLD __attribute__((noinline)) bool Sequencer::thinSilences(int li, int i, const StepCore& sc, core::TickPos line,
                                                                 int micro) {
    if (!thinned(li, i, sc)) return false;
    probe(ProbeKind::Silenced, core::tickAt(line + (core::TickPos)((int64_t)micro * (int64_t)core::kPosPerTick)), li,
          kStepOrigin, (int)Why::Thinned);
    return true;
}

// Its conditions have passed; its dice are step dice_'s.
void Sequencer::playStep(int li, int i, int mode, core::TickPos line, int micro, uint32_t place, uint32_t nowMs) {
    play<false>(li, i, stepAt(*gr_, li, i), mode, line, micro, place, kPosPerStep, 0, nowMs);
}

__attribute__((noinline)) void Sequencer::playRead(int li, int i, const StepCore& sc, int mode, core::TickPos line,
                                                   int micro, uint32_t place, core::TickPos span, int chord,
                                                   uint32_t nowMs) {
    play<true>(li, i, sc, mode, line, micro, place, span, chord, nowMs);
}

// ---- Phrases: a SRC_PHRASE lane plays phrase step ROTATE + i, without locks. Its phrase is found on a bar line; a
// table rewritten under it plays silence until the next one. Only BREAK thins it, to the beats.
void Sequencer::latchPhrase(int li) {
    phraseId_[li] = head(li).phrase;
    phraseSlot_[li] = (int8_t)findPhrase(pj_, phraseId_[li]);
    if (tp_.playing && head(li).rests) cuts_.again(li);
}

const Phrase* Sequencer::phraseFor(int li) {
    const int k = phraseSlot_[li];
    if (k < 0 || pj_.phrases[k].id != phraseId_[li] || !phraseId_[li] || !pj_.phrases[k].len) return nullptr;
    return &pj_.phrases[k];
}

__attribute__((noinline)) void Sequencer::phraseLane(int li, int len, uint32_t place, int nextPs, core::TickPos line,
                                                     int mode, bool playedEarly, uint32_t nowMs) {
    const Phrase* ph = phraseFor(li);
    if (!ph) return;
    const int clock = (int)(place % (uint32_t)len);
    int i = clock;
    const LaneHead& h = gr_->lanes[li];
    // at half or double time it reads the plain order
    const bool rides = rideOf(h) && phraseRate(h) == PR_NORMAL;
    if (rides) i = ridden(li, place, 0, ph);
    phraseHits(li, *ph, i, place, line, mode, playedEarly ? 1 : 0, nowMs);
    // The next lane step's first hit, unless a bar line changes the phrase first.
    if (nextPs < 0 || ((place + 1) % cap::kStepsPerBar == 0 && head(li).phrase != phraseId_[li])) return;
    int j = nextPs == 0 || clock + 1 >= len ? 0 : clock + 1;
    if (rides) j = ridden(li, (uint32_t)nextPs, 1, ph);
    phraseHits(li, *ph, j, place + 1, line + kPosPerStep, mode, -1, nowMs);
}

// `early`: 1, its first hit was read by the step before; -1, read only that hit, if it starts before its line.
void Sequencer::phraseHits(int li, const Phrase& ph, int i, uint32_t place, core::TickPos line, int mode, int early,
                           uint32_t nowMs) {
    const LaneHead& h = head(li);
    const uint8_t rate = phraseRate(h);
    if (rate == PR_HALF && (i & 1)) return;
    const int hits = rate == PR_DOUBLE ? 2 : 1;
    const core::TickPos span = rate == PR_HALF ? 2 * kPosPerStep : rate == PR_DOUBLE ? kPosPerStep / 2 : kPosPerStep;
    const int k0 = rate == PR_HALF ? i >> 1 : rate == PR_DOUBLE ? 2 * i : i;
    // on a KEY or CHORD lane, the chord that sounds
    const int chord = ph.kind == (uint8_t)Role::Chord ? 1 : 0;
    for (int s = early > 0 ? 1 : 0; s < (early < 0 ? 1 : hits); ++s) {
        const StepCore& sc = ph.steps[(h.rotate + k0 + s) % ph.len];
        if (!stepOn(sc)) continue;
        int micro = rate == PR_HALF ? sc.micro * 2 : rate == PR_DOUBLE ? sc.micro / 2 : sc.micro;
        if (early < 0 ? micro + earliest(li) >= 0 : (s == 0 && micro < 0)) {
            if (early < 0) continue;
            micro = 0;
        }
        const core::TickPos at = line + (core::TickPos)s * span;
        const core::Tick tick = core::tickAt(at);
        const uint8_t rank = s ? (uint8_t)(cap::kRanks - 1) : metricRank((int)(place % cap::kStepsPerBar));
        if (energy_ == EN_BREAK && rank > 1) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::BelowEnergy);
            continue;
        }
        if ((tp_.cards.carded >> li & 1) && cardMasked(li, place, tick)) continue;
        if (!passes(li, sc.cond, place, at, micro > 0 ? micro : 0)) continue;
        if (h.rests && cuts_.of(*gr_, tp_.pat, li, &ph).rests(phraseScore(sc, i, s))) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Thinned);
            continue;
        }
        if (early < 0) {
            dice_ = dice_ + 1;
            playRead(li, i, sc, mode, at, micro, place, span, chord, nowMs);
            dice_ = dice_ - 1;
            early_ |= (uint16_t)(1u << li);
        } else playRead(li, i, sc, mode, at, micro, place, span, chord, nowMs);
    }
}

// ---- SPEED: a lane's own steps at half or double time (ownPlace, Model.h). Its conditions count its own passes.
__attribute__((noinline)) void Sequencer::speedLane(int li, int len, int rate, int nextPs, core::TickPos line, int mode,
                                                    bool playedEarly, bool fill, bool carded, uint32_t nowMs) {
    const uint32_t gl = (uint32_t)groundLen();
    const core::TickPos span = rate == PR_HALF ? 2 * kPosPerStep : kPosPerStep / 2;
    const uint32_t dice = dice_;
    const auto hits = [&](uint32_t place, uint32_t pass, core::TickPos from, bool ahead) {
        for (int k = !ahead && playedEarly ? 1 : 0; k < (ahead || rate == PR_HALF ? 1 : 2); ++k) {
            OwnPlace o;
            if (!ownPlace((uint8_t)rate, place, pass, gl, k, o)) continue;
            const int i = (int)(o.place % (uint32_t)len);
            if (!app::stepPlays(*gr_, li, i, fill)) continue;
            const StepCore& sc = stepAt(*gr_, li, i);
            int micro = rate == PR_HALF ? sc.micro * 2 : sc.micro / 2;
            if (ahead ? micro + earliest(li) >= 0 : k == 0 && micro < 0) {
                if (ahead) continue;
                micro = 0;
            }
            const core::TickPos at = from + (core::TickPos)k * span;
            if (carded && cardMasked(li, place, core::tickAt(at))) continue;
            if ((sc.cond == COND_FIRST || sc.cond >= kCondAofB) &&
                !passPlays(sc.cond, lanePassOf((uint32_t)len, gl, o.place, o.pass))) {
                probe(ProbeKind::Silenced, core::tickAt(at), li, kStepOrigin, (int)Why::Condition);
                continue;
            }
            dice_ = dice + (ahead ? 1u : 0u) + (k ? kSecondDice : 0u);
            if (!thinSilences(li, i, sc, at, micro)) playRead(li, i, sc, mode, at, micro, place, span, kOwnStep, nowMs);
            if (ahead) early_ |= (uint16_t)(1u << li);
        }
    };
    hits((uint32_t)tp_.pstep, groundPass_, line, false);
    if (nextPs >= 0) hits((uint32_t)nextPs, nextPs ? groundPass_ : passAfter(), line + kPosPerStep, true);
    dice_ = dice;
}

DBOY_COLD __attribute__((noinline)) bool Sequencer::lastSpeedHit(int li, uint32_t place, core::TickPos line) const {
    const uint8_t rate =
        (uint8_t)withCard(ownRate(gr_->lanes[li]), tp_.cards.carded >> li & 1 ? tp_.cards.rate[li] : 0);
    const uint32_t gl = (uint32_t)groundLen(), len = gr_->lanes[li].len;
    const uint32_t pass = !place && tp_.pstep ? passAfter() : groundPass_;
    const bool half = core::tickAt(line) % cap::kTicksPerStep != 0;
    for (uint32_t at = 2 * place + (half ? 2 : 1); at % (2 * cap::kStepsPerBar) != 0 && at < 2 * gl; ++at) {
        OwnPlace o;
        if (!ownPlace(rate, at / 2, pass, gl, (int)(at & 1), o)) continue;
        const int i = (int)(o.place % len);
        const StepCore& sc = stepAt(*gr_, li, i);
        if (app::stepPlays(*gr_, li, i, true) && !belowWindow(sc, energy_) && !aboveWindow(sc, energy_) &&
            condPlays(sc.cond, energy_) && !thinned(li, i, sc))
            return false;
    }
    return true;
}

DBOY_COLD void Sequencer::replayStep(uint32_t g) {
    CardTable& c = tp_.cards;
    if (!ring_) return;
    const uint32_t landed = c.replayLanded;
    c.replayLanded = 0;
    for (int li = 0; li < kLanes; ++li) {
        const uint32_t bit = 1u << li;
        if ((held_ & bit) && (landed & bit || !(c.replays & bit))) {
            ring_->letGo(li);
            held_ &= ~bit;
            replayFrom_[li] = (int32_t)g;
        }
        if (!(c.replays & ~held_ & bit)) continue;
        int bars = c.bars[li];
        const int heard = (int)(g / cap::kStepsPerBar);
        if ((landed & bit) && heard > 0) {
            if (bars > heard) bars = heard;
        } else if ((int32_t)g - replayFrom_[li] < bars * cap::kStepsPerBar) continue;
        if (ring_->hold(li, (int32_t)g, bars, c.mischief[li])) held_ |= bit;
        else replayFrom_[li] = (int32_t)g;
    }
}

DBOY_COLD void Sequencer::replayLane(int li, uint32_t place, int nextPs, core::TickPos line, bool playedEarly,
                                     uint32_t nowMs) {
    const int32_t g = tp_.gstep;
    const int mode = sliceMode(li);
    auto again = [&](int32_t s, bool early, core::TickPos at, uint32_t p) {
        ring_->eachAt(li, ring_->source(li, s), [&](const RingHit& h) {
            StepCore sc = playedStep(h);
            const bool before = sc.micro + earliest(li) < 0;
            if (early ? !before : before && playedEarly) return;
            if (!early && sc.micro < 0) sc.micro = 0;   // the repeat begins here: on the line
            const int from = ringStep(h) != kNoStep && ringGround(h) == tp_.pat && ringStep(h) < gr_->lanes[li].len
                ? ringStep(h)
                : kNoStep;
            if (!ringPosition(h) && from != kNoStep) setStepMarks(sc, stepMarks(stepAt(*gr_, li, from)));
            playRead(li, from, sc, from == kNoStep ? SLICE_OFF : mode, at, sc.micro, p, kPosPerStep,
                     ringPosition(h) ? kAgainThere : kAgain, nowMs);
            if (early) early_ |= (uint16_t)(1u << li);
        });
    };
    again(g, false, line, place);
    if (nextPs < 0) return;
    dice_ = dice_ + 1;
    again(g + 1, true, line + kPosPerStep, place + 1);
    dice_ = dice_ - 1;
}

// A song has left since the last look
DBOY_COLD void Sequencer::songGone() {
    if (drops_ == tp_.drops) return;
    drops_ = tp_.drops;
    tp_.due = core::Landings();
    performers_.drop();
    if (ring_) ring_->restart();
}

DBOY_COLD void Sequencer::landDue(core::Tick t, uint32_t place, bool all) {
    const bool unread = tp_.kit.unread;
    tp_.due.landIf(
        place, all, [&](const core::Landing& l) { return all || !unread || l.kind != core::LandKind::KitSwap; },
        [&](const core::Landing& l) {
            if (l.flags & core::kLandRec) take(t, l);
            else landOne(t, l);
            if (!all && canCallOff(l.kind)) tp_.landedAtMs = lastMs_;
        });
}
#pragma GCC diagnostic push
#pragma GCC diagnostic error "-Wswitch"
DBOY_COLD bool Sequencer::landOne(core::Tick t, const core::Landing& l, bool song) {
    moved();
    // a hand has FILL
    if (song && l.kind == core::LandKind::Fill && !rowFill_ && (l.a == FH_NONE || tp_.fillLanded != FH_NONE))
        return false;
    using K = core::LandKind;
    const auto landed = [&] {
        probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
        return true;
    };
    switch (l.kind) {   // No default: a new kind does not compile until it has a line (the pragma above)
        case K::MuteFlip:
            if (!muteFlipLands(pj_, tp_, l)) return false;
            tp_.landed = tp_.landed + 1;
            return landed();
        case K::MuteSet: return muteSetLands(tp_, l) && landed();
        case K::Fill:
            if (!fillLands(tp_, l)) return false;
            rowFill_ = song && l.a != FH_NONE;   // the hand takes FILL from the song
            return landed();
        case K::TempRelease: tempLand(t, l); return true;
        case K::CardLand:
        case K::CardLift: {
            const bool landed = performers_.cardLand(t, l, lastBarHits_, song);
            if (tp_.cards.drumsLanded) seatNow(tp_.cards.drumsLanded);
            for (uint32_t m = tp_.cards.drumsLanded; m; m &= m - 1) latchPhrase(__builtin_ctz(m));
            tp_.cards.drumsLanded = 0;
            return landed;
        }
        case K::Chord: harm_.tap(t, l); return true;
        case K::KitSwap: kitLand(t, l); return true;
        case K::PhraseNow:
            if (l.a < kLanes) {
                latchPhrase(l.a);
                probe(ProbeKind::Landing, t, (int)l.kind, l.a, 0);
            }
            return true;
    }
    return false;   // a stored kind this build lacks: dropped
}
#pragma GCC diagnostic pop
DBOY_COLD void Sequencer::take(core::Tick t, const core::Landing& l) {
    static_assert(kSubjectFill < 16, "took_ has a bit per subject");
    TakeHit h{};
    core::Landing kept = l;
    if (l.kind == core::LandKind::MuteFlip && l.a < kLanes) {
        kept.kind = core::LandKind::MuteSet;
        h.was = laneMuteSet(pj_, tp_, l.a);   // its own mute; a card silencing the lane besides is the card's change
        h.wasSel = tp_.songMutes >> l.a & 1;
    }
    const int card = landSubject(pj_, l) - kSubjectCards;
    if (card >= 0 && card < kTableSlots) {
        h.was = tp_.cards.idAt((CardSlot)card);
        h.wasSel = tp_.cards.slot((CardSlot)card).sel & ~kSongsCard;
    }
    const uint32_t before = tp_.landed;
    const bool landed = landOne(t, l);
    if (tp_.landed != before) h.landed = tp_.landed;
    if (kept.kind == core::LandKind::MuteSet) kept.v = pj_.sounds[l.a].mute;
    h.round = tp_.songRound;
    if (landed && running_ && tp_.draft.on && rowStores(kept.kind)) {
        const int s = tp_.draft.n - 1;
        const RowSlot& r = tp_.draft.slots[s];
        h.e = RowEvent{(uint8_t)s, 0,
                       (uint16_t)((uint32_t)(r.times - 1) * pj_.grounds[r.ground].bars * cap::kStepsPerBar + tp_.pstep),
                       rowStored(kept)};
    } else if (landed && running_ && rowOn_ && !rowAside_ && row_.slot < pj_.rowLen && rowStores(kept.kind)) {
        h.e = RowEvent{row_.slot, 0, (uint16_t)rowPlace(pj_, row_, tp_.pstep), rowStored(kept)};
        if (const int s = landSubject(pj_, kept); s >= 0) took_ |= (uint16_t)(1u << s);
    } else h.e.slot = TakeHit::kNotInSong;
    tp_.taken.push(h);
}

// ---- The song row (app/Row.h)
DBOY_COLD void Sequencer::rowStart(int slot) {
    rowGoes_ = false;
    rowAside_ = (tp_.songAside = false);
    rowOn_ = tp_.songPlaying && pj_.rowLen > 0;
    if (!rowOn_) {
        harm_.carry(0, 0, 0);
        tp_.songPlaying = 0;
        return;
    }
    const int s = slot >= 0 && slot < pj_.rowLen ? slot : 0;
    rowSeek(row_, s);
    rowEnters_ = true;
    tp_.jumpTo = -1;
    tp_.songRound = (uint8_t)(tp_.songRound + 1);
    took_ = 0;
    tp_.playRow = row_.slot;
    tp_.repLeft = pj_.row[s].times;
    if (tp_.pat != pj_.row[s].ground) {
        tp_.pat = pj_.row[s].ground;
        tp_.patChanges = tp_.patChanges + 1;
    }
    tp_.nextPat = -1;
}
// `over`: a leader started again under the run before: what the player picked for its next bar line or wrap comes with
// this first step.
DBOY_COLD void Sequencer::rowBegins(bool over) {
    if (!over) tp_.rowNext = RowNext::None;
    const int8_t queued = over ? tp_.nextPat : (int8_t)-1;
    rowStart(over && tp_.jumpTo >= 0 ? tp_.jumpTo : tp_.startRow);
    if (queued >= 0 && rowOn_) tp_.nextPat = queued;
    else if (queued >= 0) {
        tp_.pat = (uint8_t)queued;
        tp_.nextPat = -1;
        tp_.patChanges = tp_.patChanges + 1;
    }
    if (tp_.rowNext != RowNext::None) rowTurns();
}
DBOY_COLD void Sequencer::rowGoTo() {
    uint32_t place = 0;
    const bool there = rowOn_ && rowLocate(pj_, (uint32_t)tp_.startAt, row_, place);
    tp_.startAt = -1;
    if (!there) return;
    tp_.pstep = (uint16_t)place;
    tp_.playRow = row_.slot;
    tp_.repLeft = (uint8_t)(pj_.row[row_.slot].times - row_.pass);
    if (tp_.pat != pj_.row[row_.slot].ground) {
        tp_.pat = pj_.row[row_.slot].ground;
        tp_.patChanges = tp_.patChanges + 1;
    }
}
// The song changes, starts or ends (tp_.rowNext) on the bar line the next step is on
DBOY_COLD void Sequencer::rowTurns() {
    const bool song = tp_.rowNext == RowNext::Song && pj_.rowLen;
    const int at = tp_.rowNextAt;
    const int8_t queued = tp_.nextPat;
    tp_.rowNext = RowNext::None;
    tp_.pstep = 0;
    groundPass_ = 0;
    songDue_ = tp_.song.waits();   // another project: it comes on the line itself, with its sounds
    if (song) {
        tp_.songPlaying = 1;
        rowStart(at);
        tp_.nextPat = queued;
    } else {
        rowGoes_ = rowOn_;
        rowAside_ = (tp_.songAside = false);
        tp_.songPlaying = 0;
        if (at < kGrounds && at != tp_.pat) {
            tp_.pat = (uint8_t)at;
            tp_.patChanges = tp_.patChanges + 1;
        }
    }
    harm_.begins(core::tickOf((uint32_t)(tp_.gstep + 1), 0));
}
bool Sequencer::tookIt(const core::Landing& l) const {
    const int s = landSubject(pj_, l);
    return s >= 0 && (took_ >> s & 1);
}
// The knobs the song moves: not in the block the next line falls in, nor the one before: what is set in a block is
// worked out at the start of the next.
DBOY_COLD void Sequencer::knobsGlide(int frames) {
    const uint32_t step = (uint32_t)tp_.gstep;
    const double in = (double)clock_ - ticks_.sampleOfStep(step), left = ticks_.sampleOfStep(step + 1) - (double)clock_;
    if (left <= (double)(frames * 2)) return;
    performers_.knobs().glide((float)(in / (in + left)), left <= (double)(frames * (SongKnobs::kRound + 2)),
                              performers_);
}
DBOY_COLD void Sequencer::rowStep(core::Tick t, uint32_t place) {
    if (rowGoes_) {
        rowHome(t);
        return;
    }
    carry(t, place);
    if (rowAside_ || rowRests() || row_.slot >= pj_.rowLen) {
        performers_.knobs().rests();
        return;
    }
    const uint8_t knobsMoved = tp_.knobs.moved;
    // a song that came on this bar line: its knob moves follow from the main loop
    const bool moves = tp_.song.settled == tp_.song.landed;
    const TempOverlay::ManyLooks looks(performers_);
    if (rowEnters_ || row_.slot != knobSlot_ || (moves && movesLate_)) {
        const bool fresh = rowEnters_;
        if (fresh) rowEnter(t, rowPlace(pj_, row_, place));
        if (moves) performers_.knobs().enter(row_.slot, fresh || movesLate_, performers_);
        movesLate_ = !moves;
        knobSlot_ = row_.slot;
    }
    // each bar: a kit not ready in time lands on the next
    if (place % cap::kStepsPerBar == 0 && rowKit(t, pj_.row[row_.slot].kit))
        performers_.knobs().replay(row_.slot, performers_);
    if (moves && tp_.knobs.n) performers_.knobs().line(row_.slot, rowPlace(pj_, row_, place), performers_);
    if (tp_.knobs.moved != knobsMoved) soundsLanded_ = true;
    rowDue(pj_, row_, place, [&](const core::Landing& l) {
        if (!tookIt(l)) landOne(t, l, true);
    });
    took_ = 0;
}
// MOVE, for the slot that plays and, in its last bar, for the one after: a World and an early step read past the line
DBOY_COLD void Sequencer::carry(core::Tick t, uint32_t place) {
    const int now = rowAside_ || row_.slot >= pj_.rowLen ? 0 : pj_.row[row_.slot].move;
    const uint32_t len = (uint32_t)groundLen();
    int next = now;
    core::Tick turn = t + 2 * core::kTicksPerBar;
    if (place + cap::kStepsPerBar >= len) {
        const uint32_t left = place < len ? len - place : cap::kStepsPerBar - place % cap::kStepsPerBar;
        turn = t + (core::Tick)left * (core::Tick)cap::kTicksPerStep;
        RowCursor c = row_;
        if (tp_.nextPat >= 0) next = 0;
        else if (tp_.jumpTo >= 0 && tp_.jumpTo < pj_.rowLen) next = pj_.row[tp_.jumpTo].move;
        else next = rowWrap(pj_, c) == kRowEnds ? 0 : pj_.row[c.slot].move;
    }
    harm_.carry(now, next, turn);
}
DBOY_COLD bool Sequencer::rowKit(core::Tick t, uint8_t kit) {
    SongKitLog& k = tp_.songKit;
    // the card has no kit of that name: the player's own sounds
    if (kit >= kSlotKitNamed && kit < kSlotKitNamed + cap::kRowKits && (k.missing >> (kit - kSlotKitNamed) & 1))
        kit = 0;
    if (kit == k.on || (kit && (kit != k.ready || kitPending(tp_.kit)))) return false;
    moved();
    performers_.knobs().kitGoes(performers_);
    if (kit) songKitLand(pj_, tp_, kit);
    else songKitHome(pj_, tp_);
    performers_.drop();
    soundsLanded_ = true;
    probe(ProbeKind::Landing, t, (int)core::LandKind::KitSwap, 0, kit);
    return true;
}
// The song leaves the project as it found it: at STOP, at its end, and before it is entered other than by playing on.
DBOY_COLD void Sequencer::rowLeave(core::Tick t) {
    moved();
    performers_.songGoes(t, lastBarHits_);
    if (rowFill_) landOne(t, core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_NONE, 0, 0}, true);
}
// All but its kit goes home. The last notes ring out on the kit they were struck on, until they die away or a hand
// wants the player's own sounds (playLive, Ui::ownSounds).
DBOY_COLD void Sequencer::rowStops() {
    if (rowOn_ || tp_.knobs.n) {
        rowGoes_ = rowOn_ = false;
        harm_.carry(0, 0, 0);
        rowLeave(0);
    }
    bool rings = rings_;
    for (int i = 0, n = q_.count(); i < n; ++i) rings |= q_.at(i).start;
    if (!rings) rowKit(0, 0);
}
DBOY_COLD void Sequencer::rowHome(core::Tick t) {
    rowGoes_ = rowOn_ = false;
    harm_.carry(0, 0, 0);
    rowLeave(t);
    rowKit(t, 0);
}
// What the old song moved goes home in it first; then the two change places as far as a step can read. No voice stops
// and no echo is cleared.
DBOY_COLD void Sequencer::songLand(core::Tick t) {
    songDue_ = false;
    SongSwapLog& s = tp_.song;
    if (!s.waits() || !s.other) return;
    moved();
    if (lit_.n) {
        lit_.n = 0;
        heldEnds(kLitToken, clock_);
        tp_.rests = 0;
    }
    rowHome(t);
    tempHome(pj_, tp_.temp);
    tempOver(tp_.temp);
    knobsHome(pj_, tp_.knobs, tp_.cards);
    tp_.knobs.n = 0;
    const int to = s.ground < kGrounds ? s.ground : 0;
    s.left = tp_.pat;
    const bool row = s.row;
    s.matches(pj_.loud, s.other->loud);
    songswap::first(pj_, *s.other, to, row, s.need);
    pj_.idle = 0;   // the other song's answer: skip none until the main loop has looked again
    performers_.drop();
    soundsLanded_ = true;
    tp_.nextPat = -1;
    tp_.jumpTo = -1;
    seatGround_ = 0xff;
    turnAt_ = ~0u;
    tp_.pat = (uint8_t)to;   // a song begins on its first Ground, one UNDO brings back on the Ground it left on
    tp_.patChanges = tp_.patChanges + 1;
    tp_.landedAtMs = lastMs_;
    readTempo(false);
    ramp_.reset();
    harm_.begins(t);
    tp_.landed = tp_.landed + 1;
    if (row) {
        tp_.songPlaying = 1;
        rowStart(0);
    }
    probe(ProbeKind::Landing, t, (int)core::kLandKinds, 0, s.posted);
    s.landed = s.posted;
}
// As if the song had played up to `place` steps into the slot: each lane's last mute, the cards still down (covered
// ones too), a FILL still held. A card with a LIFE is not brought back: after a jump its end is unknown.
DBOY_COLD void Sequencer::rowEnter(core::Tick t, uint32_t place) {
    rowEnters_ = false;
    rowLeave(t);
    int mute[kLanes], top[kTableSlots], under[kTableSlots], fill = -1;
    for (int& i : mute) i = -1;
    for (int s = 0; s < kTableSlots; ++s) top[s] = under[s] = -1;
    const int n = rowFirst(pj_, row_.slot, place);
    for (int i = 0; i < n; ++i) {
        const core::Landing& l = pj_.rowEvents[i].what;
        if (pj_.rowEvents[i].step >= rowSlotSteps(pj_, pj_.rowEvents[i].slot)) continue;
        if (l.kind == core::LandKind::MuteSet && l.a < kLanes) mute[l.a] = i;
        else if (l.kind == core::LandKind::Fill) fill = i;
        else if (l.kind == core::LandKind::CardLift && l.a < kTableSlots) {
            const auto is = [&](int e) { return e >= 0 && pj_.rowEvents[e].what.v == l.v; };
            // the card it names: Performers::cardLand
            if (l.v && !is(top[l.a])) {
                if (is(under[l.a])) under[l.a] = -1;
            } else {
                top[l.a] = under[l.a];
                under[l.a] = -1;
            }
        } else if (l.kind == core::LandKind::CardLand) {
            CardDef own;
            const CardDef* d = cardOf(pj_, l.v, own);
            if (!d || d->slot == CardSlot::None || d->life) continue;
            under[(int)d->slot] = top[(int)d->slot];
            top[(int)d->slot] = i;
        }
    }
    const auto lands = [&](int i) {
        if (i >= 0 && !tookIt(pj_.rowEvents[i].what)) landOne(t, pj_.rowEvents[i].what, true);
    };
    for (const int i : mute) lands(i);
    for (int s = 0; s < kTableSlots; ++s) {
        lands(under[s]);
        lands(top[s]);
    }
    if (fill >= 0 && pj_.rowEvents[fill].what.a != FH_NONE) lands(fill);
}
DBOY_COLD int Sequencer::rowAfter() const {
    if (tp_.jumpTo >= 0 && tp_.jumpTo < pj_.rowLen) return pj_.row[tp_.jumpTo].ground;
    RowCursor c = row_;
    return rowWrap(pj_, c);
}

// A kit swap (app/KitSwap.h). A landing whose count is not the last posted is spent (its kit was never staged), but
// must be counted, or the main loop is held waiting.
DBOY_COLD void Sequencer::kitLand(core::Tick t, const core::Landing& l) {
    KitSwapLog& k = tp_.kit;
    if (k.staged && (uint8_t)l.v == k.posted) {
        songKitHome(pj_, tp_);   // a kit by hand is the project's; the song's comes back on the next bar
        const int lane = l.a && l.a <= kLanes ? l.a - 1 : -1;
        // home first: a lane the kit has no sound for keeps its own, not where the song or a GLIDE had it
        if (lane < 0) {
            performers_.glidesEnd();
            performers_.knobs().kitGoes(performers_);
        }
        k.engineLanes = landKit(pj_, tp_, *k.staged, lane);
        performers_.drop();
        soundsLanded_ = true;
        tp_.landed = tp_.landed + 1;
        probe(ProbeKind::Landing, t, (int)l.kind, l.a, l.v & 0xff);
    } else k.engineLanes = 0;
    k.landed = (uint8_t)l.v;   // must follow engineLanes: settleKitSwap reads it once it sees this
}

DBOY_COLD void Sequencer::ratedStep(int li, int len, int mode, core::TickPos at, uint32_t place, bool fill,
                                    uint32_t nowMs) {
    const core::Tick tick = core::tickAt(at);
    if (tp_.cards.rate[li] < 0) {
        if (place & 1) return;
        const int i = (int)((place / 2) % (uint32_t)len);
        if (stepPlays(li, i, fill) && !cardMasked(li, place, tick) && passes(li, core(li, i).cond, place, at, 0) &&
            !thinSilences(li, i, core(li, i), at, 0))
            playStep(li, i, mode, at, 0, place, nowMs);
        return;
    }
    for (int k = 0; k < 2; ++k) {
        const int i = (int)((place * 2 + (uint32_t)k) % (uint32_t)len);
        const int micro = k * cap::kTicksPerStep / 2;
        if (stepPlays(li, i, fill) && !cardMasked(li, place, tick) && passes(li, core(li, i).cond, place, at, micro) &&
            !thinSilences(li, i, core(li, i), at, micro))
            playStep(li, i, mode, at, micro, place, nowMs);
    }
}

// A TEMP release whose line falls inside a block lands at the block's start (at most 0.7 ms early), so the recompose
// that block's notes play from has the values home.

DBOY_COLD void Sequencer::tempLand(core::Tick t, const core::Landing& l) {
    moved();
    if (l.v != tp_.temp.cancelled) sink_.keepSounding(tempSoundsMoved(pj_, tp_.temp));
    if (performers_.tempLand(t, l, clock_, running_ ? stepSamples() * cap::kStepsPerBeat : 0)) worlds_.landShadows(t);
    performers_.tempLanded(l);
}

// What comes in doesn't wait for a line, so neither does the mute of a lane that stays open for it
DBOY_COLD void Sequencer::openFlips() {
    if (!running_ || !tp_.playing || tp_.playGen != gen_ || tp_.gstep < 0) return;
    const core::Tick t = core::tickOf((uint32_t)tp_.gstep, 0);
    tp_.due.landIf(
        0, true,
        [&](const core::Landing& l) { return l.kind == core::LandKind::MuteFlip && (tp_.staysOpen >> l.a & 1) != 0; },
        [&](const core::Landing& l) {
            if (l.flags & core::kLandRec) take(t, l);
            else landOne(t, l);
        });
}

DBOY_COLD void Sequencer::tempEarly(uint64_t end) {
    if (!running_ || !tp_.playing || tp_.playGen != gen_ || tp_.clockExt || ending_ ||
        !tp_.due.has(core::LandKind::TempRelease))
        return;
    const uint32_t next = (uint32_t)(tp_.gstep + 1);
    if (ticks_.sampleOfStep(next) >= (double)end) return;
    const core::Tick t = core::tickOf(next, 0);
    tp_.due.landIf((uint32_t)tp_.pstep, false,
                   [](const core::Landing& l) { return l.kind == core::LandKind::TempRelease; },
                   [&](const core::Landing& l) { tempLand(t, l); });
}

DBOY_COLD void Sequencer::knobsLeap(uint64_t end) {
    if (!running_ || !tp_.playing || tp_.playGen != gen_ || tp_.clockExt || ending_ || rowAside_ || rowGoes_ ||
        rowRests() || row_.slot >= pj_.rowLen)
        return;
    if (ticks_.sampleOfStep((uint32_t)(tp_.gstep + 1)) >= (double)end) return;
    const TempOverlay::ManyLooks looks(performers_);
    performers_.knobs().leap(row_.slot, rowPlace(pj_, row_, tp_.pstep), performers_,
                             [&](uint32_t sounds) { sink_.keepSounding(sounds); });
}

DBOY_COLD int Sequencer::locksAhead(int li, Lock* out) const {
    const int len = laneLen(li);
    if (len <= 0 || laneMuted(li) || laneSampler(li)) return 0;
    OwnPlace o;
    if (!ownPlace(ownRate(head(li)), tp_.pstep, groundPass_, (uint32_t)groundLen(), 0, o)) return 0;
    const int i = (int)(o.place % (uint32_t)len);
    if (!stepPlays(li, i, tp_.energy >= EN_LIFT)) return 0;   // a guess: the last step line's Energy
    Lock all[kLocksPerStep];
    int ns = 0;
    for (int k = 0, n = stepLocks(li, i, all); k < n; ++k)
        if (!lockIsFx(all[k].key)) out[ns++] = all[k];
    return ns;
}

void Sequencer::pushFxLocks(int li, int part, const Lock* locks, int n, core::TickPos here, core::TickPos until) {
    if (n <= 0 || !q_.room(2)) return;   // the pair or neither: a set without its release would hold on
    // `here`: its step's line, or its note when that is earlier; `until`: where the next step starts
    Ev f{};
    f.fx = 1;
    f.pos = f.from = here;
    f.rule = OnStep;
    f.at = timeOf(f);
    f.token = ++fxToken_ ? fxToken_ : ++fxToken_;
    f.note.part = (uint8_t)part;
    f.note.lane = (uint8_t)li;
    f.note.ahead = fxShelf_.reserve(li, locks, n);
    if (f.note.ahead == NoteStart::kNoAhead) {
        ++locksUnkept_;
        return;
    }
    push(f);
    f.fx = 2;
    f.pos = until;
    f.rule = Near;
    f.minAt = f.at + 1;
    f.at = timeOf(f);
    f.note.ahead = NoteStart::kNoAhead;
    push(f);
}

// `d`: which draw of this step. `stepIx`: the step whose locks count; `pos`: picks the slice when none is locked.
DBOY_COLD int Sequencer::pickSlice(const SliceMap& m, int li, int stepIx, int pos, uint32_t d, uint8_t& rev) {
    using namespace core;
    const int locked = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_SLICE), laneSlice(li, SLC_SLICE));
    int k = (locked > 0 ? locked - 1 : pos) % m.count;
    const int pct = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_RANDOM), laneSlice(li, SLC_RANDOM));
    if (pct > 0 && chance(li, purpose::SliceRandom, d, pct, 127))
        k = (int)below(draw(li, purpose::SliceChoice, d), (uint32_t)m.count);
    const int revPct = stepLockValue(li, stepIx, lockKey(PG_SLC, SLC_REVRND), laneSlice(li, SLC_REVRND));
    rev = revPct > 0 && chance(li, purpose::SliceRev, d, revPct, 127) ? 1 : 0;
    return k;
}

// A lane in SYNC: the loop runs on the song's clock, each slice where it falls. The lane's steps still count: their
// locks reach the slices they hold, a locked slice replaces them, PROB can drop them. Aboard a World (RIDE) the loop
// goes where the World says: on a jump the slice under way there starts part-way in, and the old place falls silent.
//
// In steps: a slice this early was cut at the zero crossing before its beat, and counts as that beat's.
static constexpr double kOnTheGrid = 0.05;
// Aboard, when the loop jumps, one this early waits for the line (a drummer pushes a hit by up to 18 ms), or the loop
// would come in past its attack.
static constexpr double kPushed = 0.11;

DBOY_COLD void Sequencer::syncLane(int li, uint32_t nowMs, int laneStep) {
    const SliceMap* m = findSlices(pj_, laneSample(li));
    if (!m || !m->frames) return;
    const int steps = kSliceBeats[clampi(laneSlice(li, SLC_BEATS), 0, kSliceBeatChoices - 1)] * 4;
    int from = tp_.gstep % steps;
    // a slice is this line's from `early` before it to `last` after. `span`: how much of the step plays
    double early = 0.0, span = 1.0, last = 1.0;
    bool jumps = false, back = false;
    const LaneHead& h = gr_->lanes[li];
    const bool rides = rideOf(h) && canRide(h);
    if (rides) {
        const uint16_t* asked = ride_[rideOf(h) - 1];
        const uint32_t a = asked[0];
        const auto goes = [](uint32_t place, uint32_t to, int len) __attribute__((noinline)) {
            return (int)riddenPlace(place, to & worlds::kRideStep, (uint32_t)len);
        };
        rode_ |= (uint16_t)(1u << li);
        laneStep = goes(tp_.shownStep, a, gr_->bars * cap::kStepsPerBar) % h.len;
        back = a & worlds::kRideBack;
        from = goes((uint32_t)tp_.gstep, a, steps);
        const int way = back ? kLoopTurned : 0, next = (from + (back ? steps - 1 : 1)) % steps;
        jumps = loopNext_[li] != from + way;
        // the step begins with the key, so the next one is a jump
        const bool late = loopNext_[li] == kLate;
        if (jumps) sink_.sliceCut((uint8_t)li, li);
        if (a & worlds::kRideTwice) span = 0.5;
        const bool on = !late && !((a & (worlds::kRideTwice | worlds::kRideBack)) | (asked[1] & worlds::kRideBack)) &&
            goes((uint32_t)tp_.gstep + 1, asked[1], steps) == next;
        loopNext_[li] = on || (back && span == 1.0 && !late) ? (int16_t)(next + way) : kNowhere;
        if (jumps || back) early = kPushed;
        last = span + early - (on ? 0.0 : kPushed);
        from += back;
    }
    const core::Tick tick = core::tickOf((uint32_t)tp_.gstep, 0);
    const core::TickPos stepAt = posOf(tick);
    Ev e;
    e.lag = 0;
    e.minAt = 0;
    e.base = 0;
    e.from = stepAt;
    e.rule = OnStep;
    e.start = true;
    e.handle = -1;
    e.fx = 0;
    e.ghost = 0;
    e.side = 0;
    e.notch = 0;
    e.token = 0;
    e.note.rank = 0;
    e.note.value = 0;
    e.note.part = (uint8_t)li;
    e.note.pattern = tp_.pat;
    e.note.lane = (uint8_t)li;
    e.note.sampler = 1;
    // `d`: this candidate's draw in the step. `at` and `len` in steps. `si`: the lane step that owns it
    auto fire = [&](int si, int place, uint32_t d, double at, double len) {
        uint8_t rev = 0;
        const int k = pickSlice(*m, li, si, place, d, rev);
        if (m->s[k].flags & SLICE_MUTED) {
            probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Muted);
            return;
        }
        const StepRead st = stepRead(li, si);
        const Follow grid = gridOf(lensOf(li));
        e.note.pitch = (int8_t)clampi(
            grid == Follow::Free ? st.note : lens::notchOf(st.note, stepMarks(core(li, si)), grid, laneHome(head(li))),
            -48, 48);
        e.note.vel01 = (float)(st.vel / 127.0);
        int ns = 0;
        Lock all[kLocksPerStep], sl[kLocksPerStep];
        // the loop is the lane's: a step cannot play another sample's slices
        for (int i = 0, n = stepLocks(li, si, all); i < n; ++i) {
            const Lock& lk = all[i];
            if (!lockIsFx(lk.key) && lk.key != lockKey(PG_SMP, 0)) sl[ns++] = lk;
        }
        e.note.ahead = NoteStart::kNoAhead;
        if (ns) reserve(e, sl, ns);
        e.note.slice = (int8_t)k;
        e.note.sliceRev = rev;
        if (back) e.note.sliceRev ^= HIT_FLIPPED | HIT_LOOP_BACK;
        e.pos = stepAt + (core::TickPos)(at * (double)kPosPerStep + 0.5);
        e.note.tick = core::tickAt(e.pos);
        e.gate = (uint32_t)(len * (double)kPosPerStep);
        e.at = timeOf(e);
        pushLeant(e, stepAt);   // a loop on the song's clock leans late only: its slices are not known a step ahead
        const int vel = clampi((int)(e.note.vel01 * 127.0f + 0.5f), 1, 127);
        probe(ProbeKind::Hit, e.note.tick, li, kStepOrigin, vel);
        flash(li, nowMs);
        counted(li);
        if (followers_[li]) {
            hitFollowers(
                li,
                HitInfo{e.note.tick, (uint8_t)vel, 0, heightAt(li, si, 0), kStepOrigin, WorldSlots::kFromSteps,
                        (uint8_t)(tp_.pat < kGrounds ? tp_.pat : 0), (int8_t)st.note, (uint8_t)st.gate, (uint8_t)si},
                nowMs);
            echoNote(e, li, e.note.pitch, stepAt);
        }
    };
    const int now = laneStep, after = (laneStep + 1) % laneLen(li);
    const int nowProb = stepRead(li, now).prob;
    const uint8_t sliceKey = lockKey(PG_SLC, SLC_SLICE);
    using core::purpose::Probability;
    const double late = (m->s[0].flags >> kSliceSwing) / 100.0;
    const auto placeOf = [&](int k) {
        double at = k < m->count ? (double)m->s[k].start * steps / m->frames : (double)steps;
        if (late > 0.0) {
            const int even = (int)at & ~1;
            at -= even;
            at = even + (at < 1.0 + late ? at / (1.0 + late) : 1.0 + (at - 1.0 - late) / (1.0 - late));
        }
        return at;
    };
    // a step that plays twice: the same half each time
    for (double turn = 0.0; turn < 1.0; turn += span, jumps = true, early = kPushed, last = span) {
        e.note.sliceAt = 0;
        if (stepLockValue(li, now, sliceKey, 0) > 0) {
            if (nowProb >= 100 || chance(li, Probability, 0, nowProb, 100)) fire(now, 0, 0, turn, span);
            else probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
        }
        double next = placeOf(0);
        for (int k = 0; k < m->count; ++k) {
            const double place = next;
            next = placeOf(k + 1);
            double at = (back ? from - next : place - from) + early;
            if (at < 0.0) at += steps;
            if (at >= steps) at -= steps;
            double len = next - place;
            const bool in = at >= last;
            if (in) {
                len += at - early - steps;
                if (!jumps || len <= early) continue;
                at = early;
            }
            const int own = at - early + kOnTheGrid >= 1.0 ? after : now;
            if (stepLockValue(li, own, sliceKey, 0) > 0) continue;
            const int ownProb = stepRead(li, own).prob;
            if (ownProb < 100 && !chance(li, Probability, (uint32_t)k + 1, ownProb, 100)) {
                probe(ProbeKind::Silenced, tick, li, kStepOrigin, (int)Why::Probability);
                continue;
            }
            // part-way in: where the line is. Backwards from the loop's end that is 256, 0 in a byte: where a turned
            // slice starts
            e.note.sliceAt = in ? (uint8_t)(from * kLoopParts / steps) : (uint8_t)0;
            fire(own, k, (uint32_t)k + 1, turn + (at > early ? at - early : 0.0), len);
        }
    }
    Lock fxl[kLocksPerStep];
    int nf = 0;
    Lock all[kLocksPerStep];
    for (int k = 0, n = stepLocks(li, now, all); k < n; ++k)
        if (lockIsFx(all[k].key)) fxl[nf++] = all[k];
    const core::TickPos leant = leans_ ? leantBy(li, stepAt) : 0;
    pushFxLocks(li, (uint8_t)li, fxl, nf, stepAt + leant, stepAt + kPosPerStep + leant);
}

DBOY_COLD bool Sequencer::patternEnd() {
    tp_.pstep = 0;
    if (rowOn_ && tp_.nextPat < 0) {
        const int slot = row_.slot, pass = row_.pass;
        int next;
        const bool jumped = tp_.jumpTo >= 0 && tp_.jumpTo < pj_.rowLen;
        if (jumped) {
            rowSeek(row_, tp_.jumpTo);
            next = pj_.row[row_.slot].ground;
        } else next = rowWrap(pj_, row_);
        tp_.jumpTo = -1;
        const bool back = rowAside_;
        rowAside_ = (tp_.songAside = false);
        if (next == kRowEnds) return false;
        if (jumped || row_.slot < slot || (row_.slot == slot && row_.pass <= pass)) {
            rowEnters_ = true;
            tp_.songRound = (uint8_t)(tp_.songRound + 1);
        }
        tp_.playRow = row_.slot;
        tp_.repLeft = (uint8_t)(pj_.row[row_.slot].times - row_.pass);
        groundPass_ = back || next != tp_.pat || row_.slot != slot ? 0 : groundPass_ + 1;
        if (next != tp_.pat) {
            tp_.pat = (uint8_t)next;
            tp_.patChanges = tp_.patChanges + 1;
        }
        return true;
    }
    if (rowOn_ && rowFill_)
        landOne(core::tickOf((uint32_t)(tp_.gstep + 1), 0),
                core::Landing{core::LandKind::Fill, core::LandGrid::Step, FH_NONE, 0, 0}, true);
    rowAside_ = (tp_.songAside = rowOn_);
    groundPass_ = tp_.nextPat >= 0 ? 0 : groundPass_ + 1;
    if (tp_.nextPat >= 0) {
        tp_.pat = (uint8_t)tp_.nextPat;
        tp_.nextPat = -1;
        tp_.patChanges = tp_.patChanges + 1;
        tp_.landedAtMs = lastMs_;
    }
    if (tp_.draft.on) draftNext();
    return true;
}
DBOY_COLD void Sequencer::draftNext() {
    SongDraft& d = tp_.draft;
    RowSlot& last = d.slots[d.n - 1];
    if (last.ground == tp_.pat && last.times < lim::kRowTimes.hi) {
        ++last.times;
        return;
    }
    if (d.n == cap::kRowSlots) {
        d.full = 1;
        d.on = 0;
        return;
    }
    performers_.knobs().groundOver(performers_);
    d.slots[d.n] = RowSlot{tp_.pat, 1, 0, 0};
    d.n = (uint8_t)(d.n + 1);   // the slot before its count: the panel draws them
}

// ---- Worlds (app/WorldSlots.h): a placed hit goes to every lane in that slot on its CHANNEL, through the
// Energy threshold on its rank, COMBINE and THIN.

void Sequencer::worldTap(void* ctx, int s, const WorldSlots::Placed& p, uint8_t side, uint32_t nowMs) {
    Sequencer& q = *static_cast<Sequencer*>(ctx);
    q.harm_.worldHit(p.gi, s, p.h.channel, p.at);
    q.tapHit(s, p.gi, p.ps, p.h, p.at, nowMs, side);
}

DBOY_COLD void Sequencer::found(double sample, int vel, int number, int channel, int source) {
    if (!running_ || tp_.gstep < 0) return;
    uint32_t g = (uint32_t)tp_.gstep;
    while (g && ticks_.sampleOfStep(g) > sample) --g;
    const double a = ticks_.sampleOfStep(g), len = ticks_.sampleOfStep(g + 1) - a;
    const double sub = (sample - a) * cap::kTicksPerStep / len + 0.5;   // the nearest: a player is never exact
    if (sub < 0.0) return;   // before PLAY
    const core::Tick t = core::tickOf(g, 0) + (core::Tick)sub;
    // as a hit of the World that plays the heard lane, or two could feed each other for good
    const int lane =
        source < 0 || source >= kLanes ? -1 : echoes(ground(), source, [&](int l) { return tp_.seat[l] != 0; });
    const uint8_t from = lane >= 0 && tp_.seat[lane] ? (uint8_t)(tp_.seat[lane] - 1) : WorldSlots::kFromSteps;
    for (uint32_t on = finds_; on; on &= on - 1)
        worlds_.hear(true, __builtin_ctz(on), t, vel, number, 0, from, 0, channel);
}

DBOY_COLD bool Sequencer::songPlace(core::Tick& tick, float& part) const {
    if (!running_ || tp_.gstep < 0) return false;
    const uint32_t g = (uint32_t)tp_.gstep;
    const double a = ticks_.sampleOfStep(g), b = ticks_.sampleOfStep(g + 1);
    const double sub = b > a && (double)clock_ > a ? ((double)clock_ - a) * cap::kTicksPerStep / (b - a) : 0.0;
    const int whole = sub < cap::kTicksPerStep ? (int)sub : cap::kTicksPerStep - 1;
    tick = core::tickOf(g, whole);
    part = sub < cap::kTicksPerStep ? (float)(sub - whole) : 0.0f;
    return true;
}
DBOY_COLD uint16_t Sequencer::zeroReading(int i) const {
    uint16_t all[cap::kReadings];
    zeroReadings(all);
    return i >= 0 && i < cap::kReadings ? all[i] : 0;
}
void Sequencer::zeroReadings(uint16_t all[cap::kReadings]) const {
    static const worlds::WorldDesc* const zero = worlds::find(core::unit::Transport);
    core::Tick t = 0;
    float part;
    songPlace(t, part);
    const uint8_t knobs[cap::kWorldKnobs] = {(uint8_t)(energyLevel() * 127 / (cap::kRanks - 1))};
    worlds::WorldOut out{nullptr, 0, 0, 0, {}};
    zero->tick(nullptr, worlds::WorldIn{t, knobs, 0, 0, nullptr, 0}, out);
    for (int i = 0; i < cap::kReadings; ++i) all[i] = out.readings[i];
}

// Each lane's candidate ends as one Hit or one Silenced. `side`: a shadowed slot's hit (TEMP), decided and counted when
// it falls due (sidePlays); the home copy's traces nothing while it is silent.
DBOY_COLD void Sequencer::tapHit(int s, int gi, int ps, const worlds::TimedHit& h, core::Tick at, uint32_t nowMs,
                                 uint8_t side) {
    const Ground& g = pj_.grounds[gi];
    const bool fill = tp_.fill != 0;
    const bool home = side && ((side - 1) & 1);
    const Seats* const by = gi != seatGround_ ? nullptr : at >= turnAt_ ? &coming_ : &seats_;
    for (int li = 0; li < kLanes; ++li) {
        const LaneHead& lh = g.lanes[li];
        if (by ? by->on[li] != s + 1 || (seatOf(lh) == s + 1 ? lh.channel : by->channel[li]) != h.channel
               : !inWorld(lh, s) || lh.channel != h.channel)
            continue;
        if (laneMuted(li)) {
            if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::Muted);
            continue;
        }
        if (held_ >> li & 1) {
            if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::CardMask);
            continue;
        }
        if (!worlds::sounds(h.rank, (uint8_t)energyLevel())) {
            if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::BelowEnergy);
            continue;
        }
        const int i = lh.len ? ps % lh.len : 0;
        // at the song's clock, whatever the lane's SPEED
        const bool stepOn = lh.len && app::stepPlays(g, li, i, fill);
        const bool plays = lh.combine == COMB_AGREE ? stepOn : lh.combine == COMB_STEPS_SILENCE ? !stepOn : true;
        if (!plays) {
            if (!home) probe(ProbeKind::Silenced, at, li, kWorldOrigin, (int)Why::Combine);
            continue;
        }
        if (__builtin_expect(lh.rests, 0) && thinWorld(li, gi, s, h, at, ps, home)) continue;
        const bool smp = laneSampler(li);
        // a name is no height, and says nothing to a lane that knows none; a measure is no name
        const worlds::WorldDesc* const w = worlds::find(g.worlds[s].type);
        const uint8_t hears = g.worlds[s].hear;
        const bool names = w && w->names && hears < kLanes && finds_ >> hears & 1;
        const uint8_t height = names ? (uint8_t)64 : h.value;
        const uint8_t value = names == (finds_ >> li & 1) ? h.value : (uint8_t)0;
        Ev e{};
        e.pos = e.from = posOf(at);   // its slot runs as far ahead as an early LEAN needs: WorldSlots::setLeads
        e.rule = Near;
        e.start = true;
        e.handle = -1;
        e.gate = (uint32_t)(kPosPerStep * gateLen(lh.gate) / kGatePerStep);
        e.ghost = (uint8_t)(i + 1);
        e.note.part = (uint8_t)li;
        e.note.pattern = (uint8_t)gi;
        e.note.lane = (uint8_t)li;
        int notch = 0;
        if (!smp) e.note.pitch = (int8_t)clampi(harm_.worldNote(li, gi, lh, height, at, notch), 0, 127);
        // over its tonic; FREE, the sample as it is
        else if (Harmony::followOf(lh, pj_.sounds[li].role) != Follow::Free)
            e.note.pitch = (int8_t)clampi(harm_.worldNote(li, gi, lh, height, at, notch) - smpTonic(li), -48, 48);
        e.note.sampler = smp ? 1 : 0;
        e.note.vel01 = (float)(h.vel / 127.0);
        e.note.slice = -1;
        e.note.tick = at;
        e.note.rank = h.rank;
        e.note.value = value;
        e.side = side;
        e.notch = (int8_t)notch;
        e.at = timeOf(e);
        pushLeant(e, e.pos);
        // its pitch is already in the key: followers move it by the roots; a shadow copy's echoes keep its side
        if (followers_[li]) {
            e.ghost = 0;
            echoNote(e, li, e.note.pitch, e.pos);
        }
        if (!side) {
            hit(li,
                HitInfo{at, h.vel, h.rank, value, kWorldOrigin, (uint8_t)s, (uint8_t)gi, (int8_t)notch, lh.gate,
                        kNoStep},
                nowMs);
        } else if (heardLanes_ >> li & 1) {
            hear(li, at, h.vel, value, h.rank, (uint8_t)s, side);
        }
    }
}

// A heard lane's next step, a step early, so that a slot running `lead` ticks ahead hears it on its own tick; its line
// must not say it again. A FILL or a landing on that line can still change it.
DBOY_COLD void Sequencer::hearAhead(int li, int j, uint32_t place, core::TickPos pos, uint32_t dice, bool fill) {
    if (!stepPlays(li, j, fill)) return;
    const StepCore& sc = stepAt(*gr_, li, j);
    if ((sc.cond == COND_FIRST || sc.cond >= kCondAofB) && !passPlays(sc.cond, lanePass(li, place))) return;
    if (!playsAtAnyEnergy(sc) && (belowWindow(sc, energy_) || aboveWindow(sc, energy_) || !condPlays(sc.cond, energy_)))
        return;
    if (thinned(li, j, sc)) return;
    const StepRead st = stepRead(li, j);
    const uint32_t keep = dice_;
    dice_ = dice;
    const bool plays = st.prob >= 100 || chance(li, core::purpose::Probability, 0, st.prob, 100);
    dice_ = keep;
    if (!plays) return;
    hearStep(li, core::tickAt(pos), st.vel, j, st.note);
    heardEarly_ |= 1u << li;
}

}   // namespace app
