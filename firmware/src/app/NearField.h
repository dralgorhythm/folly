#ifndef __APP_NEARFIELD_H
#define __APP_NEARFIELD_H

// SOUNDS' field: the synth sounds with a place (Params.h: presetBright, presetLength), at their ranks on two axes.
// BRIGHT and LENGTH move a held point; the nearest sound is the hand's. The other axis stays put, so a long turn does
// not drift.

#include <cstdint>

#include "app/PresetFile.h"

namespace app {

struct NearSpot {
    int16_t row, x, y;
};   // dark 0..kSpan bright, short 0..kSpan long

class NearField {
   public:
    static constexpr int kSpan = 1023;
    enum Axis : uint8_t { Bright, Length };

    int count() const { return n_; }
    const NearSpot& at(int k) const { return spot_[k]; }
    int find(int row) const {
        for (int k = 0; k < n_; ++k)
            if (spot_[k].row == row) return k;
        return -1;
    }
    int placeIn(int v) const { return (v * (n_ - 1) + kSpan / 2) / kSpan; }   // 0..count()-1
    // bright(row) and length(row): 1..255, 0 for no place
    template <class B, class L>
    void build(int n, B bright, L length) {
        n_ = 0;
        held_ = -1;
        for (int row = 0; row < n && n_ < kCap; ++row) {
            const int b = bright(row), l = length(row);
            if (b > 0 && l > 0) spot_[n_++] = {(int16_t)row, (int16_t)b, (int16_t)l};
        }
        rank(&NearSpot::x);
        rank(&NearSpot::y);
    }
    // The row one click from `row` (dir -1 or 1), or `row` at the end of the axis. A row the walk did not end on starts
    // at its own place, one with none in the middle.
    int step(int row, Axis axis, int dir) {
        if (!n_) return row;
        if (held_ < 0 || spot_[held_].row != row) {
            held_ = find(row);
            if (held_ < 0) {
                px_ = py_ = kSpan / 2;
                held_ = nearest(px_, py_);
                return spot_[held_].row;
            }
            px_ = spot_[held_].x;
            py_ = spot_[held_].y;
        }
        // the first whole step t at which another sound k is nearer: |k - p - t|^2 < |c - p - t|^2 is 2 t dir (k - c) >
        // |k - p|^2 - |c - p|^2
        const NearSpot c = spot_[held_];
        int32_t best = kSpan + 1;
        for (int k = 0; k < n_; ++k) {
            const int32_t along = 2 * dir * (axis == Bright ? spot_[k].x - c.x : spot_[k].y - c.y);
            if (along <= 0) continue;
            const int32_t more = far(spot_[k], px_, py_) - far(c, px_, py_);   // never below 0: c is the nearest
            // equally near: the first on the list
            int32_t t = more / along + (k < held_ && more % along == 0 ? 0 : 1);
            if (t < 1) t = 1;
            if (t < best) best = t;
        }
        int16_t& p = axis == Bright ? px_ : py_;
        const int32_t to = p + dir * best;
        // the point goes to the end, still nearest this sound
        if (to < 0 || to > kSpan) {
            p = dir < 0 ? 0 : kSpan;
            return row;
        }
        p = (int16_t)to;
        held_ = nearest(px_, py_);
        return spot_[held_].row;
    }

   private:
    static constexpr int kCap = kPresetCap + kPresetBuiltins;
    static int32_t far(const NearSpot& s, int x, int y) {
        return (int32_t)(s.x - x) * (s.x - x) + (int32_t)(s.y - y) * (s.y - y);
    }
    int nearest(int x, int y) const {
        int at = 0;
        for (int k = 1; k < n_; ++k)
            if (far(spot_[k], x, y) < far(spot_[at], x, y)) at = k;
        return at;
    }
    // values 1..255 become ranks over 0..kSpan
    void rank(int16_t NearSpot::*v) {
        uint16_t before[256] = {};
        for (int k = 0; k < n_; ++k) ++before[spot_[k].*v];
        int sum = 0;
        for (uint16_t& b : before) {
            const int here = b;
            b = (uint16_t)sum;
            sum += here;
        }
        for (int k = 0; k < n_; ++k) {
            const int r = before[spot_[k].*v]++;
            spot_[k].*v = (int16_t)(n_ > 1 ? (r * kSpan + (n_ - 1) / 2) / (n_ - 1) : kSpan / 2);
        }
    }

    NearSpot spot_[kCap];
    int n_ = 0;
    int held_ = -1;   // the spot the walk ended on (-1: none), and its point
    int16_t px_ = 0, py_ = 0;
};

}   // namespace app

#endif
