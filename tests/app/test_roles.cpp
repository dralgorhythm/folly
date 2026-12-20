// The role table (firmware/src/app/Roles.h, design 16.2, issue C04 #332): every row is in the committed list (tests/core/ids/roles.ids),
// names are unique and short, the phrase KINDs are section 15's eight, AUTO resolves as 16.2 says, and every Cathode preset category
// has a role.
// Run: ctest --test-dir tests/build
#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

#include "IdList.h"
#include "app/Params.h"
#include "app/Roles.h"

using namespace app;

static int checks = 0, fails = 0;
static void ok(bool c, const std::string& m) {
    ++checks;
    if (!c) { ++fails; printf("FAIL %s\n", m.c_str()); }
}

int main() {
    std::vector<IdRow> live;
    for (const RoleDesc& r : kRoles) live.push_back({std::to_string((int)r.id), r.name});
    const std::string e = checkIdList(DBOY_ROLE_IDS, live);
    ok(e.empty(), e);

    for (int i = 0; i < kRoleCount; ++i) {
        ok(strlen(kRoles[i].name) <= 8, std::string(kRoles[i].name) + ": name over 8 characters");
        for (int j = i + 1; j < kRoleCount; ++j) ok(strcmp(kRoles[i].name, kRoles[j].name) != 0, std::string("two rows named ") + kRoles[i].name);
        // a phrase KIND always names a row that is its own KIND
        const Role k = kRoles[i].phraseKind;
        ok(k == Role::None || isPhraseKind((uint8_t)k), std::string(kRoles[i].name) + ": phraseKind is not a KIND");
    }

    // section 15's KINDs, exactly: kick, snare, hat, perc, bass, arp, lead, chords
    const Role kinds[] = {Role::Kick, Role::Snare, Role::Hat, Role::Perc, Role::Bass, Role::Arp, Role::Lead, Role::Chord};
    int nKinds = 0;
    for (int i = 0; i < kRoleCount; ++i) nKinds += isPhraseKind((uint8_t)i);
    ok(nKinds == (int)(sizeof(kinds) / sizeof(kinds[0])), "eight phrase KINDs");
    for (Role k : kinds) ok(isPhraseKind((uint8_t)k), std::string(roleDesc((uint8_t)k).name) + " is a KIND");

    // the ten sound roles of 16.2, four groups; ARP and NONE are never a sound's role
    int nSound = 0;
    for (int i = 0; i < kRoleCount; ++i) nSound += isSoundRole((uint8_t)i);
    ok(nSound == 10, "ten sound roles");
    ok(!isSoundRole((uint8_t)Role::Arp) && !isSoundRole((uint8_t)Role::None), "ARP and NONE are not sound roles");
    ok(roleDesc(200).id == Role::None, "an unknown stored value reads as NONE");

    // AUTO (16.6): Floor and Motion FREE, TOM KEY, BASS and CHORD CHORD, LEAD KEY, PAD CHORD
    ok(roleDesc((uint8_t)Role::Kick).autoFollow == Follow::Free && roleDesc((uint8_t)Role::Hat).autoFollow == Follow::Free, "drums FREE");
    ok(roleDesc((uint8_t)Role::Tom).autoFollow == Follow::Key, "TOM KEY");
    ok(roleDesc((uint8_t)Role::Bass).autoFollow == Follow::Chord && roleDesc((uint8_t)Role::Chord).autoFollow == Follow::Chord, "BASS, CHORD CHORD");
    ok(roleDesc((uint8_t)Role::Lead).autoFollow == Follow::Key, "LEAD KEY");
    ok(roleDesc((uint8_t)Role::Pad).autoFollow == Follow::Chord, "PAD CHORD");

    // every Cathode category but ALL has a sound role; ALL and out of range give NONE
    ok(roleOfPresetCat(0) == Role::None && roleOfPresetCat(kPresetCatCount) == Role::None && roleOfPresetCat(-1) == Role::None, "ALL / unknown -> NONE");
    for (int c = 1; c < kPresetCatCount; ++c)
        ok(isSoundRole((uint8_t)roleOfPresetCat(c)), "preset category " + std::to_string(c) + " has no sound role");
    ok(roleOfPresetCat(1) == Role::Bass && roleOfPresetCat(8) == Role::Perc && roleOfPresetCat(10) == Role::Pad, "BASS, FX, TEXTURE map");

    printf("roles: %d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
