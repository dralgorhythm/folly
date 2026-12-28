#include "gfx/Moments.h"

namespace gfx {
namespace {
constexpr uint8_t kPeak = 3, kBreak = 0;   // app/Energy.h EnergyLevel
// from one Energy to the next; all the way for the others
constexpr float kHeatMs = 420.0f, kFallMs = 1000.0f, kShadeMs = 1600.0f, kPeakMs = 500.0f;
constexpr float kFrostMs = 8000.0f, kMeltMs = 900.0f;   // TEMP's frost: all the way in, and however much there is out

void toward(float& v, float to, float step) {
    v = v < to ? (v + step < to ? v + step : to) : (v - step > to ? v - step : to);
}
bool since(uint32_t at, uint32_t now, uint32_t ms) { return at && now - at < ms; }
// seen at once under the hand, and then ever slower
float creep(float v) {
    const float left = 1.0f - v;
    return 1.0f - left * left * left;
}
}   // namespace

void MomentClock::tick(uint32_t now, const Now& n) {
    const uint32_t gone = now - ms_;
    ms_ = now;
    const bool fill = n.playing && n.fill, peak = n.playing && !n.fill && n.energy == kPeak;
    const float shade = n.energy == kBreak ? 1.0f : 0.0f, frost = n.temp ? 1.0f : 0.0f;
    if (!begun_ || gone > 1000) {   // the first look, or a long time since the last: nothing has just happened
        begun_ = true;
        heat_ = n.energy;
        climb_ = 0.0f;
        shade_ = shade;
        frost_ = frost;
        melt_ = 0.0f;
        peak_ = peak ? 1.0f : 0.0f;
        songs_ = n.songs;
        deals_ = n.deals;
        peaked_ = n.energy == kPeak;
        easing_ = frosts_ = false;
        return;
    }
    // PEAK is here, or a FILL has come home
    if (n.playing && n.line && n.energy != kBreak && (n.energy == kPeak) != peaked_) drop_ = now;
    if (n.line || !n.playing) peaked_ = n.energy == kPeak;
    else peaked_ = peaked_ || (n.energy == kPeak && n.fill);   // a FILL is there a beat ahead of its line
    if (n.songs != songs_) song_ = now;
    if (n.deals != deals_) deal_ = now;
    songs_ = n.songs;
    deals_ = n.deals;
    const float was[] = {heat_, climb_, shade_, frost_, peak_, melt_};
    const float ms = (float)gone;
    toward(heat_, n.energy, ms / kHeatMs);
    const bool sweeping = since(drop_, now, Moments::kSweepMs),
               swept = !sweeping && since(drop_, now - gone, Moments::kSweepMs);
    if (swept) climb_ = 0.0f;   // the drop has taken FILL's light with it: held on, it climbs again from the foot
    else if (!sweeping && !fill) toward(climb_, 0.0f, ms / kFallMs);
    else if (!sweeping) toward(climb_, 1.0f, n.toLineMs > gone ? ms * (1.0f - climb_) / (float)n.toLineMs : 1.0f);
    toward(shade_, shade, ms / kShadeMs);
    if (n.temp && melt_ <= 0.0f) toward(frost_, 1.0f, ms / kFrostMs);
    // held again while it melts: it must freeze over again first
    else if (frost_ > 0.0f) toward(melt_, n.temp ? 0.0f : 1.0f, ms / kMeltMs);
    if (melt_ >= 1.0f) frost_ = melt_ = 0.0f;
    toward(peak_, peak ? 1.0f : 0.0f, ms / kPeakMs);
    frosts_ = was[3] != frost_ || was[5] != melt_;
    easing_ = frosts_ || was[0] != heat_ || was[1] != climb_ || was[2] != shade_ || was[4] != peak_;
}

Moments MomentClock::at(uint32_t now, float beat) const {
    Moments m;
    m.heat = heat_;
    m.climb = climb_;
    m.shade = shade_;
    m.frost = creep(frost_);
    m.melt = melt_;
    constexpr float kUp = 0.12f;
    m.swell = peak_ * (beat < kUp ? beat / kUp : 1.0f - (beat - kUp) / (1.0f - kUp));
    if (since(drop_, now, Moments::kSweepMs)) m.drop = now - drop_;
    if (since(song_, now, Moments::kAcrossMs)) m.song = now - song_;
    if (since(deal_, now, Moments::kDealMs)) m.deal = now - deal_;
    return m;
}

bool MomentClock::moves(uint32_t now) const {   // a little past each end, so its last picture is drawn
    constexpr uint32_t kPast = 100;
    return easing_ || peak_ > 0.0f || since(drop_, now, Moments::kSweepMs + kPast) ||
        since(song_, now, Moments::kAcrossMs + kPast) || since(deal_, now, Moments::kDealMs + kPast);
}

}   // namespace gfx
