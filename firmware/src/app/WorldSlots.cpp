#include "app/WorldSlots.h"

#include <string.h>

#include "worlds/Registry.h"

namespace app {

using core::posOf;
using core::ProbeKind;

void WorldSlots::start(core::Tick at) {
    const int gi = tp_.pat < kGrounds ? tp_.pat : 0;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        startSlot(slots_[s], s, gi, at);
        tp_.worldRuns[s] = Transport::runsWorld(gi, slots_[s].type);
        shadow_[s].on = shadow_[s].landed = false;   // (a shadow's queued hits went with STOP)
    }
    setLeads(gi);
    nextStep();
    memset(heard_, 0, sizeof(heard_));
    heardAt_ = 0;   // (two hits heard on one tick are taken in the ring's order: from the same place each PLAY, or a song plays another echo the second time)
}

void WorldSlots::latch(Run& r, const uint8_t* knobs, uint8_t mischief) {
    memcpy(r.slot.knobs, knobs, sizeof(r.slot.knobs));
    r.slot.mischief = mischief;
}

void WorldSlots::startSlot(Run& r, int s, int gi, core::Tick at) {
    const WorldSetup& ws = pj_.grounds[gi].worlds[s];
    worlds::start(r.slot, worlds::find(ws.type), ws.seed, ws.knobs);
    r.slot.mischief = ws.mischief;
    worlds::setCycle(r.slot, ws.cycle);
    r.type = ws.type;
    r.ground = (uint8_t)gi;
    r.seed = ws.seed;
    r.next = at;
    if (at == core::tickOf((uint32_t)(tp_.gstep + 1), 0)) r.ticks = 0;   // (PLAY)
    memset(r.placed, 0, sizeof(r.placed));
}

// Each slot's lead from its QUANTIZE and the lanes that LEAN early; then a slot another slot hears (through a lane it plays) runs at least as far ahead as its listener (C2 host
// rule), so what the listener hears is already proposed. A higher slot never feeds a lower one (hear() below: such hits are never kept).
void WorldSlots::setLeads(int gi) {
    const Ground& g = pj_.grounds[gi];
    for (int s = 0; s < cap::kWorldSlots; ++s) slots_[s].lead = worlds::lead(g.worlds[s].quantize, (core::Tick)qGridTicks(g.worlds[s].grid));
    // The World a lane is in as it plays, and the one it was asked into (from 1, 0: none): until the bar line between them, both are ahead enough.
    const bool playing = tp_.pat == gi;
    const auto slotOf = [&](int li, bool asked) { return asked || !playing ? (int)seatOf(g.lanes[li]) : (int)tp_.seat[li]; };
    for (int li = 0; li < kLanes; ++li) {   // a lane that leans early needs its world's hits that much ahead (a FOLLOW lane: those of the lane it echoes)
        const int early = -g.lanes[li].lean;
        for (const bool asked : {false, true}) {
            if (early <= 0) break;
            const int t = echoes(g, li, [&](int l) { return slotOf(l, asked) != 0; }), s = t < 0 ? 0 : slotOf(t, asked);
            if (!s || s > cap::kWorldSlots) continue;
            core::Tick& lead = slots_[s - 1].lead;
            if (lead < (core::Tick)early) lead = (core::Tick)early;
        }
    }
    for (int s = cap::kWorldSlots - 1; s > 0; --s) {
        const uint8_t li = g.worlds[s].hear;
        if (li >= kLanes) continue;
        for (const bool asked : {false, true}) {
            const int in = slotOf(li, asked);
            if (!in || in > s) continue;
            Run& heardSlot = slots_[in - 1];
            if (heardSlot.lead < slots_[s].lead) heardSlot.lead = slots_[s].lead;
        }
    }
    core::Tick most = 1;   // (a hit half a grid before the line may be pulled onto it, and is made `lead` before its own tick)
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        const core::Tick t = slots_[s].lead + worlds::lead(g.worlds[s].quantize, (core::Tick)qGridTicks(g.worlds[s].grid));
        if (worlds::find(g.worlds[s].type) && t > most) most = t;
    }
    settles_ = clampi((int)((most + cap::kTicksPerStep - 1) / cap::kTicksPerStep), 1, cap::kStepsPerBar - 1);
}

