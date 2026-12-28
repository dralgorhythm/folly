#include "app/Harmony.h"
#include "app/Toasts.h"
#include "app/Ui.h"

// The evening shore, on the first start and FINDS' last evening (app/Knock.h, gfx/KnockFace.cpp). The far window plays
// the lanes' own sounds, only while this page is open and the song is stopped; nothing it plays is written.
namespace app {

namespace {
constexpr uint32_t kSettleMs = 900;   // from the page's opening to the first knock
constexpr uint32_t kQuietMs = 600;   // a silence this long moves the hour on
constexpr uint32_t kWordsMs = 400;
constexpr uint32_t kHits = 3;   // a knock's hits, a dotted eighth apart
constexpr int kFarLoud = 82;   // percent of the velocity, 3.5 dB down: for a small speaker
constexpr uint8_t kFirstVel = 95;
constexpr uint32_t kHandDownMs = 500;   // after their last hit
constexpr uint32_t kWaveMs = 2600;   // from when the porch appears
[[maybe_unused]] constexpr uint32_t kSayMs = 2900, kSaidMs = 9400;   // the words are up between these
constexpr uint32_t kLampQuietMs = 12000;   // no sound and no touch
// ms from a knock: soft in and out, or it looks like a picture fault
constexpr struct {
    uint16_t until;
    uint8_t lit;
} kLampSwell[] = {{70, 1}, {220, gfx::kLampFull}, {300, 1}};
constexpr int kHigherNotch = 2, kHigherDrum = 4;   // notches up the key or chord; semitones on a drum
}   // namespace

// The snare first: even a small speaker gives it (tests/app/test_knock_level.cpp).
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
    if (evening_.open) knock_.hit(now, (uint8_t)lane, vel);   // your own light still shows the hit
    if (evening_.words && !evening_.hits) evening_.wordsAt = now;
    for (int i = gfx::kKnockRings - 1; i > 0; --i) evening_.ringAt[i] = evening_.ringAt[i - 1];
    evening_.ringAt[0] = now;
    if (evening_.hits < UINT16_MAX) ++evening_.hits;
    constexpr int kTurns = 2;   // cuts to the porch on your second hit
    if (evening_.open && lastEvening() && evening_.farHit && evening_.hits >= kTurns) {
        finds_.crossed(pj_.name);
        findsMode_.porch(true);
        findsMode_.toPorch();
        evening_.words = false;
        evening_.cut = true;
        evening_.openedAt = now;
    }
    dirty();
}

// A lane key knocks back; any other key goes HOME and does its work.
void Ui::guestGoes(bool home) {
    if (home && onKnock()) setMode(Mode::Play);   // even after a knock back: no key opens that shore
    if (!left_.calls) return;
    left_.calls = false;
    left_.due = true;
}

uint32_t Ui::dottedMs() const { return 45000u / (uint32_t)clampi(bpmOf(pj_, pattern().bpm), 60, 180); }

void Ui::lampTick(uint32_t now) {
    FarLamp& l = lamp_;
    bool sounds = tp_.playing || exportSess_.running() || show_.on;
    for (int i = 0; i < kSounds && !sounds; ++i) sounds = status_.activeVoices(i) > 0;
    if (sounds) {
        l.due = true;
        l.since = now;
    }
    int lit = 0;
    if (l.due) {
        const uint32_t quiet = (int32_t)(touchedAt_ - l.since) > 0 ? now - touchedAt_ : now - l.since,
                       each = dottedMs();
        if (quiet >= kLampQuietMs) {
            const uint32_t at = quiet - kLampQuietMs;
            if (at >= kHits * each) l.due = false;
            else
                for (const auto& s : kLampSwell)
                    if (at % each < s.until) {
                        lit = s.lit;
                        break;
                    }
        }
    }
    if (lit != l.lit) {
        l.lit = (uint8_t)lit;
        dirty();
    }
}

