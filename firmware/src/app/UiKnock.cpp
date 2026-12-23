#include "app/Harmony.h"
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
constexpr int kFarLoud = 60;           // of 100: they are across the water
}  // namespace

// What an ending of theirs is played on beside a drum: another drum, a lighter one. Also what knocks first.
int Ui::knockVoice(int lane) const {
    for (const Role r : {Role::Perc, Role::Tom, Role::Snare, Role::Hat})
        for (int i = 0; i < kLanes; ++i)
            if (i != lane && (Role)pj_.sounds[i].role == r) return i;
    return lane < 0 ? 0 : lane;
}

void Ui::knockKey(int lane) {
    const uint8_t vel = tp_.fill ? kLiveAccent : kLiveVel;
    keyPlays(lane, LiveHit{(uint8_t)lane, vel, keyFrame_, keyBlock_, 0});
    if (!evening_.open) return;
    const uint32_t now = clock_.nowMs();
    knock_.hit(now, (uint8_t)lane, vel);
    if (evening_.words && !evening_.rings) evening_.wordsAt = now;
    for (int i = gfx::kKnockRings - 1; i > 0; --i) evening_.ringAt[i] = evening_.ringAt[i - 1];
    evening_.ringAt[0] = now;
    if (evening_.rings < gfx::kKnockRings) ++evening_.rings;
    dirty();
}

void Ui::knockTick(uint32_t now) {
    Evening& e = evening_;
    const bool here = onKnock();
    if (here) dirty();   // (the windmill turns, song or no song)
    const bool open = here && !tp_.playing && !exportSess_.running() && !show_.on;
    if (open != e.open) {
        if (open) {
            const uint32_t dotted = 45000u / (uint32_t)clampi(bpmOf(pj_, pattern().bpm), 60, 180);
            Rhythm first;
            for (uint32_t i = 0; i < kHits; ++i) first.add(i * dotted, (uint8_t)knockVoice(-1), kLiveVel);
            e = Evening{};
            knock_.open(now + kSettleMs, first);
        } else {
            knock_.close();
        }
        e.open = open;
    }
    if (!open) return;
    const Knock::Who was = knock_.turn();
    while (const Rhythm::Hit* h = knock_.tick(now)) {
        LiveHit far{h->lane, (uint8_t)(h->vel * kFarLoud / 100), 0, 0, 0};
        if (h->added) {   // theirs, so a higher voice: up the key on a lane that has one, else a lighter drum
            if (Harmony::followOf(pattern().lanes[h->lane], pj_.sounds[h->lane].role) == Follow::Free) far.lane = (uint8_t)knockVoice(h->lane);
            else far.notch = 2;
        }
        tp_.live.push(far);
        e.farAt = now;
        e.farHit = true;
        e.heldLong = h->added;
    }
    if (was == Knock::Who::Far && knock_.turn() == Knock::Who::Nobody) {
        if (e.rings) e.answered = true;
        else if (!e.words) { e.words = true; e.wordsAt = now; }
    }
    if (e.answered && knock_.turn() == Knock::Who::Nobody && now - e.farAt >= kQuietMs) {
        e.answered = false;
        if (e.hour < gfx::kEveningSteps) ++e.hour;
    }
}

void Ui::knockScene(gfx::KnockScene& s) const {
    const Evening& e = evening_;
    const uint32_t now = clock_.nowMs();
    s.ms = now;
    s.farLong = e.heldLong;
    if (e.farHit) s.farMs = now - e.farAt;
    for (int i = 0; i < e.rings; ++i) s.ringMs[i] = now - e.ringAt[i];
    s.played = e.rings > 0;
    if (e.words) {
        const uint32_t ms = now - e.wordsAt;
        const float up = ms < kWordsMs ? (float)ms / (float)kWordsMs : 1.0f;
        s.words = e.rings ? 1.0f - up : up;
    }
}
}  // namespace app
#endif
