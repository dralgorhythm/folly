// Role scroll's sounds held ready (app/HotSet.h, design 16.5): the card's ALTS.TXT read into the alternates table (bad lines skipped and
// counted), and the hot set built from the factory engine presets (content/engines) for a factory kit: each role its lanes play gets that
// kit's alternates as whole sounds, each its preset's engine, values and role; it goes stale when the kit or a lane's role changes.
//   ctest --test-dir tests/build -R hot_set
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>

#include <string>
#include <vector>

#include "core/capacity/Kits.h"
#include "PresetHost.h"
#include "app/FactoryKits.h"
#include "app/HotSet.h"
#include "app/Kit.h"
#include "app/Params.h"
#include "app/Roles.h"
#include "engines/Registry.h"

using namespace app;

namespace {

int fails = 0;
#define CHECK(c, ...) do { if (!(c)) { ++fails; printf("FAIL %s:%d: %s: ", __FILE__, __LINE__, #c); printf(__VA_ARGS__); printf("\n"); } } while (0)

std::string readAll(const char* path) {
    std::string s;
    if (FILE* f = fopen(path, "rb")) {
        char b[4096];
        size_t n;
        while ((n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
        fclose(f);
    }
    return s;
}

KitAltRow gRows[cap::kKitAltRows];
HotSound gHot[cap::kHotSet];
Project gPj;

void parsing() {
    KitAlts alts;
    alts.init(gRows, 3);
    const char* text = "# a comment\n\n1 1 722 730   # PORCH LIGHT KICK\n1 11 800\n2 9 152\tx\n0 1 5\n3 7\n2 9 152 173 186 174 175\n4 2 733\n4 3 746\n5 1 722\n";
    int skipped = 0;
    CHECK(alts.parse(text, strlen(text), &skipped) == 3, "three rows fit (%d)", alts.count());
    CHECK(skipped == 6, "skipped: a phrase-only KIND, a stray word, kit 0, no ids, five ids, one past the table (%d)", skipped);
    uint16_t ids[cap::kKitAlts];
    CHECK(alts.alternates(1, 1, ids) == 2 && ids[0] == 722 && ids[1] == 730, "kit 1's kicks");
    CHECK(alts.alternates(4, 2, ids) == 1 && ids[0] == 733, "a row after the bad ones");
    CHECK(alts.alternates(2, 9, ids) == 0 && alts.alternates(9, 1, ids) == 0, "nothing for a pair it has no row of");
}

void filling() {
    const std::string tmp = "/tmp/dboy_hot_" + std::to_string(getpid());
    mkdir(tmp.c_str(), 0755);
    DirPresets lib(DBOY_ENGINE_PRESETS, tmp + "/INDEX.PIX");
    presetsInit(new PresetInfo[kPresetCap], kPresetCap);
    CHECK(presetsOpen(lib).count > 100, "the factory engine presets open");
    KitAlts alts;
    alts.init(gRows, cap::kKitAltRows);
    const std::string text = readAll(DBOY_KIT_ALTS);
    int skipped = -1;
    CHECK(alts.parse(text.data(), text.size(), &skipped) >= 70 && skipped == 0, "content/kits/ALTS.TXT reads whole (%d rows, %d skipped)", alts.count(), skipped);

    makeProject(gPj, engines::paramsOf);
    static Kit k;
    CHECK(factoryKitInto(kFactoryKits[0].id, k), "factory kit 1 builds");
    applyKit(gPj, k);
    HotSet hot;
    hot.init(gHot, cap::kHotSet);
    CHECK(hot.stale(gPj), "an empty set is stale");
    const int n = hot.fill(gPj, alts);
    CHECK(!hot.stale(gPj) && n > 0, "filled (%d sounds), not stale", n);
    int want = 0;
    for (int role = 1; role < kRoleCount; ++role) {
        if (!((HotSet::rolesOf(gPj) >> role) & 1u)) { CHECK(hot.count(role) == 0, "no sounds for role %d, which no lane plays", role); continue; }
        uint16_t ids[cap::kKitAlts];
        const int k = alts.alternates(gPj.kit, role, ids);
        want += k;
        CHECK(hot.count(role) == k, "role %s: the kit's %d alternates (%d)", roleDesc((uint8_t)role).name, k, hot.count(role));
        for (int i = 0; i < hot.count(role); ++i) {
            const HotSound* h = hot.at(role, i);
            CHECK(h && h->id == ids[i] && h->role == role && h->sound.role == role && h->sound.preset == ids[i] && h->sound.engine == presetEngine(ids[i]),
                  "role %s, alternate %d: preset %d on its engine, with its role", roleDesc((uint8_t)role).name, i, ids[i]);
            Sound fresh;
            makeSound(fresh, presetEngine(ids[i]), engines::paramsOf);
            CHECK(presetLoad(ids[i]) && applyPresetSound(fresh.engine, fresh.params, fresh.colour, ids[i]), "preset %d loads", ids[i]);
            CHECK(h && !memcmp(h->sound.params, fresh.params, sizeof fresh.params) && !memcmp(h->sound.colour, fresh.colour, sizeof fresh.colour),
                  "role %s, alternate %d: the preset's values and COLOUR", roleDesc((uint8_t)role).name, i);
        }
    }
    CHECK(n == want && hot.at(1, 99) == nullptr, "every alternate of every role played, nothing more (%d of %d)", n, want);

    gPj.kit = (uint8_t)kFactoryKits[1].id;
    CHECK(hot.stale(gPj), "another kit: stale");
    gPj.kit = (uint8_t)kFactoryKits[0].id;
    CHECK(!hot.stale(gPj), "back: not");
    const uint8_t was = gPj.sounds[0].role;
    gPj.sounds[0].role = (uint8_t)Role::Pad;
    CHECK(hot.stale(gPj), "a lane plays a new role: stale");
    hot.fill(gPj, alts);
    CHECK(hot.count((int)Role::Pad) == 0, "kit 1 names no pads: none held");
    gPj.sounds[0].role = was;
    gPj.kit = 0;
    CHECK(hot.stale(gPj) && hot.fill(gPj, alts) == 0, "no kit: nothing held");
    const std::string c = "rm -rf '" + tmp + "'";
    if (system(c.c_str())) {}
}

}  // namespace

int main() {
    parsing();
    filling();
    printf("hot set %s\n", fails ? "fail" : "pass");
    return fails ? 1 : 0;
}