void Ui::knockTick(uint32_t now) {
    lampTick(now);
    if (left_.due && !tp_.playing && !exportSess_.running() && !show_.on) writeKnock();
    Evening& e = evening_;
    const bool here = knocking();
    if (here) dirty();
    const bool open = here && !tp_.playing && !exportSess_.running() && !show_.on;
    if (open != e.open) {
        if (open) {
            Rhythm first;
            for (uint32_t i = 0; i < kHits; ++i) first.add(i * dottedMs(), (uint8_t)knockLane(), kFirstVel);
            if (left_.calls) first = left_.knock;
            e = Evening{};
            e.openedAt = now;
            knock_.open(now + kSettleMs, onPorch() ? Rhythm{} : first);   // nobody knocks at you on the porch
        } else knock_.close();
        e.open = open;
    }
    if (!open) return;
    const Knock::Who was = knock_.turn();
    while (const Rhythm::Hit* h = knock_.tick(now)) {
        const bool answer = e.hits > 0;
        LiveHit far{h->lane,
                    (uint8_t)(answer            ? h->vel * kFarLoud / 100
                                  : left_.calls ? h->vel * kFirstVel / kLiveVel
                                                : h->vel),
                    0, 0, 0};
        if (h->added)
            far.notch = Harmony::followOf(pattern().lanes[h->lane], pj_.sounds[h->lane].role) == Follow::Free
                ? kHigherDrum
                : kHigherNotch;
        tp_.live.push(far);
        e.farAt = now;
        e.farHit = true;
        e.heldLong = h->added;
    }
    if (was == Knock::Who::Far && knock_.turn() == Knock::Who::Nobody) {
        if (!e.hits && !e.words && !onPorch()) {
            e.words = true;
            e.wordsAt = now;
        }
    }
    if (onPorch() && !e.waved && knock_.turn() == Knock::Who::Nobody && now - e.openedAt >= kWaveMs &&
        (!e.farHit || now - e.farAt >= kHandDownMs)) {
        e.waved = true;
        e.waveAt = now;
    }
    if (knock_.turn() == Knock::Who::Nobody && now - e.farAt >= kQuietMs)
        e.hour = (uint8_t)(clampi(e.hits, 0, gfx::kShoreLights) * gfx::kEveningSteps / gfx::kShoreLights);
}

void Ui::knockScene(gfx::KnockScene& s) const {
    const Evening& e = evening_;
    const uint32_t now = clock_.nowMs();
    s.ms = now;
    s.farLong = e.heldLong;
    if (e.farHit) s.farMs = now - e.farAt;
    for (int i = 0; i < e.hits && i < gfx::kKnockRings; ++i) s.ringMs[i] = now - e.ringAt[i];
    s.hits = e.hits;
    // their light is on before the cut, and through it
    if (lastEvening()) {
        s.lit = gfx::kShoreLights;
        s.farStays = e.words || e.hits;
    }
    if (e.words) {
        const uint32_t ms = now - e.wordsAt;
        const float up = ms < kWordsMs ? (float)ms / (float)kWordsMs : 1.0f;
        s.words = e.hits ? 1.0f - up : up;
    }
}

// A knock nobody has heard yet plays at the start, on a new card only, so no later start is loud.
void Ui::readKnock() {
    char text[Rhythm::kText + 1];
    if (card_.readText(CardText::Knock, text, sizeof(text), false) ||
        !card_.readText(CardText::Knock, text, sizeof(text), true))
        return;
    if (!left_.knock.parse(text)) return;
    left_.calls = true;
    setMode(Mode::Info);
    harmonyMode_.open(HarmonyMode::KNOCK);
}

void Ui::writeKnock() {
    left_.due = false;   // one try: a card that can't be written says so
    static constexpr char kHeard[] = "HEARD\n";
    if (!card_.writeText(CardText::Knock, kHeard, sizeof kHeard - 1) && card_.cardProblem() != Toast::None)
        say(card_.cardProblem());
}

bool Ui::hushed() const {
    return onPorch() && evening_.cut && !tp_.playing && clock_.nowMs() - evening_.openedAt < kSaidMs;
}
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
}   // namespace app
