// The roles a sound plays in a kit, and the phrase KINDs (research/instrument-design.md 16.2, 15), as one table: the names are
// shared, so a role and its phrases never drift apart. A role is a tag on a sound, not a lane slot. What it supplies today:
// what PITCH AUTO resolves to (14.2), and the phrase KIND a lane of that role scrolls. Header only, no state.
//
// Role is stored by value (a preset file will carry it, C06 #334): append only, positional, held by tests/core/check_ids.py and
// tests/core/ids/roles.ids. A row that is a KIND but no role (ARP) is never a sound's role.
#pragma once
#include <stdint.h>

#include "app/Theory.h"

namespace app {

enum class Role : uint8_t { None, Kick, Snare, Hat, Ride, Perc, Tom, Bass, Chord, Lead, Pad, Arp, Count };

enum class RoleGroup : uint8_t { None, Floor, Motion, Harmony, Air };

struct RoleDesc {
    Role id;
    const char* name;        // screen name, capitals, at most 8 characters
    RoleGroup group;         // RoleGroup::None: a phrase KIND only, never a sound's role
    Follow autoFollow;   // what PITCH AUTO means on a lane whose sound has this role
    Role phraseKind;         // the KIND its phrases come from; Role::None: no phrases (PAD)
    uint8_t home;            // the note its part sits around, as heard (app/Model.h homeRoot: the ROOT that puts a sound there)
    uint8_t gate;            // how long a note typed on its lane lasts, in 32nds of a step, until a hand says otherwise
};

inline constexpr RoleDesc kRoles[] = {   // (inline: one copy in the firmware, however many files read it at run time)
    {Role::None, "NONE", RoleGroup::None, Follow::Free, Role::None, 60, 16},
    {Role::Kick, "KICK", RoleGroup::Floor, Follow::Free, Role::Kick, 60, 16},
    {Role::Snare, "SNARE", RoleGroup::Floor, Follow::Free, Role::Snare, 60, 16},
    {Role::Hat, "HAT", RoleGroup::Motion, Follow::Free, Role::Hat, 60, 16},
    {Role::Ride, "RIDE", RoleGroup::Motion, Follow::Free, Role::Hat, 60, 16},
    {Role::Perc, "PERC", RoleGroup::Motion, Follow::Free, Role::Perc, 60, 16},
    {Role::Tom, "TOM", RoleGroup::Motion, Follow::Key, Role::Perc, 48, 16},
    {Role::Bass, "BASS", RoleGroup::Harmony, Follow::Chord, Role::Bass, 40, 24},
    {Role::Chord, "CHORD", RoleGroup::Harmony, Follow::Chord, Role::Chord, 60, 16},
    {Role::Lead, "LEAD", RoleGroup::Harmony, Follow::Key, Role::Lead, 72, 24},
    {Role::Pad, "PAD", RoleGroup::Air, Follow::Chord, Role::None, 60, 64},
    {Role::Arp, "ARP", RoleGroup::None, Follow::Chord, Role::Arp, 60, 16},
};
constexpr int kRoleCount = (int)Role::Count;
static_assert(sizeof(kRoles) / sizeof(kRoles[0]) == (size_t)kRoleCount, "one row per Role, in enum order");

constexpr bool rowsInOrder() {
    for (int i = 0; i < kRoleCount; ++i)
        if ((int)kRoles[i].id != i) return false;
    return true;
}
static_assert(rowsInOrder(), "kRoles[i].id == i");

// The row for a stored value; an unknown value (a newer file) reads as NONE.
constexpr const RoleDesc& roleDesc(uint8_t v) { return kRoles[v < kRoleCount ? v : 0]; }
constexpr bool isSoundRole(uint8_t v) { return roleDesc(v).group != RoleGroup::None; }
constexpr bool isPhraseKind(uint8_t v) { return v != 0 && v < kRoleCount && kRoles[v].phraseKind == kRoles[v].id; }

// The roles a sound may carry, in table order (NONE and the phrase-only KINDs left out): BROWSE's and SAVE's ROLE knob walk these.
constexpr int soundRoleCount() {
    int n = 0;
    for (int i = 0; i < kRoleCount; ++i) n += isSoundRole((uint8_t)i);
    return n;
}
constexpr Role soundRoleAt(int k) {
    for (int i = 0; i < kRoleCount; ++i)
        if (isSoundRole((uint8_t)i) && k-- == 0) return (Role)i;
    return Role::None;
}
constexpr int soundRoleIndex(int role) {   // -1: not a sound role
    for (int k = 0; k < soundRoleCount(); ++k)
        if ((int)soundRoleAt(k) == role) return k;
    return -1;
}

// A Cathode preset's category (app/Params.h kPresetCats) as a role (16.10 C04): BASS -> BASS; LEAD, PLUCK, SEQ, BELL -> LEAD;
// STAB, POLY, KEYS -> CHORD; PAD, TEXTURE -> PAD; FX -> PERC. ALL or an unknown category: NONE.
constexpr Role roleOfPresetCat(int cat) {
    constexpr Role kByCat[] = {Role::None, Role::Bass, Role::Lead, Role::Pad, Role::Lead, Role::Chord, Role::Chord,
                               Role::Chord, Role::Perc, Role::Lead, Role::Pad, Role::Lead};
    return cat >= 0 && cat < (int)(sizeof(kByCat) / sizeof(kByCat[0])) ? kByCat[cat] : Role::None;
}

}  // namespace app
