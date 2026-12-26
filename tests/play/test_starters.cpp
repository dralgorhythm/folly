// The Starters (C03 #164): each deals onto a new project and plays. The table is tools/starters.py's (content/deck/cards.json); this
// holds what the data alone cannot: a dealt project is a valid one (sanitize leaves it byte for byte), every lane the Starter fills sounds within
// eight bars and the empty ones stay silent, the Ground runs at the Starter's tempo, and the kit fits the voice budget (design 16 E7: every
// factory kit playing its Starter stays under the board line). A Starter with a world never stands still (release review D10): each pass of its
// chords differs from the pass before.
//   ctest --test-dir tests/build -R starters
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <iterator>
#include <vector>

#include "app/Cards.h"
#include "app/CostBridge.h"
#include "app/Params.h"
#include "../app/AsPositions.h"
#include "app/Sequencer.h"
#include "app/FactoryPhrases.h"
#include "app/HitRing.h"
#include "app/PhraseBank.h"
#include "app/Starters.h"
#include "app/Transport.h"
#include "engines/ColourParams.h"
#include "engines/Registry.h"
#include "app/Deck.h"
#include "app/Energy.h"

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

constexpr uint32_t kRate = 44100;
constexpr int kBars = 8;

struct Sink : app::NoteSink {
    int hits[app::kLanes] = {};
    std::vector<int> pitches;   // every hit's lane * 128 + pitch, in order
    std::vector<int> frames;    // and when it sounded: a card may move hits in time alone
    float power = 0.0f;         // the sum of every hit's velocity squared
    int block = 0;
    int32_t n = 0;
    int32_t noteOn(const app::NoteStart& s, int offset) override { ++hits[s.lane]; power += s.vel01 * s.vel01; frames.push_back(block + offset); pitches.push_back(s.lane * 128 + s.pitch); return n++; }
    void noteOff(int, int32_t, int) override {}
};

// `bars` bars of `pj` from PLAY; `card` lands on the first bar line (0: none), or on bar line `at`; FILL is held for the second bar with `fill`.
Sink play(app::Project& pj, int bpm, uint16_t card = app::kNoCard, int bars = kBars, int at = 0, bool fill = false) {
    app::Transport tp;
    Sink sink;
    app::Sequencer seq(pj, tp, sink);
    static app::HitRing ring;   // what a Replay card plays again
    ring.restart();
    seq.setHitRing(&ring);
    seq.setSampleRate(kRate);
    tp.playing = 1;
    tp.playGen = 1;
    const uint64_t frames = (uint64_t)bars * 16 * kRate * 60 / bpm / 4, bar = frames / bars;
    const auto hold = [&](app::FillHold h) { tp.landings.push({core::LandKind::Fill, core::LandGrid::Step, (uint8_t)h, 0, 0}); };
    for (uint64_t f = 0; f < frames; f += 32) {
        const auto now = [&](uint64_t t) { return f >= t && f < t + 32; };
        if (card && now(at ? at * bar - bar / 2 : 0)) tp.landings.push({core::LandKind::CardLand, core::LandGrid::Bar, 0, 0, card});
        if (fill && now(bar + bar / 4)) hold(app::FH_FILL);
        if (fill && now(2 * bar)) hold(app::FH_NONE);
        sink.block = (int)f; seq.process(32, (uint32_t)(f * 1000 / kRate));
    }
    return sink;
}

// How much of one pass the next repeats, 0..1: hits with the same lane, pitch and place, of all the hits either plays. The highest of
// `passes` neighbours, each `bars` long.
constexpr int kPasses = 4;
constexpr float kSame = 0.97f;   // at most: 1 is a loop
float repeats(const Sink& s, int bpm, int bars) {
    const double step = kRate * 60.0 / bpm / 4;
    std::vector<int64_t> pass[kPasses];
    for (size_t i = 0; i < s.frames.size(); ++i) {
        const int64_t at = (int64_t)(s.frames[i] / step * 4 + 0.5), len = (int64_t)bars * 16 * 4;   // quarter steps
        if (at / len < kPasses) pass[at / len].push_back(at % len * 4096 + s.pitches[i]);
    }
    float most = 0;
    for (int p = 0; p < kPasses; ++p) std::sort(pass[p].begin(), pass[p].end());
    for (int p = 1; p < kPasses; ++p) {
        std::vector<int64_t> both;
        std::set_intersection(pass[p - 1].begin(), pass[p - 1].end(), pass[p].begin(), pass[p].end(), std::back_inserter(both));
        most = std::max(most, (float)both.size() / (float)(pass[p - 1].size() + pass[p].size() - both.size()));
    }
    return most;
}