// The World a slot hears has a tick due no later than the slot's own next one: its hits may be pulled back as far as this tick, so they come first.
// (Asked of the seats as they play and as they were asked, like setLeads(). A home copy asks its fellow home copy: the slots are all through by then, or
// wait for one. A slot TEMP left alone hears the home copy of a World let go of, from the landing on: it waits for both.)
bool WorldSlots::waits(const Run& r, int s, bool home) const {
    const Ground& g = pj_.grounds[r.ground];
    const uint8_t li = g.worlds[s].hear;
    if (li >= kLanes) return false;
    for (const int in : {(int)tp_.seat[li], (int)seatOf(g.lanes[li])}) {   // (from 1, 0: none)
        if (!in || in > s || (home && !shadow_[in - 1].on)) continue;
        const Run& heard = home ? home_[in - 1] : slots_[in - 1];
        if (heard.slot.desc && dueTick(heard) <= dueTick(r)) return true;
        if (!home && !shadow_[s].on && shadow_[in - 1].on && dueTick(home_[in - 1]) <= dueTick(r)) return true;
    }
    return false;
}

// The next of the slots and home copies with a tick due before `end`: slot s is s * 2, its home copy s * 2 + 1, -1 none
int WorldSlots::pick(uint64_t end) {
    int best = -1;
    core::Tick first = 0;
    for (int h = 0; h < kCopies && best < 0; ++h) {   // what sounds before the silent copies
        for (int s = 0; s < cap::kWorldSlots; ++s) {
            const Run& r = h ? home_[s] : slots_[s];
            if (h ? !shadow_[s].on : !r.slot.desc) continue;   // (run() has seen to the empty slots)
            if (!due(dueTick(r), end, h ? dueHome_[s] : due_[s])) continue;
            if (!r.slot.desc) return s * 2 + h;   // (a home copy whose Ground has no World there: it costs nothing and holds nobody up)
            if ((best >= 0 && r.next >= first) || (s && waits(r, s, h != 0))) continue;
            best = s * 2 + h;
            first = r.next;
        }
    }
    return best;
}

void WorldSlots::run(uint64_t end, int frames, bool stepped, bool running, Tap tap, void* ctx, uint32_t nowMs) {
    for (int s = 0; s < cap::kWorldSlots; ++s) if (tp_.temp.worlds || shadow_[s].on) shadows(s, running);
    // The empty slots come first, once round: they cost nothing and hold nobody up. One that A's bar line makes due further down waits for the next block
    // on purpose: its World starts on its own tick all the same, and pick() needn't ask them.
    for (int s = 0; s < cap::kWorldSlots; ++s)
        if (!slots_[s].slot.desc && due(dueTick(slots_[s]), end, due_[s])) (void)tick(s, false, tap, ctx, nowMs);
    const int shares = (frames + kShare - 1) / kShare - (stepped ? 1 : 0);
    int ran = 0, placed = 0;
    for (int u; (u = pick(end)) >= 0;) {
        const int s = u / 2;
        const bool home = u % 2 != 0;
        if ((home ? home_[s] : slots_[s]).slot.desc) {
            const bool behind = (home ? dueHome_[s] : due_[s]).at + (uint64_t)(frames + kShare) < end;
            const int room = behind ? shares * kCatchUp : shares;
            if (ran >= kShareTicks * room || placed >= kSharePlacing * room) break;
            ++ran;
        }
        if (tick(s, home, tap, ctx, nowMs)) ++placed;
    }
    nextStep();
}

// TEMP's shadow of slot s (app/Temp.h). Started when TEMP holds and the main loop has marked the slot (before the slot latches the moved knobs at
// its next step: the copy is the world as it stood); handed back once the release has landed and the tweaked copy has proposed everything that can
// fall before the landing (QUANTIZE pulls a hit up to its lead early); dropped, the tweaked copy playing on, when TEMP + PRINT kept the tweak.
void WorldSlots::shadows(int s, bool running) {
    Shadow& sh = shadow_[s];
    const TempLog& lg = tp_.temp;
    const bool marked = (lg.worlds >> s & 1) != 0;
    Run& r = slots_[s];
    if (!sh.on) {
        if (!marked || !lg.held || !running || !r.slot.desc) return;
        sh.on = true;
        sh.landed = false;
        sh.par ^= 1;
        shadowLand_[s][sh.par] = ~0u;
        memcpy(sh.home, (const void*)lg.worldHome[s], sizeof(sh.home));
        home_[s] = r;
        dueHome_[s] = due_[s];
        const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
        for (HeardHit& h : heard_) h.taken = (uint8_t)((h.taken & ~homeBit) | ((h.taken & bit) ? homeBit : 0));   // the copy has heard what its slot has
        return;
    }
    if (!sh.landed) {
        if (!marked && lg.held) sh.on = false;   // kept (TEMP + PRINT): the tweaked copy is the world now; its queued hits all play
        else if (marked) memcpy(sh.home, (const void*)lg.worldHome[s], sizeof(sh.home));   // (a card moves home too, and Swap trades the two)
        return;
    }
    if (r.next <= shadowLand_[s][sh.par] + r.lead) return;
    r = home_[s];   // the home copy plays on: its hits from the landing on are queued already
    due_[s] = dueHome_[s];
    sh.on = false;
    const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
    for (HeardHit& h : heard_) h.taken = (uint8_t)((h.taken & ~bit) | ((h.taken & homeBit) ? bit : 0));   // it has heard what the home copy has
}

