// Role scroll's sounds, held ready (app/HotSet.h).
#include "app/HotSet.h"

#include <string.h>

#include "app/Params.h"
#include "app/Roles.h"
#include "engines/Registry.h"

namespace app {

int KitAlts::parse(const char* text, size_t n, int* skipped) {
    n_ = 0;
    int skip = 0;
    size_t at = 0;
    while (at < n) {
        size_t end = at;
        while (end < n && text[end] != '\n') ++end;
        long v[2 + cap::kKitAlts];
        int nv = 0;
        bool bad = false;
        for (size_t i = at; i < end && text[i] != '#';) {
            const char c = text[i];
            if (c >= '0' && c <= '9') {
                long x = 0;
                while (i < end && text[i] >= '0' && text[i] <= '9' && x < 100000) x = x * 10 + (text[i++] - '0');  // count-ok: clamp, not a count (ids top out at 999)
                if (nv < 2 + cap::kKitAlts) v[nv++] = x;
                else bad = true;
            } else if (c == ' ' || c == '\t' || c == '\r') ++i;
            else { bad = true; break; }
        }
        at = end + 1;
        if (nv == 0 && !bad) continue;   // a blank line or a comment
        if (bad || nv < 3 || v[0] < 1 || v[0] > 255 || !isSoundRole((uint8_t)(v[1] < 256 ? v[1] : 0)) || n_ == cap_) { ++skip; continue; }
        KitAltRow& r = rows_[n_];
        memset(&r, 0, sizeof r);
        r.kit = (uint8_t)v[0];
        r.role = (uint8_t)v[1];
        int k = 0;
        for (int i = 2; i < nv; ++i)
            if (v[i] > 0 && v[i] < 65536) r.ids[k++] = (uint16_t)v[i];
        if (k == 0) { ++skip; continue; }
        ++n_;
    }
    if (skipped) *skipped = skip;
    return n_;
}

int KitAlts::alternates(int kit, int role, uint16_t* out) const {
    for (int i = 0; i < n_; ++i) {
        if (rows_[i].kit != kit || rows_[i].role != role) continue;
        int k = 0;
        while (k < cap::kKitAlts && rows_[i].ids[k]) { out[k] = rows_[i].ids[k]; ++k; }
        return k;
    }
    return 0;
}

uint32_t HotSet::rolesOf(const Project& pj) {
    uint32_t m = 0;
    for (const Sound& s : pj.sounds)
        if (s.engine != core::kNoUnit && isSoundRole(s.role)) m |= 1u << s.role;
    return m;
}

int HotSet::fill(const Project& pj, const KitAlts& alts) {
    n_ = 0;
    kit_ = pj.kit;
    roles_ = rolesOf(pj);
    filled_ = true;
    static_assert(kRoleCount <= 32, "roles_ is a 32-bit mask");
    for (int role = 0; role < kRoleCount; ++role) {
        if (!((roles_ >> role) & 1u)) continue;
        uint16_t ids[cap::kKitAlts];
        const int k = alts.alternates(pj.kit, role, ids);
        for (int i = 0; i < k && n_ < cap_; ++i) {
            const core::UnitId engine = presetEngine(ids[i]);
            int np = 0;
            if (engine == core::kNoUnit || !engines::paramsOf(engine, &np) || !presetLoad(ids[i])) continue;
            HotSound& h = slots_[n_];
            makeSound(h.sound, engine, engines::paramsOf);
            if (!applyPresetSound(engine, h.sound.params, h.sound.colour, ids[i])) continue;
            if (presetVoices(ids[i]) > 0) h.sound.voices = (uint8_t)presetVoices(ids[i]);
            h.sound.preset = (int16_t)ids[i];
            h.sound.role = (uint8_t)role;
            h.id = ids[i];
            h.role = (uint8_t)role;
            ++n_;
        }
    }
    return n_;
}

int HotSet::count(int role) const {
    int c = 0;
    for (int i = 0; i < n_; ++i) c += slots_[i].role == role;
    return c;
}

const HotSound* HotSet::at(int role, int i) const {
    for (int j = 0; j < n_; ++j)
        if (slots_[j].role == role && i-- == 0) return &slots_[j];
    return nullptr;
}

}  // namespace app