const app::PhraseBank& factoryPhrases() {
    static app::Phrase store[cap::kPhraseBank];
    static app::PhraseBank bank;
    if (!bank.count()) { bank.init(store, cap::kPhraseBank); app::addFactoryPhrases(bank); }
    return bank;
}

// What the panel does before NextPhrase lands (Ui::keepNextPhrase): the project holds the phrase after lane 1's, of its kind.
void keepNext(app::Project& pj) {
    const app::PhraseBank& bank = factoryPhrases();
    const app::LaneHead& h = pj.grounds[0].lanes[0];
    const app::Phrase* own = app::heardFrom(h) == app::SRC_PHRASE ? app::phraseAt(pj, h.phrase) : nullptr;
    if (!own) return;
    int at = bank.next(bank.find(own->id), 1, own->kind);
    if (at < 0) at = bank.next(-1, 1, own->kind);
    if (at >= 0) app::keepPhrase(pj, bank.at(at));
}

// What the panel does before NewDrums lands (Ui::keepNewDrums): the project holds a phrase for each drum lane it deals to, lane 1 selected.
void keepDrums(app::Project& pj) {
    const app::PhraseBank& bank = factoryPhrases();
    uint16_t kept[cap::kLanes];
    int n = 0;
    for (int l = 0; l < cap::kLanes; ++l) {
        if (!app::CardTable::drumLane(pj, pj.grounds[0], 0, l)) continue;
        for (int i = 0; i < bank.count(); ++i) {
            const app::Phrase& p = bank.at(i);
            if (!app::CardTable::drumsMayPlay(pj, l, p) || pj.grounds[0].lanes[l].phrase == p.id) continue;
            if (app::keepPhrase(pj, p, kept, n) >= 0) kept[n++] = p.id;
            break;
        }
    }
}

// ENERGY (W49): what a player hears at each of its four levels, counted in hits over eight bars. Each level plays more than the one under it by
// kMoreHits at least, so a turn of the knob is heard, and at BREAK the kick has gone or thinned, so there is something to come back to.
constexpr float kMoreHits = 1.08f;
constexpr float kBreakKick = 0.55f;   // of the hits it has at GROUND, at most
constexpr float kPeakPower = 1.4f;    // PEAK is heard to arrive: more hits, each played harder, in velocity squared over GROUND

void energyLevels(app::Project& pj, const app::StarterDef& s, const char* name) {
    using namespace app;
    Ground& g = pj.grounds[0];
    int all[cap::kRanks] = {}, kick[cap::kRanks] = {};
    float power[cap::kRanks] = {};
    uint32_t mark = 0;
    for (int e = 0; e < cap::kRanks; ++e) {
        g.rest = (uint8_t)e;
        const Sink k = play(pj, s.bpm);
        for (int l = 0; l < cap::kLanes; ++l) all[e] += k.hits[l];
        power[e] = k.power;
        if ((Role)pj.sounds[0].role == Role::Kick) kick[e] = k.hits[0];
        if (e == s.rest) for (size_t i = 0; i < k.pitches.size(); ++i) mark = (mark * 31u + (uint32_t)k.pitches[i]) * 31u + (uint32_t)k.frames[i];
        if (getenv("ENERGY_LANES")) { printf("   %d:", e); for (int l = 0; l < s.nLanes; ++l) printf(" %3d", k.hits[l]); printf("\n"); }
    }
    g.rest = s.rest;
    printf("%-16s ENERGY, hits: %4d %4d %4d %4d, kick %2d %2d %2d %2d; PEAK's power %.2f of GROUND's; at rest (%d) %08x\n", name, all[0], all[1], all[2], all[3], kick[0], kick[1], kick[2], kick[3], (double)(power[EN_PEAK] / power[EN_GROUND]), s.rest, (unsigned)mark);
    for (int e = 1; e < cap::kRanks; ++e)
        CHECK((float)all[e] >= (float)all[e - 1] * kMoreHits, "%s: ENERGY at level %d plays %d hits, one under it %d: write `when` in its brief (tools/starters.py)", name, e, all[e], all[e - 1]);
    CHECK(power[EN_PEAK] >= power[EN_GROUND] * kPeakPower, "%s: PEAK is hardly heard to arrive, %.2f of GROUND's power: more or louder `!` hits in its brief", name, (double)(power[EN_PEAK] / power[EN_GROUND]));
    if (s.rest != EN_BREAK) CHECK((float)kick[EN_BREAK] <= (float)kick[EN_GROUND] * kBreakKick, "%s: the kick stays at BREAK, %d hits of %d", name, kick[EN_BREAK], kick[EN_GROUND]);
}

}  // namespace

