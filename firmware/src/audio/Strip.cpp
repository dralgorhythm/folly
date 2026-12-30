#include "audio/Strip.h"

#include <string.h>

namespace audio {

static constexpr float kFloor = 0.002f;   // -54 dB: never a sound below it
static constexpr float kNoiseMost = 0.004f;   // more than that is played, however even it is
static constexpr float kOverNoise = 2.5f;
static constexpr uint32_t kNoiseOver = 2048;   // samples: more than a round of the mains' hum
static constexpr uint32_t kGateHolds = 5;   // a part of a second: over a low note's dips
static constexpr float kGateFade = 0.15f;   // seconds, to 1 / e
// an outside clock's bars differ by less than one part in this many; a tempo turned by hand by more
static constexpr uint32_t kSameBar = 256;

void Strip::init(int16_t* own, uint32_t rate) {
    own_ = own;
    rate_ = rate;
    lend(nullptr, 0);
}

void Strip::lend(int16_t* ring, uint32_t frames) {
    ring_ = ring ? ring : own_;
    size_ = ring ? frames : kOwn;
    to_ = 0;
    start_ = end_;
    nLines_ = nMarks_ = nTurns_ = 0;
    due_ = -1;
    playing_ = barLoud_ = heard_ = false;
    most_ = 0.0f;
    open_ = 1.0f;
    low_ = lowBefore_ = 1.0f;
    mostFor_ = lowFor_ = quiet_ = 0;
    frozen_ = stays_ = fromStop_ = false;
    hush_ = rate_;   // the first sound begins one
}

void Strip::block(const float* x, int frames, const BarNow& now, int late) {
    if (!ring_ || frozen_) return;
    if (!now.playing) {
        // a rest counts from STOP
        if (playing_) quiet_ = 0;
        due_ = -1;
    } else if (now.at >= 0) {
        due_ = now.at + late;
        bar_ = now.bar;
    }
    playing_ = now.playing;
    const float most = sane(), fit = lane_ ? 1.0f / kLaneWhole : 1.0f;
    float peak = 0.0f;
    for (int i = 0; i < frames; ++i) {
        const float m = x[i] < 0.0f ? -x[i] : x[i];
        if (m > peak && m < most) peak = m;
    }
    const float to = gateTo(peak, frames);
    if (to == 1.0f && open_ == 1.0f)
        for (int i = 0; i < frames; ++i) put(x[i] * fit);
    else {
        const float by = (to - open_) / (float)frames;
        for (int i = 0; i < frames; ++i) put(x[i] * fit * (open_ += by));
        open_ = to;
    }
    keepWithin();
    judge(peak, frames);
}

// It opens within the block that holds the sound's beginning, so nothing comes late
float Strip::gateTo(float peak, int frames) const {
    if (!gated_ || peak > leastSound() || hush_ < rate_ / kGateHolds) return 1.0f;
    const float to = open_ * (1.0f - (float)frames / (kGateFade * (float)rate_));
    return to > 1e-4f ? to : 0.0f;
}

inline void Strip::put(float x) {
    if (due_ >= 0 && due_-- == 0) noteLine();
    if (!(x > -4.0f && x < 4.0f)) x = 0.0f;   // sane()
    ring_[to_] = (int16_t)(x >= 1.0f ? 32767 : x <= -1.0f ? -32767 : (int32_t)(x * 32767.0f));
    if (++to_ >= size_) to_ = 0;
    ++end_;
}

// The first place it holds moves on, or a step back would promise samples that were written over
inline void Strip::keepWithin() {
    if (end_ - start_ > size_) start_ = end_ - size_;
    while (nMarks_ && !holds(mark(nMarks_ - 1).at)) --nMarks_;
    while (nTurns_ && end_ - turn_[0].at > held()) dropTurn();
}

void Strip::back(uint32_t frames) {
    keepWithin();
    end_ -= frames;
    for (int i = 0; i < nTurns_; ++i)   // what it goes over again is the new source's
        if ((int32_t)(turn_[i].at - end_) > 0) turn_[i].at = end_;
    to_ = to_ >= frames ? to_ - frames : to_ + size_ - frames;
}

void Strip::dropTurn(int i) {
    for (++i; i < nTurns_; ++i) turn_[i - 1] = turn_[i];
    --nTurns_;
}

void Strip::turn(float gain, int lane) {
    if (!heard_ || (nTurns_ && turn_[nTurns_ - 1].at == end_)) return;   // nothing came since
    if (nTurns_ == kTurns) {   // two parts taken for one must be held alike
        int i = kTurns;
        uint32_t least = ~0u, from = start_;
        for (int k = 0; k < kTurns; from = turn_[k++].at)   // of those the shortest, which a knob went over
            if (const uint32_t n = turn_[k].at - from;
                n < least && wholeOf(turn_[k].lane) == wholeOf(k + 1 < kTurns ? turn_[k + 1].lane : lane))
                least = n, i = k;
        if (i == kTurns) start_ = turn_[i = 0].at;   // none are: the oldest goes
        dropTurn(i);
        keepWithin();
    }
    turn_[nTurns_++] = {end_, gain, (int8_t)lane};
}

void Strip::noteLine() {
    if (nLines_) line_[nLines_ - 1].loud = barLoud_;
    barLoud_ = false;
    // the song went elsewhere
    if (nLines_ && bar_ != line_[nLines_ - 1].bar + 1) nLines_ = 0;
    if (nLines_ >= 2) {
        const Line &a = line_[nLines_ - 2], &b = line_[nLines_ - 1];
        const uint32_t was = b.at - a.at, is = end_ - b.at;
        if ((is > was ? is - was : was - is) > was / kSameBar) line_[0] = b, nLines_ = 1;
        else if (!stays_ && !a.loud && !b.loud && end_ - a.at < size_) {
            // over the second quiet bar again. The sounds before keep the numbers of the bars they were played in
            back(is);
            line_[nLines_ - 1].bar = bar_;
            return;
        }
    }
    if (nLines_ == kLines) memmove(line_, line_ + 1, sizeof line_ - sizeof line_[0]), --nLines_;
    line_[nLines_++] = {end_, bar_, false};
}

Strip::Mark& Strip::addMark(uint32_t at) {
    if (nMarks_ < kMarks) ++nMarks_;
    number_ = (uint8_t)(number_ % 127 + 1);
    return mark_[++newest_ % kMarks] = Mark{at, 0.0f, 0.0f, number_, Unknown};
}

const Strip::Mark* Strip::numbered(int number) const {
    const int ago = (number_ + 127 - number) % 127;
    return number > 0 && number <= 127 && ago < nMarks_ ? &mark(ago) : nullptr;
}

bool Strip::last(bool inBars, bool playing, Last& out) const {
    out = Last{};
    if (!heard_) return false;
    for (int i = 0; i < nTurns_; ++i) out.turn[i] = turn_[i];
    out.turns = nTurns_;
    if (inBars && (playing || !fromStop_)) {
        int end = nLines_ - 1;   // the line where the last bar with sound in it ends
        while (end > 0 && !line_[end - 1].loud) --end;
        int n = end < Last::kMost ? end : Last::kMost;
        while (n > 0 && !holds(line_[end - n].at)) --n;
        if (n > 0) {
            for (int i = 0; i <= n; ++i) out.line[i] = line_[end - n + i].at;
            out.bars = n;
            // counted back from the end: a rest between them moved the numbers of the bars before it
            out.firstBar = line_[end - 1].bar - (n - 1);
            return true;
        }
    }
    if (inBars && playing) return false;
    uint32_t ago = end_ - soundFrom_ + rate_ / 20;
    if (ago > held()) ago = held();
    out.line[0] = end_ - ago;
    const uint32_t tail = end_ - soundTo_ < rate_ / 2 ? end_ - soundTo_ : rate_ / 2;
    out.line[1] = soundTo_ + tail;
    const uint32_t frames = out.line[1] - out.line[0];
    return frames <= ago && frames > rate_ / 10;
}

float Strip::leastSound() const {
    const float noise = low_ < lowBefore_ ? low_ : lowBefore_;
    return noise <= kNoiseMost && noise * kOverNoise > kFloor ? noise * kOverNoise : kFloor;
}

// What of the block was a sound, and the rest while stopped
void Strip::judge(float peak, int frames) {
    const bool sound = peak > leastSound();
    if (peak > most_) most_ = peak;
    if ((mostFor_ += (uint32_t)frames) >= kNoiseOver) {
        if (most_ < low_) low_ = most_;
        most_ = 0.0f;
        mostFor_ = 0;
    }
    if ((lowFor_ += (uint32_t)frames) >= 15 * rate_) {
        lowFor_ = 0;
        lowBefore_ = low_;
        low_ = 1.0f;
    }
    if (sound) {
        if (hush_ >= rate_) {
            soundFrom_ = end_ - (uint32_t)frames;
            fromStop_ = !playing_;
        }
        soundTo_ = end_;
        quiet_ = hush_ = 0;
        barLoud_ = heard_ = true;
    } else {
        quiet_ += (uint32_t)frames;
        if (hush_ < rate_) hush_ += (uint32_t)frames;
        if (!playing_ && !stays_ && quiet_ >= 3 * rate_ && held() > 3 * rate_) {   // over the last quiet second again
            quiet_ -= rate_;
            back(rate_);
        }
    }
}

}   // namespace audio
