#include "board/SampleFeed.h"

#include <string.h>

#include "app/PresetFile.h"
#include "app/PresetSound.h"
#include "app/SongSwap.h"
#include "app/StripRoom.h"
#include "app/Toasts.h"
#include "audio/CardBanks.h"
#include "board/BoardServices.h"
#include "board/Card.h"
#include "board/Device.h"
#include "board/Session.h"
#include "main.h"

using namespace device;

namespace board {

static int notFitting = -1;
// ready when the samples of its first Ground are in memory, or never will be
static const app::Project* waiting = nullptr;
static bool waitingReady = false;
static int16_t laneHeard[app::kLanes];   // the sample each lane last had in memory, + 1; 0: none

static int auditionWanted = -1;
static int previewed = -1;   // the sample of the preset being listened to, until it is in memory
static bool auditionHeard = true;
static board::Card::Load auditionLoad = board::Card::Load::Ok;
static struct {
    int lane, preset;   // the lane that waits for the sample, + 1; 0: none
    uint32_t fadesFrom;
    bool fades;   // hits that read what is written next
} gTrial;

// As the sound is made outside the hold, the interrupt waits for a copy of it only. The preset must be read: with this
// much on the stack, the card is too deep.
__attribute__((noinline)) static bool presetOnTrial() {
    app::Sound so;
    app::FxSettings fx;
    if (!app::presetSound(*project, gTrial.lane - 1, gTrial.preset, so, fx)) return false;
    boardServices().trySound(gTrial.lane - 1, so, fx);
    return true;
}
static void sampleOnTrial(int sample) {
    const app::AudioHold hold(boardServices());
    instrument.trySample(gTrial.lane - 1, sample);
}

bool auditionPump() {
    if (auditionWanted < 0) return false;
    if (gTrial.fades) {
        if (!instrument.stopsTaken()) gTrial.fadesFrom = HAL_GetTick();
        if (HAL_GetTick() - gTrial.fadesFrom < 8) return false;
        gTrial.fades = false;
    }
    // a sample just put on a lane leaves the buffer before it is written over
    if (const int own = board::card.auditionHolds(*samples, *project); own >= 0 && !recording()) {
        need(own);
        if (board::card.reading()) return false;
    }
    const board::Card::Load r = board::card.auditionSome(*samples, auditionWanted);
    if (r == board::Card::Load::More) {
        const int16_t *lo, *hi;
        if (board::card.auditionTook(lo, hi)) {
            instrument.stopReading(lo, hi, false);
            gTrial.fades = true;
            gTrial.fadesFrom = HAL_GetTick();
        }
        return false;
    }
    const bool there = r == board::Card::Load::Ok;
    if (gTrial.lane) {
        const bool sound = there && gTrial.preset >= 0 && app::presetLoad(gTrial.preset) && presetOnTrial();
        if (!sound) sampleOnTrial(there && gTrial.preset < 0 ? auditionWanted : -1);
    } else if (there && auditionHeard) instrument.auditionSample(auditionWanted);
    auditionLoad = r;
    auditionWanted = -1;
    return true;
}
void auditionStart(int s, bool heard) {
    auditionLoad = board::Card::Load::Ok;
    auditionWanted = s;
    auditionHeard = heard;
    gTrial.lane = 0;
}
void auditionTry(int s, int part, int preset) {
    auditionStart(s, false);
    gTrial.lane = part + 1;
    gTrial.preset = preset;
}
void auditionUntried() { gTrial.lane = 0; }
void previewNeeds(int sample) {
    previewed = sample;
    if (sample >= 0 && !recording() && need(sample)) previewed = -1;
}
app::Toast auditionProblem() {
    switch (auditionLoad) {
        case board::Card::Load::Ok: return app::Toast::None;
        // the audition buffers got no memory: a long sample is cut, not refused
        case board::Card::Load::Full: return app::Toast::TooLongToPreview;
        case board::Card::Load::NoCard: return app::Toast::NoCard;
        default: return app::Toast::FileUnreadable;
    }
}

// With no room for both, the lane is silent until the new one is in. True: there was one, so try again.
static bool letGoStandIn(int i) {
    const int had = samples->items[i].standIn;
    if (!had) return false;
    samples->items[i].standIn = 0;
    for (int16_t& heard : laneHeard)
        if (heard == had) heard = 0;
    return true;
}

static void faded() {   // the audio interrupt has the request, and its fades are over (6 ms)
    const uint32_t t0 = HAL_GetTick();
    while (!instrument.stopsTaken() && HAL_GetTick() - t0 < 100) {}
    HAL_Delay(8);
}

static void pack() {
    board::card.liftCache(*samples, *project);
    instrument.stopSamplers();
    faded();
    board::card.packCache(*samples);
}
bool packSamples() {
    if (!board::card.canEvict(*samples, *project)) return false;
    pack();
    return true;
}

bool stripBack() {
    if (!board::card.top()) return false;
    {
        const app::AudioHold hold(boardServices());
        hearing.strip.lend(nullptr, 0);
    }
    board::card.giveTop();
    return true;
}

// The strip has the samples' room that no lane needs, a second after the last sample came. Once there is sound on it,
// it keeps what it has.
void stripRoom(uint32_t now) {
    if (rendering) return;   // Folly hears nothing then, but keeps what it heard
    if (!hearing.on()) {
        stripBack();
        return;
    }
    if (recording() || waiting || board::card.reading() || now - board::card.movedAt() < 1000) return;
    if (board::card.top() && !hearing.strip.blank()) return;
    const uint32_t rate = (uint32_t)AUDIO_SAMPLE_RATE,
                   bar = rate * 240u /
        (uint32_t)app::tempoHeard(*project, transport, project->grounds[transport.pat].bpm);
    uint32_t frames = app::stripRoom(board::card.topFree(*samples, *project), rate, bar);
    if (!transport.playing) {
        const uint32_t packed = app::stripRoom(board::card.topFree(*samples, *project, true), rate, bar);
        if (packed > frames && packed > board::card.top()) {
            stripBack();
            pack();
            frames = packed;
        }
    }
    if (frames <= board::card.top()) return;
    stripBack();
    const int16_t *lo, *hi;
    int16_t* const at = board::card.takeTop(*samples, frames, lo, hi);
    if (lo != hi) {
        instrument.stopReading(lo, hi);
        faded();
    }
    const app::AudioHold hold(boardServices());
    hearing.strip.lend(at, frames);
}

// If the cache is full, samples the project no longer uses make way, but a GRAIN lane's notes end. False: no card, no
// room at all, or still being read.
bool need(int i) {
    // Memory can come free without notice, so it is tried again; only the first failure is shown.
    static uint32_t triedAt = 0;
    const bool again = i == notFitting;
    if (again && HAL_GetTick() - triedAt < 2000) return true;
    triedAt = HAL_GetTick();
    const auto noRoom = [&] {
        notFitting = i;
        if (!again) ui->say(app::Toast::SampleMemoryFull);
        return false;
    };
    board::Card::Load r = board::card.loadSome(*samples, i);
    if (r == board::Card::Load::Full) {
        if (board::card.canEvict(*samples, *project)) {
            const int16_t *lo, *hi;
            if (board::card.makeHole(*samples, *project, lo, hi)) {
                instrument.stopReading(lo, hi);
                faded();
            } else pack();
            r = board::card.loadSome(*samples, i);
        }
        if (r == board::Card::Load::Full && board::card.fitsWithoutTop()) {
            stripBack();
            r = board::card.loadSome(*samples, i);
        }
        if (r == board::Card::Load::Full) return letGoStandIn(i) ? false : noRoom();
    }
    if (again) notFitting = -1;
    return r != board::Card::Load::NoCard && r != board::Card::Load::More;
}

void keepLanesSounding() { app::keepLanesSounding(*project, *samples, laneHeard); }

// A lane's own, and a step's sample lock (key 0). False: stop trying for now.
static bool needGround(const app::Project& pj, const app::Ground& g) {
    for (int l = 0; l < app::kLanes; ++l) {
        if (!core::playsSample(pj.sounds[l].engine)) continue;
        if (!need(pj.sounds[l].params[0])) return false;
        for (int k = 0; k < g.nLocks; ++k) {
            const app::StepLock& sl = g.locks[k];
            if (sl.pos / app::kMaxSteps == l && sl.key == 0 && !need(sl.value)) return false;
        }
    }
    return true;
}

// A sample that will not fit is skipped (need() has said so): the kit lands without it.
static bool needKit(const app::Kit& k) {
    for (int l = 0; l < app::kLanes; ++l) {
        if (!core::playsSample(k.sounds[l].engine)) continue;
        const int i = k.sounds[l].params[0];
        if (!need(i) && notFitting != i) return false;
    }
    return true;
}

constexpr uint32_t kKitWaitMs = 4000;

// The samples of the pattern on screen and of a queued one, before they play; then those of the waiting song.
void loadNeededSamples() {
    app::KitSwapLog& ks = transport.kit;
    static uint32_t kitSince = 0;
    static bool kitWaits = false;
    if (ks.unread && !kitWaits) kitSince = HAL_GetTick();
    kitWaits = ks.unread;
    // Called off, or too long on its way: it lands with the samples it has.
    if (ks.unread && (!app::kitPending(ks) || HAL_GetTick() - kitSince > kKitWaitMs)) ks.unread = false;
    if (auditionWanted >= 0) return;
    if (recording()) return;   // a recording is in the free memory: nothing may move until it ends
    const int pats[] = {transport.pat, transport.nextPat};
    for (int pi : pats)
        if (pi >= 0 && !needGround(*project, project->grounds[pi])) return;
    if (ks.unread && needKit(*ks.staged)) ks.unread = false;
    if (waiting && !waitingReady && needGround(*waiting, waiting->grounds[app::songswap::startOf(*waiting).ground]))
        waitingReady = true;
    // The kit of the song's next slot: only the main loop stages it, so it does not change during the read.
    app::SongKitLog& sk = transport.songKit;
    if (sk.fed != sk.asks && transport.kit.staged && needKit(*transport.kit.staged)) sk.fed = sk.asks;
    if (app::kitPending(ks) || (waiting && !waitingReady) || sk.fed != sk.asks) return;
    if (previewed >= 0 && !need(previewed)) return;
    previewed = -1;
    board::card.letGoRead();   // an open read holds up every keep, and a lane, a kit or a cursor may have moved on
}

void songWaits(const app::Project* pj) {
    waiting = pj;
    waitingReady = false;
    if (pj) notFitting = -1;
}
bool songReady() { return !waiting || waitingReady; }
bool songLost() {
    return waiting && !waitingReady && !board::card.mounted() && !recording() &&
        !needGround(*waiting, waiting->grounds[app::songswap::startOf(*waiting).ground]);
}

void feedNewSong() {
    memset(laneHeard, 0, sizeof(laneHeard));
    notFitting = -1;
}

// PRISM's card banks: the project's and a preview's, a few a pass (32 KB each)
static uint32_t wavesDirtyAt = 0;   // 0: nothing pending
static int16_t previewCardBanks[audio::kBanksPerSound];   // kept until the preset is left
static int previewCardBankCount = 0;
constexpr int kCardBanksPerPass = 4;
static void loadCardBanks() {
    if (!cardBanks || recording()) return;
    int16_t ids[audio::kCardBanksWanted];
    int n = audio::cardBanksOf(*project, ids);
    for (int i = 0; i < previewCardBankCount; ++i) ids[n++] = previewCardBanks[i];
    for (int i = 0; i < kCardBanksPerPass && !cardBanks->want(ids, n); ++i) {}
}

void loadNeededWaves() { loadCardBanks(); }

void wavesChangedAt(uint32_t now) {
    wavesDirtyAt = now + 120;
    if (wavesDirtyAt == 0) wavesDirtyAt = 1;
}
void wavesSettled(uint32_t now) {
    if (wavesDirtyAt && (int32_t)(now - wavesDirtyAt) >= 0) {
        wavesDirtyAt = 0;
        loadNeededWaves();
    }
}
void previewBanks(const int16_t* params) {
    previewCardBankCount = params ? audio::addCardBanks(params, previewCardBanks, 0) : 0;
}

}   // namespace board
