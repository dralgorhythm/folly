#ifndef __APP_TRANSPORT_H
#define __APP_TRANSPORT_H

#include <stdint.h>

#include <atomic>

#include "app/Model.h"   // kLanes
#include "core/Landing.h"

namespace app {

// A lane key played on HOME (design L9): the main loop posts it with the audio block and sample its press was stamped in (S07), the
// sequencer plays it in the audio interrupt at that sample of a block, so taps keep their spacing however late the main loop reads them.
struct LiveHit {
    uint8_t lane, vel;
    uint16_t frame;
    uint32_t block;
};
// One producer (the main loop), one consumer (the audio interrupt). A full ring refuses: the tap is counted as dropped, never half-posted.
class LiveHitRing {
    static constexpr uint32_t N = 16;   // count-ok: taps waiting for the next audio block, a power of two (ten fingers, with room)
    static_assert((N & (N - 1)) == 0, "a power of two");

   public:
    bool push(const LiveHit& h) {
        const uint32_t i = head_.load(std::memory_order_relaxed);
        if (i - tail_.load(std::memory_order_acquire) == N) { dropped_.fetch_add(1, std::memory_order_relaxed); return false; }
        buf_[i & (N - 1)] = h;
        head_.store(i + 1, std::memory_order_release);
        return true;
    }
    bool pop(LiveHit& h) {
        const uint32_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;
        h = buf_[t & (N - 1)];
        tail_.store(t + 1, std::memory_order_release);
        return true;
    }
    bool waiting() const { return head_.load(std::memory_order_relaxed) != tail_.load(std::memory_order_relaxed); }   // a cheap look (the consumer's)
    uint32_t dropped() const { return dropped_.load(std::memory_order_relaxed); }

   private:
    LiveHit buf_[N] = {};
    std::atomic<uint32_t> head_{0}, tail_{0}, dropped_{0};
};

// Shared with the sequencer (audio interrupt). The UI writes the requests; the sequencer owns the rest while playing.
struct Transport {
    volatile uint8_t playing = 0;
    volatile uint8_t songPlaying = 0;
    volatile uint8_t pat = 0;          // the pattern playing (and on screen)
    volatile int8_t nextPat = -1;      // queued: switches at the end of the current pattern
    volatile uint8_t fill = 0;         // FILL held (not SHIFT + FILL): what the screen previews. The sequencer acts on fillLanded
    volatile uint8_t songIdx = 0;
    volatile uint8_t clockExt = 0;     // the steps come from outside: GLOBAL's CLOCK is MIDI or SYNC
    volatile uint16_t extSteps = 0;    // steps the clock has given and the sequencer has not played
    volatile int8_t startRow = -1;     // the SONG screen is open: a START from outside plays the song from this row (the UI keeps it up to date)
    volatile uint8_t playRow = 0, repLeft = 0;
    volatile int8_t jumpTo = -1;       // a song row picked with OK while the song plays
    volatile uint16_t pstep = 0;       // step within the pattern
    volatile int32_t gstep = -1;       // steps since PLAY (swing alternates on it)
    volatile int16_t shownStep = -1;   // the step sounding now (the playhead)
    volatile uint32_t patChanges = 0;  // pattern switches made by the sequencer (the UI drops an open lock on each)
    volatile uint32_t songEnds = 0;    // a song that stops has ended
    volatile uint32_t playGen = 0;     // counts PLAY presses: a STOP + PLAY between two audio blocks is still a new start
    volatile uint32_t hitAtMs[kLanes] = {};   // when each lane last played (the layer LED flash)
    // Landings (core/Landing.h): the main loop posts, the sequencer lands each on its step line. A lane's mute flips are counted on both sides,
    // each side writing only its own counter: flips posted (the UI) and flips landed (the sequencer, from the landing's count).
    core::LandingRing landings;
    volatile uint8_t muteFlips[kLanes] = {};
    volatile uint8_t muteLanded[kLanes] = {};
    volatile uint8_t fillLanded = 0;   // the FILL key as the sequencer has it (app/Energy.h FillHold), from LandKind::Fill. The sequencer's
    volatile uint8_t energy = 1;       // and the Energy level playing now (EnergyLevel), written by the sequencer at each step line
    LiveHitRing live;   // lane keys played on HOME (L9)
};

// A mute flip (or an odd number of them) on lane `lane` is posted and has not landed: the lane will change at its step line.
inline bool mutePending(const Transport& tp, int lane) { return ((uint8_t)(tp.muteFlips[lane] - tp.muteLanded[lane]) & 1) != 0; }

}  // namespace app

#endif
