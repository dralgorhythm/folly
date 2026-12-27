// The page's reading of wb_state (web/www/web-state.js), made from web/src/WebState.def and the firmware's own Mode and
// page enums, so the worker and the lessons hold no hand copy of the order, the count or the numbers.
//   tests/build/web_state > web/www/web-state.js
// tools/check_all.sh fails when the committed file differs from this output.
#include <stdio.h>

#include "app/PanelState.h"
#include "app/Params.h"
#include "WebState.h"

using namespace app;

int main() {
    // the names the page and web/test use for the modes and pages, each tied to the firmware's own value (a mode or
    // page added there must be named here)
    static const struct {
        const char* name;
        Mode m;
    } kModes[] = {{"Play", Mode::Play},     {"Steps", Mode::Step},       {"Sound", Mode::Sound}, {"Mixer", Mode::Mixer},
                  {"Browse", Mode::Browse}, {"Project", Mode::ProjectM}, {"Song", Mode::Song},   {"Fx", Mode::Fx},
                  {"Save", Mode::Save},     {"Record", Mode::Record},    {"Info", Mode::Info},   {"World", Mode::World},
                  {"Movers", Mode::Movers}, {"Notes", Mode::Notes}};
    static_assert(sizeof(kModes) / sizeof(kModes[0]) == (size_t)Mode::Notes + 1, "every Mode has a name for the page");
    static const struct {
        const char* name;
        int pg;
    } kPages[] = {{"OSC1", PG_OSC1}, {"OSC2", PG_OSC2}, {"SUB", PG_SUB}, {"FLT1", PG_FLT1}, {"FLT2", PG_FLT2},
                  {"GRIT", PG_GRIT}, {"AMP", PG_AMP},   {"MOD", PG_MOD}, {"GLOB", PG_GLOB}, {"SMP", PG_SMP},
                  {"SFLT", PG_SFLT}, {"SAMP", PG_SAMP}, {"SLC", PG_SLC}, {"LOOP", PG_LOOP}};
    static_assert(sizeof(kPages) / sizeof(kPages[0]) == PG_COUNT, "every page has a name for the page");

    printf(
        "\"use strict\";\n// Made by tools/gen_web_state.cpp from web/src/WebState.def and the firmware's Mode and page enums: do not edit.\n");
    printf(
        "// What wb_state hands the page (web_api.cpp), read by name: engine-worker.js takes STATE values, web/test reads them with readState.\n");
    printf("const STATE = %d;\n", (int)WS_COUNT);
    printf("const MODE = {");
    for (size_t i = 0; i < sizeof(kModes) / sizeof(kModes[0]); ++i)
        printf("%s %s: %d", i ? "," : "", kModes[i].name, (int)kModes[i].m);
    printf(" };\nconst PAGE = {");
    for (size_t i = 0; i < sizeof(kPages) / sizeof(kPages[0]); ++i)
        printf("%s %s: %d", i ? "," : "", kPages[i].name, kPages[i].pg);
    printf(" };\nconst readState = (a) => ({");
    struct F {
        const char* name;
        int at, n;
    };
    static const F kFields[] = {
#define WS(name, n) {#name, WS_##name, n},
#include "WebState.def"
#undef WS
    };
    for (size_t i = 0; i < sizeof(kFields) / sizeof(kFields[0]); ++i) {
        const F& f = kFields[i];
        if (f.n == 1) printf("%s %s: a[%d]", i ? "," : "", f.name, f.at);
        else printf("%s %s: a.slice(%d, %d)", i ? "," : "", f.name, f.at, f.at + f.n);
    }
    printf(" });\n");
    return 0;
}
