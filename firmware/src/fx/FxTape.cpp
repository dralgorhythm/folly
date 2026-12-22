#include "fx/FxTape.h"

#include "fx/FxRepeat.h"

namespace fx {

namespace {
constexpr int kNear = 2;            // the closest the head comes: the curve through four samples needs one newer than the two it reads between
constexpr int kReach = 4;           // count-ok: frames behind the write head that a read at kNear touches
constexpr float kQuiet = 0.125f;    // under this speed the level falls with it (a head hears movement: a stopped tape is silent)
constexpr float kDriftRatio = 0.618f, kDriftPart = 0.35f;   // a second, slower wow: the two never line up, so it never sounds like a vibrato
constexpr float kSlack = 0.025f;     // seconds of the ring a stop leaves free: a wobble's own distance (20 ms at most) and the fades
constexpr float kTwoPi = 6.2831853f;

float sine(float phase) {   // phase -1..1 is one turn; a parabola and its correction, within 0.1%
    const float p = 4.0f * phase * (1.0f - fabsf(phase));
    return p + 0.225f * (p * fabsf(p) - p);
}
float turn(float& phase, float hz, float sr, int n) {
    phase += 2.0f * hz * (float)n / sr;
    if (phase >= 1.0f) phase -= 2.0f;
    return sine(phase);
}
}  // namespace

void FxTape::prepare(float sampleRate, int16_t* ring, int frames) {
    sr_ = sampleRate;
    ring_ = ring;
    size_ = frames;
    w_ = 0;
    depth_.setTime(kGlideMs, sampleRate, 1e-3f);
    stop();
}

void FxTape::stop() {
    mode_ = want_ = OFF;
    xf_ = 0;
    speed_ = 1.0f;
    depth_.snap(0.0f);
}

void FxTape::set(int amount, int bpm) {
    const int stop = FxRepeat::stopOf(amount);
    want_ = stop == FxRepeat::OFF ? OFF : amount < 0 ? STOP : WOBBLE;
    if (want_ == STOP) {   // from full speed to still in two of REPEAT's slices; the head ends half as far behind, which the ring must hold
        const float len = 2.0f * sr_ * 60.0f / (float)bpm / (float)(1 << (stop - FxRepeat::QUARTER)), most = 2.0f * ((float)size_ - kSlack * sr_);
        brake_ = 1.0f / fminf(len, most);
    }
    const float x = (float)amount * 0.001f;
    depth_.set(want_ == WOBBLE ? x * (0.3f + 0.7f * x) : 0.0f);
}

// Where the wobble wants the head n samples from now
float FxTape::wobbleLag(int n) {
    const float d = depth_.advance(n);
    const float wow = turn(wow_, kWowHz, sr_, n) * (1.0f - kDriftPart) + turn(drift_, kWowHz * kDriftRatio, sr_, n) * kDriftPart;
    const float flutter = turn(flutter_, kFlutterHz, sr_, n);
    return (float)kNear + d * sr_ * (kWow / (kTwoPi * kWowHz) * (1.0f + wow) + kFlutter / (kTwoPi * kFlutterHz) * (1.0f + flutter));
}

// block rate: what the tape does next
void FxTape::steer(int n) {
    if (xf_ == 0) {
        if (mode_ == LEAVE) mode_ = OFF;
        if (mode_ == OFF && want_ != OFF) {
            mode_ = want_;
            speed_ = 1.0f;
            lag_ = kNear;
            part_ = 0.0f;
            depth_.jump(0.0f);
            xf_ = kFade;
        } else if (mode_ == STOP && want_ != STOP) {   // let go: the mix straight back (a wobble starts after it)
            mode_ = LEAVE;
            xf_ = kFade;
        } else if (mode_ == WOBBLE && want_ == OFF && depth_.held()) {   // home: the head is as near as it gets
            mode_ = LEAVE;
            xf_ = kFade;
        } else if (mode_ == WOBBLE && want_ == STOP) {
            mode_ = STOP;
            speed_ = 1.0f;
        }
    }
    if (mode_ == WOBBLE) slope_ = (wobbleLag(n) - ((float)lag_ + part_)) / (float)n;
    else slope_ = 1.0f - speed_;
}

void FxTape::process(float* l, float* r, int n) {
    const bool was = mode_ != OFF && !(mode_ == LEAVE && xf_ == 0);
    steer(n);
    if (mode_ == OFF) return;
    if (mode_ == STOP && speed_ == 0.0f && xf_ == 0) {   // still: silence until it is let go
        for (int i = 0; i < n; ++i) l[i] = r[i] = 0.0f;
        return;
    }
    if (!was)   // the tape starts here: the few frames behind the first are the first
        for (int k = 1; k <= kReach; ++k) {
            ring_[at(w_ - k) * 2] = store16(l[0]);
            ring_[at(w_ - k) * 2 + 1] = store16(r[0]);
        }
    // the loop's state in locals: the mix it writes could be anything to the compiler, which would read every member again each sample
    int16_t* const ring = ring_;
    const int size = size_;
    const bool leave = mode_ == LEAVE;
    const float brake = mode_ == STOP ? brake_ : 0.0f;
    int w = w_, lag = lag_, xf = xf_;
    float part = part_, slope = slope_, speed = speed_;
    for (int i = 0; i < n; ++i) {
        const float inL = l[i], inR = r[i];
        ring[w * 2] = store16(inL);
        ring[w * 2 + 1] = store16(inR);
        int k = w - lag;   // the frame the head has just passed; it reads between that and the one before
        if (k < 0) k += size;
        const int16_t* f[4];   // count-ok: the four frames the curve goes through, newest first
        if (k >= 2 && k + 1 < size) {
            const int16_t* const q = ring + k * 2;
            f[0] = q + 2; f[1] = q; f[2] = q - 2; f[3] = q - 4;   // count-ok: L and R interleaved
        } else for (int j = 0; j < 4; ++j) f[j] = ring + (k + 1 - j < 0 ? k + 1 - j + size : k + 1 - j == size ? 0 : k + 1 - j) * 2;   // count-ok: as above, over the ring's end
        // the curve's weights, once for both sides (Hermite: between f[1], part 0, and f[2], part 1), with the ring's scale and the level in them
        const float t = part, t2 = t * t, t3 = t2 * t;
        float x = speed < kQuiet ? speed * (1.0f / (kQuiet * kStore16)) : 1.0f / kStore16, dry = 0.0f;
        if (xf > 0) {
            const float u = (float)xf * (1.0f / (float)kFade), left = u * u * (3.0f - 2.0f * u);   // (no corner: one side may be silence)
            dry = leave ? 1.0f - left : left;
            x *= 1.0f - dry;
            --xf;
        } else if (leave) {   // the rest of the block is the mix
            x = 0.0f;
            dry = 1.0f;
        }
        const float h0 = x * (t2 - 0.5f * (t3 + t)), h1 = x * (1.0f + 1.5f * t3 - 2.5f * t2), h2 = x * (0.5f * t + 2.0f * t2 - 1.5f * t3), h3 = x * 0.5f * (t3 - t2);
        l[i] = inL * dry + (float)f[0][0] * h0 + (float)f[1][0] * h1 + (float)f[2][0] * h2 + (float)f[3][0] * h3;
        r[i] = inR * dry + (float)f[0][1] * h0 + (float)f[1][1] * h1 + (float)f[2][1] * h2 + (float)f[3][1] * h3;
        if (++w == size) w = 0;
        if (brake > 0.0f) {
            speed = fmaxf(speed - brake, 0.0f);
            slope = 1.0f - speed;
        }
        part += slope;
        if (part >= 1.0f) { part -= 1.0f; ++lag; }
        else if (part < 0.0f) { part += 1.0f; --lag; }
    }
    w_ = w;
    lag_ = lag;
    xf_ = xf;
    part_ = part;
    speed_ = speed;
}

}  // namespace fx
