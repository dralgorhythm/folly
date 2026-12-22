#include "board/SampleFeed.h"

#include <string.h>

#include "app/PresetFile.h"
#include "app/Toasts.h"
#include "audio/CardBanks.h"
#include "board/Card.h"
#include "board/Device.h"
#include "main.h"

using namespace device;

namespace board {

static int notFitting = -1;   // a sample that did not fit even after eviction: not tried again until the next project load
static int16_t laneHeard[app::kLanes];   // the sample each lane last had in memory, + 1; 0: none in this song

// The sample asked to be heard, read a few ms a pass (Card::auditionSome) and played once it is whole: the loop that reads is the one that polls the keys.
static int auditionWanted = -1;
static bool auditionHeard = true;   // false: only read (a board session's browsing)
static board::Card::Load auditionLoad = board::Card::Load::Ok;
bool auditionPump() {   // true: it has just ended, well or not
    if (auditionWanted < 0) return false;
    const board::Card::Load r = board::card.auditionSome(*samples, auditionWanted);
    if (r == board::Card::Load::More) return false;
    if (r == board::Card::Load::Ok && auditionHeard) instrument.auditionSample(auditionWanted);
    auditionLoad = r;
    auditionWanted = -1;
    return true;
}
void auditionStart(int s, bool heard) {
    auditionLoad = board::Card::Load::Ok;
    auditionWanted = s;
    auditionHeard = heard;
}
app::Toast auditionProblem() {
    switch (auditionLoad) {
        case board::Card::Load::Ok: return app::Toast::None;
        case board::Card::Load::Full: return app::Toast::TooLongToPreview;   // more than an audition buffer holds, about 12 s (it can still play on a lane)
        case board::Card::Load::NoCard: return app::Toast::NoCard;
        default: return app::Toast::FileUnreadable;
    }
}

// With no room for both, the lane gives up the sample it had: silent until the new one is whole. True: there was one, so it is worth another try.
static bool letGoStandIn(int i) {
    const int had = samples->items[i].standIn;
    if (!had) return false;
    samples->items[i].standIn = 0;
    for (int16_t& heard : laneHeard) if (heard == had) heard = 0;
    return true;
}

// One sample into the cache. If the cache is full, samples the project no longer uses make way for it; what plays from the others plays on
// (but a GRAIN lane's notes, which end). False: stop trying for now (no card, no room at all, or it is still being read).
bool need(int i) {
    // (memory comes back without anyone saying so: a wavetable's slot retires a while after its last note. So it is tried again, and only the first time says so)
    static uint32_t triedAt = 0;
    const bool again = i == notFitting;
    if (again && HAL_GetTick() - triedAt < 2000) return true;
    triedAt = HAL_GetTick();
    const auto noRoom = [&] { notFitting = i; if (!again) ui->say(app::Toast::SampleMemoryFull); return false; };
    board::Card::Load r = board::card.loadSome(*samples, i);
    if (r == board::Card::Load::Full) {
        if (!board::card.canEvict(*samples, *project)) return letGoStandIn(i) ? false : noRoom();
        const auto faded = [] {   // the audio interrupt has the request, and what it fades is silent (6 ms)
            const uint32_t t0 = HAL_GetTick();
            while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
            HAL_Delay(8);
        };
        const int16_t *lo, *hi;
        if (board::card.makeHole(*samples, *project, lo, hi)) {
            instrument.stopReading(lo, hi);
            faded();
        } else {   // the project's own samples lie in the way: they close up, and until they have, no sampler lane plays
            board::card.liftCache(*samples, *project);
            instrument.stopSamplers();
            faded();
            board::card.packCache(*samples);
        }
        r = board::card.loadSome(*samples, i);
        if (r == board::Card::Load::Full) return letGoStandIn(i) ? false : noRoom();
    }
    if (again) notFitting = -1;
    return r != board::Card::Load::NoCard && r != board::Card::Load::More;   // (More: the rest on the next passes.) a bad file is marked and skipped, the rest still load
}

// A lane whose sample was just changed plays the one it had until the new one is whole (SampleItem::standIn).
void keepLanesSounding() {
    for (int l = 0; l < app::kLanes; ++l) {
        const app::Sound& so = project->sounds[l];
        const int want = so.params[0];
        if (so.engine != core::unit::Sampler || want < 0 || want >= samples->count) continue;
        if (samples->items[want].data) laneHeard[l] = (int16_t)(want + 1);
        else samples->items[want].standIn = (uint16_t)(samples->items[want].bad ? 0 : laneHeard[l]);
    }
}

// The samples the pattern on screen (and a queued one) needs, loaded before they are played: a lane moved to the sampler part, a
// sample picked with a knob, a sample lock.
void loadNeededSamples() {
    if (auditionWanted >= 0) return;   // (one read at a time, and what someone waits to hear goes first)
    if (recording()) return;   // (a recording is in the free memory: nothing moves until it ends)
    const int pats[] = {transport.pat, transport.nextPat};
    for (int pi : pats) {
        if (pi < 0) continue;
        const app::Ground& g = project->grounds[pi];
        for (int l = 0; l < app::kLanes; ++l) {
            if (!core::playsSample(project->sounds[l].engine)) continue;
            if (!need(project->sounds[l].params[0])) return;
            for (int k = 0; k < g.nLocks; ++k) {   // a step's sample lock (value 0)
                const app::StepLock& sl = g.locks[k];
                if (sl.pos / app::kMaxSteps == l && sl.key == 0 && !need(sl.value)) return;
            }
        }
    }
}

void feedNewSong() {
    memset(laneHeard, 0, sizeof(laneHeard));
    notFitting = -1;
}

// ---- PRISM's card banks: the project's and a preview's, a few a pass (one bank is 32 KB from the card)
static uint32_t wavesDirtyAt = 0;                            // a preset or the WAVE knob changed: look once the knob has settled (0: nothing pending)
static uint32_t previewBanksUntil = 0;                       // the browsed preset's card bank is kept in memory while it plays
static int16_t previewCardBanks[audio::kBanksPerSound];   // the card banks of the PRISM preset being browsed (kept while previewBanksUntil)
static int previewCardBankCount = 0;
constexpr int kCardBanksPerPass = 4;
static void loadCardBanks(uint32_t now) {
    if (!cardBanks || recording()) return;
    int16_t ids[audio::kCardBanksWanted];
    int n = audio::cardBanksOf(*project, ids);
    if ((int32_t)(previewBanksUntil - now) > 0) for (int i = 0; i < previewCardBankCount; ++i) ids[n++] = previewCardBanks[i];
    for (int i = 0; i < kCardBanksPerPass && !cardBanks->want(ids, n); ++i) {}
}

void loadNeededWaves() { loadCardBanks(HAL_GetTick()); }

void wavesChangedAt(uint32_t now) { wavesDirtyAt = now + 120; if (wavesDirtyAt == 0) wavesDirtyAt = 1; }
void wavesSettled(uint32_t now) {
    if (wavesDirtyAt && (int32_t)(now - wavesDirtyAt) >= 0) { wavesDirtyAt = 0; loadNeededWaves(); }
}
void previewBanks(uint32_t now, const int16_t* params) {
    previewBanksUntil = now + 4000;
    previewCardBankCount = params ? audio::addCardBanks(params, previewCardBanks, 0) : 0;
}

}  // namespace board
