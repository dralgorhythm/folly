// The page's reading of wb_state (web/www/web-state.js), made from web/src/WebState.def, so the page holds no hand copy
// of the order or the count.
//   tests/build/web_state > web/www/web-state.js
// tools/check_all.sh fails when the committed file differs from this output.
#include <stdio.h>

#include "WebState.h"

int main() {
    printf("\"use strict\";\n// Made by tools/gen_web_state.cpp from web/src/WebState.def: do not edit.\n");
    printf("// What wb_state (web_api.cpp) hands the page: how many values, and their names.\n");
    printf("const STATE = %d;\n", (int)WS_COUNT);
    printf("const readState = (a) => ({");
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
