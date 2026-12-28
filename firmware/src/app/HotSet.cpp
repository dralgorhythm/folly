// Role scroll's sounds, held ready (app/HotSet.h).
#include "core/capacity/Kits.h"
#include "app/HotSet.h"

#include <string.h>

#include "app/Params.h"
#include "app/PresetFile.h"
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
                // clamp, not a count (a longer number is no preset's)
                while (i < end && text[i] >= '0' && text[i] <= '9' && x < 100000) x = x * 10 + (text[i++] - '0');
                if (nv < 2 + cap::kKitAlts) v[nv++] = x;
                else bad = true;
            } else if (c == ' ' || c == '\t' || c == '\r') ++i;
            else {
                bad = true;
                break;
            }
        }
        at = end + 1;
        if (nv == 0 && !bad) continue;   // a blank line or a comment
        if (bad || nv < 3 || v[0] < 1 || v[0] > 255 || !isSoundRole((uint8_t)(v[1] < 256 ? v[1] : 0)) || n_ == cap_) {
            ++skip;
            continue;
        }
        KitAltRow& r = rows_[n_];
        memset(&r, 0, sizeof r);
        r.kit = (uint8_t)v[0];
        r.role = (uint8_t)v[1];
        int k = 0;
        for (int i = 2; i < nv; ++i)
            if (presetOwner((int)v[i]) != PresetOwner::None) r.ids[k++] = (uint16_t)v[i];
        if (k == 0) {
            ++skip;
            continue;
        }
        ++n_;
    }
    if (skipped) *skipped = skip;
    return n_;
}

int KitAlts::alternates(int kit, int role, uint16_t* out) const {
    for (int i = 0; i < n_; ++i) {
        if (rows_[i].kit != kit || rows_[i].role != role) continue;
        int k = 0;
        while (k < cap::kKitAlts && rows_[i].ids[k]) {
            out[k] = rows_[i].ids[k];
            ++k;
        }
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

bool HotSet::step(const Project& pj, const KitAlts& alts) {
    static_assert(kRoleCount <= 32, "roles_ is a 32-bit mask");
    if (stale(pj)) {
        n_ = role_ = alt_ = 0;
        kit_ = pj.kit;
        roles_ = rolesOf(pj);
        filled_ = true;
        missed_ = false;
    }
    for (; role_ < kRoleCount; ++role_, alt_ = 0) {
        if (!((roles_ >> role_) & 1u)) continue;
        uint16_t ids[cap::kKitAlts];
        if (alt_ >= alts.alternates(pj.kit, role_, ids)) continue;
        if (n_ == cap_) break;
        const uint16_t id = ids[alt_++];
        const core::UnitId engine = presetEngine(id);
        int np = 0;
        HotSound& h = slots_[n_];
        if (engine == core::kNoUnit || !engines::paramsOf(engine, &np) || !presetLoad(id)) {
            missed_ = true;
            return true;
        }
        makeSound(h.sound, engine, engines::paramsOf);
        if (!applyPresetSound(engine, h.sound.params, h.sound.colour, id, &h.sound.trim)) return true;
        applyPresetMovers(h.sound.movers, id);
        if (presetVoices(id) > 0) h.sound.voices = (uint8_t)presetVoices(id);
        h.sound.preset = (int16_t)id;
        h.sound.role = (uint8_t)role_;
        h.id = id;
        h.role = (uint8_t)role_;
        ++n_;
        return true;
    }
    role_ = kRoleCount;
    return false;
}

}   // namespace app