void WorldSlots::landShadows(core::Tick t) {
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        Shadow& sh = shadow_[s];
        if (!sh.on || sh.landed) continue;
        sh.landed = true;
        shadowLand_[s][sh.par] = t;
    }
}

void WorldSlots::nextStep() {
    worldStep_ = ~0u;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        for (int h = 0; h < kCopies; ++h) {
            if (h && !shadow_[s].on) break;
            const Run& r = h ? home_[s] : slots_[s];
            const uint32_t st = dueTick(r) / cap::kTicksPerStep;
            if (st < worldStep_) worldStep_ = st;
        }
    }
    if (tp_.temp.worlds && worldStep_ > (uint32_t)(tp_.gstep + 1)) worldStep_ = (uint32_t)(tp_.gstep + 1);   // (a slot TEMP marked starts its shadow soon)
}

// The Ground and its step at global step `g`, for a tick up to a few steps either side of the playhead. After the Sequencer's step(), the
// transport's pstep and pat are the next step's; the queued Ground lands on the wrap.
void WorldSlots::placeOf(uint32_t g, int& gi, int& ps) const {
    gi = tp_.pat < kGrounds ? tp_.pat : 0;
    int len = pj_.grounds[gi].bars * cap::kStepsPerBar;
    int p = (int)tp_.pstep + ((int)g - (tp_.gstep + 1));
    if (p >= len) {
        p -= len;
        if (tp_.nextPat >= 0 && tp_.nextPat < kGrounds) gi = tp_.nextPat;
        len = pj_.grounds[gi].bars * cap::kStepsPerBar;
    }
    ps = ((p % len) + len) % len;   // (behind the playhead: a hit QUANTIZE pulled into the step just played)
}

// One tick of slot s (or its shadow's home copy): its hits, QUANTIZEd and placed, each to `tap` with the sideTag they carry (0: none). True when it placed one
bool WorldSlots::tick(int s, bool home, Tap tap, void* ctx, uint32_t nowMs) {
    Run& r = home ? home_[s] : slots_[s];
    const core::Tick w = r.next;
    const bool empty = !r.slot.desc;
    int gi, ps;
    placeOf(w / cap::kTicksPerStep, gi, ps);
    if (w % core::kTicksPerBar == 0) {   // a bar line: a type change, a new seed or a Ground landing restarts the world; CYCLE and the leads follow edits
        const WorldSetup& ws = pj_.grounds[gi].worlds[s];
        if (gi != r.ground || other(r, ws)) {
            startSlot(r, s, gi, w);
            tp_.worldRuns[s] = Transport::runsWorld(gi, r.type);
        }
        else if (ws.cycle != r.slot.cycleBars) worlds::setCycle(r.slot, ws.cycle);
        if (s == 0 && !home) setLeads(gi);   // (once a bar for both slots, before A runs)
    }
    if (home) r.lead = slots_[s].lead;   // (the home copy runs as far ahead as its slot)
    const uint8_t side = home ? sideTag(s, shadow_[s].par, true) : shadow_[s].on ? sideTag(s, shadow_[s].par, false) : 0;
    if (!r.slot.desc) {   // an empty slot (or a world this build lacks) costs nothing: it wakes on the next bar line to look again
        r.next = (w / core::kTicksPerBar + 1) * core::kTicksPerBar;
        return false;
    }
    if (empty) return false;   // (a World woke here: its first tick takes its turn like any other)
    r.next = w + 1;
    ++r.ticks;
    const WorldSetup& ws = pj_.grounds[r.ground].worlds[s];
    if (w % cap::kTicksPerStep == 0 && ws.type == r.type) {   // knobs latch at the step boundary (C2), so a turn mid-step waits for the next; another World chosen, the one still playing keeps its own
        const uint8_t* k = home ? shadow_[s].home : ws.knobs;   // (TEMP's home copy: the knobs as they were)
        latch(r, k, home ? shadow_[s].home[cap::kWorldKnobs] : ws.mischief);
    }
    worlds::WorldHit in[cap::kHitsPerChannelPerStep];
    const int nIn = ws.hear < kLanes ? heardBy(s, home, ws.hear, w, in, cap::kHitsPerChannelPerStep) : 0;
    worlds::TimedHit hits[kRoom];
    int n = nIn ? worlds::tick(r.slot, w, hits, kRoom, in, (uint8_t)nIn) : worlds::tick(r.slot, w, hits, kRoom);
    if (r.slot.mischiefFired && !home) probe(ProbeKind::Mischief, w, s, 0, 0);
    if (!n) return false;
    n = worlds::merge(hits, n);
    const core::Tick now = w > r.lead ? w - r.lead : 0;   // the transport tick this one is due at: nothing lands before it
    const core::Tick grid = (core::Tick)qGridTicks(ws.grid);
    bool any = false;
    for (int k = 0; k < n; ++k) {
        const worlds::TimedHit& h = hits[k];
        core::Tick at = worlds::quantize(h.tick, ws.quantize, grid);
        if (at < now) at = now;
        if (r.placed[h.channel] && r.lastAt[h.channel] == at) continue;   // QUANTIZE pulled two of a channel onto one tick: they merge (the first stands)
        r.placed[h.channel] = true;
        r.lastAt[h.channel] = at;
        int hgi = gi, hps = ps;
        if (at / cap::kTicksPerStep != w / cap::kTicksPerStep) placeOf(at / cap::kTicksPerStep, hgi, hps);
        any = true;
        tap(ctx, s, Placed{h, at, (uint8_t)hgi, (uint8_t)hps}, side, nowMs);
    }
    return any;
}

