#include "app/Harmony.h"
#include "app/Staged.h"
#include "app/Toasts.h"
#include "app/Ui.h"

#if DBOY_KNOCK
// The evening shore, INFO's third face (app/Knock.h listens and answers, gfx/KnockFace.cpp draws): the far window plays the lanes' own sounds, softer, only
// while this page is open and the song is stopped. Nothing it plays is written anywhere.
namespace app {

namespace {
constexpr uint32_t kSettleMs = 900;    // from the page's opening to the first knock
constexpr uint32_t kQuietMs = 600;     // the hour moves on in a silence, never on a hit
constexpr uint32_t kWordsMs = 400;     // KNOCK BACK comes up, and goes
constexpr uint32_t kHits = 3;          // what it knocks: a dotted eighth apart, the clave's three side
constexpr int kFarLoud = 82;           // of 100, 3.5 dB: they are across the water, and still to be heard on a small speaker
constexpr uint8_t kFirstVel = 95;      // what they knock with first
constexpr int kLeast = 3;              // hits: fewer are not a knock that stays
constexpr uint32_t kHandDownMs = 500;  // after their last hit, before the other hand comes up
constexpr uint32_t kWaveMs = 2600;     // from the porch's coming on screen to the wave, unless they are still playing
[[maybe_unused]] constexpr uint32_t kSayMs = 2900, kSaidMs = 9400;   // ... and what is said under it, from then to then
constexpr uint32_t kLampQuietMs = 12000;   // nothing sounds and nobody touches anything for this long, then the lamp knocks
constexpr struct { uint16_t until; uint8_t lit; } kLampSwell[] = {{70, 1}, {220, gfx::kLampFull}, {300, 1}};   // ms from a knock: soft in and out, so it is no fault in the picture
constexpr int kHigherNotch = 2, kHigherDrum = 4;   // a hit of their own: notches up the key or the chord, semitones on a drum
}  // namespace

// What knocks first: the snare, the one drum of a kit that a small speaker always gives (tests/app/test_knock_level.cpp measures it in every Starter)
int Ui::knockLane() const {
    for (const Role r : {Role::Snare, Role::Perc, Role::Tom, Role::Kick})
        for (int i = 0; i < kLanes; ++i)
            if ((Role)pj_.sounds[i].role == r) return i;
    return 0;
}

void Ui::knockKey(int lane) {
    const uint8_t vel = tp_.fill ? kLiveAccent : kLiveVel;
    keyPlays(lane, LiveHit{(uint8_t)lane, vel, keyFrame_, keyBlock_, 0});
    guestGoes(false);
    const uint32_t now = clock_.nowMs();
    if (evening_.open) knock_.hit(now, (uint8_t)lane, vel);   // (while the song plays nobody answers: your own light shows the hit all the same)
    if (evening_.words && !evening_.hits) evening_.wordsAt = now;
    for (int i = gfx::kKnockRings - 1; i > 0; --i) evening_.ringAt[i] = evening_.ringAt[i - 1];
    evening_.ringAt[0] = now;
    if (evening_.hits < UINT16_MAX) ++evening_.hits;
#if DBOY_PORCH
    constexpr int kTurns = 2;   // on your second, the evening is seen from the other side: a cut, in which your light and theirs change places
    if (evening_.open && lastEvening() && evening_.farHit && evening_.hits >= kTurns) {
        finds_.crossed(pj_.name);
        findsMode_.porch(true);
        findsMode_.toPorch();
        evening_.words = false;
        evening_.cut = true;
        evening_.openedAt = now;
    }
#endif
    dirty();
}

// The first key ends it: a lane key knocks back, any other does its work on HOME, as if the start had been there
void Ui::guestGoes(bool home) {
    if (!left_.calls) return;
    left_.calls = false;
    left_.heard = left_.due = true;
    if (home && onKnock()) setMode(Mode::Play);
}

uint32_t Ui::dottedMs() const { return 45000u / (uint32_t)clampi(bpmOf(pj_, pattern().bpm), 60, 180); }

void Ui::lampTick(uint32_t now) {
    FarLamp& l = lamp_;
    bool sounds = tp_.playing || exportSess_.running() || show_.on;
    for (int i = 0; i < kSounds && !sounds; ++i) sounds = status_.activeVoices(i) > 0;
    if (sounds) { l.due = true; l.since = now; }
    int lit = 0;
    if (l.due) {
        const uint32_t quiet = (int32_t)(touchedAt_ - l.since) > 0 ? now - touchedAt_ : now - l.since, each = dottedMs();
        if (quiet >= kLampQuietMs) {
            const uint32_t at = quiet - kLampQuietMs;
            if (at >= kHits * each) l.due = false;
            else for (const auto& s : kLampSwell) if (at % each < s.until) { lit = s.lit; break; }
        }
    }
    if (lit != l.lit) { l.lit = (uint8_t)lit; dirty(); }
}

void Ui::knockTick(uint32_t now) {
    lampTick(now);
    if (left_.due && !tp_.playing && !exportSess_.running() && !show_.on) writeKnock();
    Evening& e = evening_;
    const bool here = knocking();
    if (here) dirty();   // (the water moves, song or no song)
    const bool open = here && !tp_.playing && !exportSess_.running() && !show_.on;
    if (open != e.open) {
        if (open) {
            Rhythm first;
            for (uint32_t i = 0; i < kHits; ++i) first.add(i * dottedMs(), (uint8_t)knockLane(), kFirstVel);
            if (left_.calls) first = left_.knock;
            left_.mine = Rhythm{};
            e = Evening{};
            e.openedAt = now;
            knock_.open(now + kSettleMs, onPorch() ? Rhythm{} : first);   // (over there nobody knocks at you: they are beside you)
        } else {
            if (knock_.turn() == Knock::Who::You && knock_.heard().n >= kLeast) left_.mine = knock_.heard();
            knock_.close();
            if (left_.mine.n) {
                left_.knock = left_.mine;
                left_.heard = false;
                left_.due = true;
                say(Toast::KnockKept);
            }
        }
        e.open = open;
    }
    if (!open) return;
    const Knock::Who was = knock_.turn();
    if (was == Knock::Who::You && knock_.heard().n >= kLeast) left_.mine = knock_.heard();
    while (const Rhythm::Hit* h = knock_.tick(now)) {
        const bool answer = e.hits > 0;
        LiveHit far{h->lane, (uint8_t)(answer ? h->vel * kFarLoud / 100 : left_.calls ? h->vel * kFirstVel / kLiveVel : h->vel), 0, 0, 0};
        if (h->added)   // theirs, so a higher voice
            far.notch = Harmony::followOf(pattern().lanes[h->lane], pj_.sounds[h->lane].role) == Follow::Free ? kHigherDrum : kHigherNotch;
        if (!left_.calls || !left_.quiet) tp_.live.push(far);
        e.farAt = now;
        e.farHit = true;
        e.heldLong = h->added;
    }
    if (was == Knock::Who::Far && knock_.turn() == Knock::Who::Nobody) {
        if (!e.hits && !e.words && !onPorch()) { e.words = true; e.wordsAt = now; }
    }
    if (onPorch() && !e.waved && knock_.turn() == Knock::Who::Nobody && now - e.openedAt >= kWaveMs && (!e.farHit || now - e.farAt >= kHandDownMs)) { e.waved = true; e.waveAt = now; }
    if (knock_.turn() == Knock::Who::Nobody && now - e.farAt >= kQuietMs) e.hour = (uint8_t)(clampi(e.hits, 0, gfx::kShoreLights) * gfx::kEveningSteps / gfx::kShoreLights);
}

void Ui::knockScene(gfx::KnockScene& s) const {
    const Evening& e = evening_;
    const uint32_t now = clock_.nowMs();
    s.ms = now;
    s.farLong = e.heldLong;
    if (e.farHit) s.farMs = now - e.farAt;
    for (int i = 0; i < e.hits && i < gfx::kKnockRings; ++i) s.ringMs[i] = now - e.ringAt[i];
    s.hits = e.hits;
    if (lastEvening()) { s.lit = gfx::kShoreLights; s.farStays = e.words || e.hits; }   // (their light is on before the cut, and on through it)
    if (e.words) {
        const uint32_t ms = now - e.wordsAt;
        const float up = ms < kWordsMs ? (float)ms / (float)kWordsMs : 1.0f;
        s.words = e.hits ? 1.0f - up : up;
    }
}

// At the start: a knock nobody has heard yet is knocked on the evening shore. On a new card it sounds; after that only its light is seen, so that no start is loud
void Ui::readKnock() {
    char text[Rhythm::kText + 1];
    const bool own = card_.readText(CardText::Knock, text, sizeof(text), false);
    if (!own && !card_.readText(CardText::Knock, text, sizeof(text), true)) return;
    if (!left_.knock.parse(text, left_.heard) || left_.heard) return;
    left_.calls = true;
    left_.quiet = own;
    setMode(Mode::Info);
    harmonyMode_.setFace(HarmonyMode::KNOCK);
}

__attribute__((noinline)) void Ui::writeKnock() {   // (its text must not lie on the stack under the rest of a pass)
    left_.due = false;   // (one try, as with the controllers: a card that takes no writes says so)
    Str<Rhythm::kText + 1> text;
    left_.knock.print(text, left_.heard);
    if (!card_.writeText(CardText::Knock, text.c_str(), (size_t)text.size()) && card_.cardProblem() != Toast::None) say(card_.cardProblem());
}

#if DBOY_PORCH
bool Ui::hushed() const { return onPorch() && evening_.cut && !tp_.playing && clock_.nowMs() - evening_.openedAt < kSaidMs; }
void Ui::porchScene(gfx::PorchScene& s) const {
    const Evening& e = evening_;
    s.ms = clock_.nowMs();
    if (e.farHit) s.theirsMs = s.ms - e.farAt;
    if (e.hits) s.yoursMs = s.ms - e.ringAt[0];
    if (e.waved) s.waveMs = s.ms - e.waveAt;
    const uint32_t on = s.ms - e.openedAt;
    if (e.open && on > kSayMs && on < kSaidMs) {
        const uint32_t edge = on - kSayMs < kSaidMs - on ? on - kSayMs : kSaidMs - on;
        s.words = edge < kWordsMs ? (float)edge / (float)kWordsMs : 1.0f;
    }
}
#endif
}  // namespace app
#endif
