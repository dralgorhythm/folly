// The samples' memory as the board shares it (board/SampleFeed.cpp, BoardServices.cpp): samples from below, the strip
// at the top while Folly hears something, a take between them. What nobody has is poisoned, so a read of it is a fault.
#pragma once
#include <sanitizer/asan_interface.h>

#include <random>
#include <vector>

#include "app/StripRoom.h"
#include "audio/Hearing.h"
#include "audio/Instrument.h"
#include "audio/KeepLast.h"
#include "audio/Recorder.h"

struct StripPool {
    static constexpr uint32_t kRate = 44100;
    static constexpr int kLate = 120;   // samples from a sound to its place in the line input

    audio::Hearing hearing;
    audio::Strip& strip = hearing.strip;
    std::mt19937 dice{5};
    bool pageHears = false;   // REC was opened
    int lent = 0, taken = 0, became = 0, beside = 0;

    StripPool() {
        hearing.init(own_.data(), kRate);
        shut();
    }
    ~StripPool() { ASAN_UNPOISON_MEMORY_REGION(all_.data(), all_.size() * 2); }

    int16_t* lendTake(size_t& room) {
        room = all_.size() - top_ - used_;
        ASAN_UNPOISON_MEMORY_REGION(all_.data() + used_, room * 2);
        taking_ = true;
        return all_.data() + used_;
    }
    void endTake() {
        if (taking_) taking_ = false, shut();
    }
    bool stripBack() {
        if (!top_) return false;
        strip.lend(nullptr, 0);
        top_ = 0;
        ++taken;
        if (!taking_) shut();
        return true;
    }
    // BoardServices::recLast. Null: no take
    const int16_t* last(bool inBars, bool playing, audio::Kept& k, size_t& room, float now, float& gain, int& lane) {
        int16_t* const at = lendTake(room);
        audio::Strip::Last what;
        bool there = strip.last(inBars, playing, what);
        const bool fits = there && what.frames() <= room;
        if (fits) {
            strip.stay(true);
            there = audio::copyLast(strip, what, at, k);
            strip.stay(false);
            ++beside;
        } else if (there && top_) {
            strip.freeze(true);
            audio::takeRing(strip, what, const_cast<int16_t*>(strip.ring()), at, k);
            stripBack();
            lendTake(room);
            ++became;
        } else there = false;
        if (!there) endTake();
        else gain = audio::levelParts(what, now, lane, k);
        return there ? at : nullptr;
    }
    // Every pass, as the hosts' keepListening and stripRoom. Now and then a sample comes or goes
    void listen(audio::Instrument& inst, audio::LineIn& line, bool rendering, bool recording) {
        const bool plays = inst.listens(), on = plays || (pageHears && !rendering);
        const int lane = on ? inst.hears() : -1;
        line.want(audio::LineIn::Strip, on && lane < 0);
        if (on != hearing.on() || plays != plays_ || lane != lane_ || inst.lineSide() != side_) {
            if (lane != lane_) strip.turn(inst.heardGain(), inst.hearsLane());
            hearing.listen(!on            ? audio::Hearing::Nothing
                               : lane < 0 ? audio::Hearing::Line
                                          : audio::Hearing::Lane,
                           (audio::Hearing::Channel)inst.lineSide());
            inst.hearLane(lane);
            if (plays != plays_) inst.setStrip(plays ? &strip : nullptr, kLate);
            plays_ = plays, lane_ = lane, side_ = inst.lineSide();
        }
        if (rendering) return;
        if (!hearing.on()) {
            stripBack();
            return;
        }
        if (recording) return;
        if (dice() % 900 == 0) {
            stripBack();
            used_ = dice() % (dice() % 3 ? 30 * kRate : kRate) & ~7u;
            shut();
        } else if (dice() % 40 == 0 && !(top_ && !strip.blank())) {
            stripBack();
            top_ = app::stripRoom(all_.size() - used_, kRate, 2 * kRate) & ~7u;
            if (!top_) return;
            int16_t* const at = all_.data() + all_.size() - top_;
            ASAN_UNPOISON_MEMORY_REGION(at, top_ * 2);
            strip.lend(at, (uint32_t)top_);
            ++lent;
        }
    }

   private:
    void shut() {
        ASAN_POISON_MEMORY_REGION(all_.data() + used_, (all_.size() - top_ - used_) * 2);
        ASAN_UNPOISON_MEMORY_REGION(all_.data(), used_ * 2);
    }
    std::vector<int16_t> own_ = std::vector<int16_t>(audio::Strip::kOwn),
                         all_ = std::vector<int16_t>(34 * kRate);   // under twice the longest strip
    size_t used_ = 0, top_ = 0;   // frames, of the samples and of the strip; both by eights, as ASan marks memory
    bool plays_ = false, taking_ = false;
    int lane_ = -1, side_ = 0;
};