void WorldSlots::hear(bool running, int li, core::Tick t, int vel, int value, int rank, uint8_t from, uint8_t side) {
    if (!running) return;
    const Ground& g = pj_.grounds[tp_.pat < kGrounds ? tp_.pat : 0];
    uint8_t taken = 0;
    bool any = false;
    for (int s = 0; s < cap::kWorldSlots; ++s) {
        if (g.worlds[s].hear != li) continue;
        // a slot never hears itself, nor a slot after it
        const uint8_t bit = (uint8_t)(1u << s), homeBit = (uint8_t)(1u << (cap::kWorldSlots + s));
        if (from != kFromSteps && from >= s) { taken |= (uint8_t)(bit | homeBit); continue; }   // (coupling order)
        any = true;
    }
    if (!any) return;
    heard_[heardAt_] = HeardHit{t, (uint8_t)li, (uint8_t)vel, (uint8_t)value, (uint8_t)rank, from, taken, side};
    heardAt_ = (uint8_t)((heardAt_ + 1) % kHeard);
}

// What slot `s` hears on world tick `w`: lane `li`'s hits up to w it has not heard yet. A hit known lead ahead (the other slot's proposals; a step
// lane's step when the slot runs no further ahead than the step is read) arrives on its own tick; one known later arrives now, late by that much.
int WorldSlots::heardBy(int s, bool home, int li, core::Tick w, worlds::WorldHit* out, int cap) {
    int n = 0;
    const uint8_t bit = (uint8_t)(1u << (home ? cap::kWorldSlots + s : s));
    for (HeardHit& h : heard_) {
        if (!h.vel || h.lane != li || (h.taken & bit) || h.t > w) continue;
        h.taken |= bit;
        if (h.t < w) ++heardLate_;
        if (h.side) {   // a shadowed slot's proposal: a home copy hears the home side, a tweaked copy the tweaked side, a slot with no shadow what plays
            const int tg = h.side - 1;
            const bool fromHome = (tg & 1) != 0;
            const bool hears = home ? fromHome : shadow_[s].on ? !fromHome : fromHome == (h.t >= shadowLand_[tg >> 2][(tg >> 1) & 1]);
            if (!hears) continue;
        }
        if (n < cap) out[n++] = worlds::WorldHit{0, h.vel, h.value, h.rank};
    }
    return n;
}

int WorldSlots::heardWaiting() const {
    const Ground& g = pj_.grounds[tp_.pat < kGrounds ? tp_.pat : 0];
    int n = 0;
    for (const HeardHit& h : heard_) {
        bool waits = false;
        for (int s = 0; h.vel && s < cap::kWorldSlots; ++s) {
            if (g.worlds[s].hear != h.lane || !slots_[s].slot.desc) continue;
            waits = waits || !(h.taken >> s & 1) || (shadow_[s].on && !(h.taken >> (cap::kWorldSlots + s) & 1));
        }
        n += waits;
    }
    return n;
}

}  // namespace app