int main() {
    using namespace app;
    // The table and the deck agree: one Starter per Starter card, in deck order
    int cards = 0;
    for (int i = 0; i < kDeckCards; ++i) cards += kDeck[i].suit == CardSuit::Starter;
    CHECK(kStarterCount == cards && kStarterCount == cap::kStarters, "%d Starters for %d Starter cards", kStarterCount, cards);
    for (const StarterDef& s : kStarters) {
        const CardDef* c = deckCard(s.card);
        CHECK(c && c->suit == CardSuit::Starter, "Starter row %d is a Starter card", s.card);
    }

    static Project pj, before;
    makeNewProject(pj);
    before = pj;
    CHECK(!dealStarter(pj, cardId("D01"), 0, true) && memcmp(&pj, &before, sizeof pj) == 0, "a Dare is not a Starter: nothing changes");
    CHECK(!dealStarter(pj, kStarters[0].card, cap::kGrounds, true) && memcmp(&pj, &before, sizeof pj) == 0, "no such Ground: nothing changes");

    {   // `when`: each mark's levels, repeated over the lane, on hits only, and a ratchet stays one
        Ground& g = pj.grounds[1];
        for (int i = 0; i < 12; ++i) { setStepOn(stepAt(g, 0, i), !(i == 7)); stepAt(g, 0, i).energy = packEnergy(EN_BREAK, EN_PEAK, i == 1 ? 3 : 1); }
        dealWindows(g, 0, 12, ".-+!bg");
        const char* plays[] = {"BGLP", "GLP", "LP", "P", "B", "BG"};
        for (int i = 0; i < 12; ++i) {
            std::string at;
            for (int e = 0; e < cap::kRanks; ++e) if (!belowWindow(stepAt(g, 0, i), e) && !aboveWindow(stepAt(g, 0, i), e)) at += "BGLP"[e];
            CHECK(at == (i == 7 ? "BGLP" : plays[i % 6]) && ratchet(stepAt(g, 0, i)) == (i == 1 ? 3 : 1), "when: step %d plays at %s", i + 1, at.c_str());
        }
        pj = before;
    }

    float worst = 0;
    int phraseLanes = 0;
    bool dealt[kDeckCards] = {};   // by a card's place in the deck: some Starter deals it
    int owns = 0;   // Starters with a chord that has a length, push, stack or bass of its own
    for (const StarterDef& s : kStarters) {
        const char* name = deckCard(s.card)->name;
        makeNewProject(pj);
        CHECK(dealStarter(pj, s.card, 0, true), "%s deals", name);
        before = pj;
        sanitize(pj, engines::paramsOf);
        CHECK(memcmp(&pj, &before, sizeof pj) == 0, "%s: a dealt project is valid (sanitize changes nothing)", name);
        const Ground& g = pj.grounds[0];
        CHECK(pj.bpm == s.bpm && pj.swing == s.swing, "%s: a new song takes its tempo and swing", name);
        for (const Ground& other : pj.grounds) CHECK(bpmOf(pj, other) == s.bpm && swingOf(pj, other) == s.swing, "%s: every Ground plays at the song's tempo and swing", name);
        CHECK(g.bars == s.bars && g.rest == s.rest, "%s: the Ground carries its length and rest", name);
        CHECK(pj.key == s.key && pj.scale == s.scale, "%s: a song started from it is in its key and scale (H06)", name);
        CHECK(g.prog.length == s.chords.n && g.prog.rate == s.chords.rate && memcmp(g.prog.slots, s.chords.prog, sizeof(ChordSlot) * s.chords.n) == 0,
              "%s: the Ground carries its progression", name);
        for (int i = 0; i < s.chords.n; ++i)
            CHECK(memcmp(&g.prog.own[i], s.chords.own ? &kStarterOwns[s.chords.own + i] : &kStarterOwns[0], sizeof(ChordOwn)) == 0, "%s: chord %d carries what is its own", name, i + 1);
        const FactoryKitDef* kit = factoryKit(s.kit);
        CHECK(kit && (s.nLanes <= kit->nStarter || s.cardKit), "%s: its kit %d exists and has a sound for every lane it plays, or the card's has", name, s.kit);
        if (!kit) continue;
        static Kit k;
        CHECK(factoryKitInto(s.kit, k) && !strcmp(k.name, kit->name), "%s: its kit builds whole", name);
        auto fills = [&](int l) { return l < kit->nStarter || (l >= s.nLanes && l < kit->nSounds); };   // (a line past the sounds it was written for waits for its card kit)
        for (int l = 0; l < cap::kLanes; ++l) {
            if (!fills(l)) factoryKitSound(*kit, cap::kLanes, k.sounds[l]);
            CHECK((pj.sounds[l].engine != core::kNoUnit) == fills(l), "%s: lane %d has a sound only if the kit fills it", name, l + 1);
            if (l < s.nLanes) k.sounds[l].colour[engines::colour::LEVEL] = kStarterLanes[s.lane0 + l].bare;   // the Starter's mix over its kit
            CHECK(!memcmp(pj.sounds[l].params, k.sounds[l].params, sizeof k.sounds[l].params) &&
                      !memcmp(pj.sounds[l].colour, k.sounds[l].colour, sizeof k.sounds[l].colour) && pj.sounds[l].voices == k.sounds[l].voices,
                  "%s: lane %d plays its kit's sound", name, l + 1);
            CHECK((*soundName(pj.sounds[l].engine, pj.sounds[l].preset, pj.sounds[l].role) != 0) == fills(l) &&
                      strcmp(soundName(pj.sounds[l].engine, pj.sounds[l].preset, pj.sounds[l].role), "PRISM"),
                  "%s: lane %d is called by its preset or its role, and an empty lane by nothing (B11)", name, l + 1);
            CHECK(pj.sounds[l].role == (fills(l) ? (uint8_t)kKitSounds[kit->sound0 + l].role : 0), "%s: lane %d carries its kit sound's role", name, l + 1);
        }
        for (int l = 0; l < kit->nSounds; ++l) {
            static Sound sound;
            CHECK(factoryKitSound(*kit, l, sound), "%s: kit sound %d finds its preset %s", name, l + 1, kKitSounds[kit->sound0 + l].preset);
        }
        CHECK(pj.kit == s.kit && k.kit == s.kit, "%s: the project and the kit know the kit's id (%d)", name, pj.kit);
        CHECK(!memcmp(&pj.fx, &k.fx, sizeof k.fx), "%s: the effects are the kit's", name);

        // dealt into Ground 3 of a project that has its own kit: only that Ground changes
        static Project other;
        makeNewProject(other);
        before = other;
        dealStarter(other, s.card, 3, false);
        CHECK(memcmp(other.sounds, before.sounds, sizeof other.sounds) == 0 && memcmp(&other.grounds[0], &before.grounds[0], sizeof(Ground)) == 0 &&
              other.key == before.key && other.scale == before.scale && !memcmp(other.hand, before.hand, sizeof other.hand), "%s without its kit touches no sound, no other Ground, not the key, not the hand", name);
        CHECK(other.bpm == before.bpm && other.swing == before.swing && other.grounds[3].bpm == s.bpm && other.grounds[3].swing == s.swing, "%s: dealt into a song, the Ground has the tempo and swing and the song keeps its own", name);
        other.grounds[3].bpm = kFollowBpm;
        other.grounds[3].swing = kFollowSwing;
        if (s.cardKit) for (int l = 0; l < s.nLanes; ++l) other.grounds[3].lanes[l].root = pj.grounds[0].lanes[l].root;   // (its roots follow the sounds it lands with)
        static Ground there, here;
        there = other.grounds[3];
        here = pj.grounds[0];
        asPositions(other, there);
        asPositions(pj, here);
        CHECK(memcmp(&there, &here, sizeof(Ground)) == 0, "but for those, %s makes the same Ground wherever it is dealt: every note on the same position", name);

        // a lane that names a phrase plays it from the project's table (M14); with no room there it holds the same steps as its own
        static Project full;
        makeNewProject(full);
        for (int i = 0; i < cap::kProjectPhrases; ++i) {   // every slot played by a lane of another Ground
            full.phrases[i].id = (uint16_t)(kCardPhraseId0 + i);
            full.phrases[i].len = 1;
            LaneHead& h = full.grounds[1 + i / cap::kLanes].lanes[i % cap::kLanes];
            setSource(h, SRC_PHRASE);
            h.phrase = full.phrases[i].id;
        }
        dealStarter(full, s.card, 0, true);
        for (int l = 0; l < s.nLanes; ++l) {
            const uint16_t id = kStarterLanes[s.lane0 + l].phrase;
            if (!id) continue;
            const LaneHead &h = g.lanes[l], &own = full.grounds[0].lanes[l];
            const Phrase* ph = phraseAt(pj, id);
            if (*kStarterLanes[s.lane0 + l].when) {   // (its own windows: its own steps, room or none)
                CHECK(heardFrom(h) == SRC_STEPS && !memcmp(&stepAt(pj.grounds[0], l, 0), &stepAt(full.grounds[0], l, 0), sizeof(StepCore) * h.len), "%s: lane %d holds its phrase's steps", name, l + 1);
                continue;
            }
            CHECK(heardFrom(h) == SRC_PHRASE && h.phrase == id && ph && h.len == ph->len, "%s: lane %d plays phrase %d", name, l + 1, id);
            bool same = ph && heardFrom(own) == SRC_STEPS && own.len == ph->len;
            for (int i = 0; same && i < ph->len; ++i) {   // (the lane's step is the phrase's, on the position the phrase names)
                StepCore st = stepAt(full.grounds[0], l, i);
                setPhraseNotch(st, stepNotch(full, full.grounds[0], l, st));
                same = !memcmp(&st, &ph->steps[i], sizeof(StepCore));
            }
            CHECK(same, "%s: with no phrase slot free, lane %d holds the phrase's steps", name, l + 1);
            ++phraseLanes;
        }

        // it plays: every lane it fills sounds within eight bars, the rest stay silent
        const Sink sink = play(pj, s.bpm);
        for (int l = 0; l < cap::kLanes; ++l) {
            if (l < s.nLanes && kStarterLanes[s.lane0 + l].mute) continue;   // (one it hands over muted, for the player to bring in)
            if (l < s.nLanes) CHECK(sink.hits[l] > 0, "%s: lane %d (%s) sounds within %d bars", name, l + 1, l < kit->nSounds ? kKitSounds[kit->sound0 + l].preset : s.cardKit, kBars);
            else CHECK(sink.hits[l] == 0, "%s: empty lane %d is silent", name, l + 1);
        }

        energyLevels(pj, s, name);

        // its next parts (W51): each its own Ground of the same song, on the same worlds and sounds, that shares a chord with the first and is
        // told from it by what plays; the lift is fuller, the break barer, and FILL brings hits in every one of them
        const auto hitsOn = [&](int ground, int rest) {
            static Project at;
            at = pj;
            at.grounds[0] = pj.grounds[ground];
            at.grounds[0].rest = (uint8_t)rest;
            int n = 0;
            for (int h : play(at, s.bpm).hits) n += h;
            return n;
        };
        for (int p = 0; p < s.nParts; ++p) {
            const Ground& next = pj.grounds[1 + p];
            const int there = hitsOn(1 + p, next.rest), home = hitsOn(0, g.rest);
            CHECK(p ? there * 2 < home : there > home, "%s part %d: %d hits in %d bars for %d at home (a lift, then a break)", name, p + 2, there, kBars, home);
            CHECK(memcmp(next.worlds, g.worlds, sizeof g.worlds) == 0 && next.bars == g.bars, "%s part %d: the same worlds and length", name, p + 2);
            int shared = 0;
            for (int i = 0; i < next.prog.length; ++i)
                for (int k = 0; k < g.prog.length; ++k) if (next.prog.slots[i].degree == g.prog.slots[k].degree) { ++shared; break; }
            CHECK(shared * 2 >= next.prog.length, "%s part %d: %d of its %d chords are the first part's", name, p + 2, shared, next.prog.length);
        }
        for (int p = 0; s.nParts && p <= s.nParts; ++p) {
            const int rest = hitsOn(p, pj.grounds[p].rest), peak = hitsOn(p, EN_PEAK);
            CHECK(peak >= rest + 2 * kBars, "%s part %d: FILL brings %d hits in %d bars", name, p + 1, peak - rest, kBars);
        }
        for (int p = s.nParts + 1; p < cap::kGrounds; ++p)
            for (int l = 0; l < cap::kLanes; ++l) CHECK(!lanePlaysOn(pj, pj.grounds[p], l), "%s: Ground %d is empty", name, p + 1);

        // it changes as it goes on (D10); one with no world is a plain loop to build on
        if (s.worlds[0].type != core::kNoUnit) {
            const int pass = progSteps(pj.grounds[0].prog) / cap::kStepsPerBar;
            CHECK(progSteps(pj.grounds[0].prog) % cap::kStepsPerBar == 0, "%s: its chords come round on a bar line", name);
            const float same = repeats(play(pj, s.bpm, kNoCard, pass * kPasses), s.bpm, pass);
            CHECK(same <= kSame, "%s: %.0f%% of a %d-bar pass comes back unchanged", name, same * 100, pass);
            printf("%-16s repeats %.0f%% of each %d bars\n", name, same * 100, pass);
        }

        // its hand (B2): each card is one that lands here: it changes what the lanes play, or how a lane sounds. A words-only Dare asks the player
        before = pj;
        for (uint16_t id : before.hand) {
            const CardDef* c = deckCard(id);
            if (!id) continue;
            CHECK(c && c->suit != CardSuit::Starter, "%s: hand card %d is a Dare or a Move", name, id);
            if (!c) continue;
            dealt[c - kDeck] = true;
            pj = before;
            int at = 0;          // a card that plays the last bars again lands when it has heard them
            bool fill = false;   // and one that turns FILL's last chord is heard with FILL held
            for (int i = 0; i < c->nFx; ++i) {
                if (c->fx(i).what == CardDo::NewDrums) keepDrums(pj);
                if (c->fx(i).what == CardDo::NextPhrase) keepNext(pj);
                if (c->fx(i).what == CardDo::Replay) at = c->fx(i).by;
                fill |= c->fx(i).what == CardDo::Turnaround;
            }
            const Sink with = play(pj, s.bpm, id, kBars, at, fill), without = play(before, s.bpm, kNoCard, kBars, 0, fill);
            bool moved = with.pitches != without.pitches || with.frames != without.frames || memcmp(&pj.fx, &before.fx, sizeof pj.fx) != 0;
            for (int l = 0; l < s.nLanes; ++l) moved |= memcmp(pj.sounds[l].colour, before.sounds[l].colour, sizeof pj.sounds[l].colour) != 0;
            CHECK(moved || !c->nFx, "%s: its card %s changes something here", name, c->name);
        }
        CHECK(before.hand[0] && before.hand[1] && before.hand[2], "%s deals a hand of at least three cards", name);
        pj = before;

        // the progression reaches the notes: the same eight bars over a drone on I play other pitches
        if (s.chords.n > 1) {
            before = pj;
            pj.grounds[0].prog.length = 1;
            pj.grounds[0].prog.slots[0] = ChordSlot{0, 0};
            const Sink drone = play(pj, s.bpm);
            CHECK(drone.pitches != sink.pitches, "%s: its chords move the pitched lanes", name);
            pj = before;
        }

        // chords of their own (#1923): each thing a chord was given is heard, not only stored. The same bars with that one thing taken away play
        // other pitches, or the same ones at other moments
        for (int i = 0; s.chords.own && i < s.chords.n; ++i) {
            const ChordOwn& o = kStarterOwns[s.chords.own + i];
            before = pj;
            const auto differs = [&](const char* what) {
                const Sink plain = play(pj, s.bpm);
                CHECK(plain.pitches != sink.pitches || plain.frames != sink.frames, "%s: chord %d's own %s is heard", name, i + 1, what);
                pj = before;
            };
            ChordOwn& own = pj.grounds[0].prog.own[i];
            if (o.beats) { own.beats = 0; differs("BARS"); }
            if (o.push) { own.push = 0; differs("PUSH"); }
            if (o.stack) { own.stack = 0; differs("STACK"); }
            if (o.bass) { own.bass = 0; differs("BASS"); }
        }
        owns += s.chords.own != 0;

        // design 16 E7: the kit playing its Starter fits the voice budget
        const float cost = voiceTotal(pj);
        worst = cost > worst ? cost : worst;
        CHECK(cost <= kVoiceBudget, "%s: %.2f voice units, the budget is %d", name, cost, kVoiceBudget);
        printf("%-16s %3d BPM, %d lanes, %5.2f of %d voice units\n", name, s.bpm, s.nLanes, cost, kVoiceBudget);
    }
    int reached = 0;
    for (int i = 0; i < kDeckCards; ++i) reached += dealt[i];
    CHECK(owns >= 1, "a Starter shows chords of their own: %d do", owns);
    printf("starters: their hands reach %d of the deck's %d Dares and Moves\n", reached, kDeckCards - kStarterCount);
    CHECK(phraseLanes > 0, "some Starter names a phrase");
    printf("starters: worst kit %.2f of %d voice units\n", worst, kVoiceBudget);
    if (fails) printf("%d failure(s)\n", fails);
    else printf("starters: all pass\n");
    return fails ? 1 : 0;
}
