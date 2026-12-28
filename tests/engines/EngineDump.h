// The engines as JSON, one line on stdout, for the tools that must not parse the C++: tests/engines/preset_lab.cpp
// `dump` on the host, and tests/qemu/board.cpp `dump` in the ARM build, where there is no host build to ask.
#pragma once
#include <cstdio>

#include "engines/ColourParams.h"
#include "engines/Registry.h"

namespace enginedump {

inline void jsonStr(const char* s) {
    std::putchar('"');
    for (; s && *s; ++s) {
        if (*s == '"' || *s == '\\') std::putchar('\\');
        std::putchar(*s);
    }
    std::putchar('"');
}
inline void dumpParams(const engines::ParamDef* p, int n) {
    std::printf("[");
    for (int i = 0; i < n; ++i) {
        std::printf("%s{\"name\":", i ? "," : "");
        jsonStr(p[i].name);
        std::printf(",\"lo\":%d,\"hi\":%d,\"def\":%d", p[i].lo, p[i].hi, p[i].def);
        if (p[i].list) {
            std::printf(",\"list\":[");
            for (int k = 0; k <= p[i].hi - p[i].lo; ++k) {
                if (k) std::putchar(',');
                jsonStr(p[i].list[k]);
            }
            std::printf("]");
        }
        if (p[i].show == core::Display::Sample) std::printf(",\"sample\":true");
        std::printf("}");
    }
    std::printf("]");
}
inline int dump() {
    static const char* const kGroups[] = {"EXCITE", "BODY", "COLOUR"};
    std::printf("{\"engines\":[");
    for (int e = 0; e < engines::count(); ++e) {
        const engines::EngineDesc& d = *engines::at(e);
        std::printf("%s{\"id\":%d,\"name\":", e ? "," : "", (int)d.id);
        jsonStr(d.name);
        std::printf(",\"params\":");
        dumpParams(d.params, d.nParams);
        std::printf(",\"faces\":[");
        for (int p = 0; p < d.nPages; ++p) {
            const engines::PageDef& pg = d.pages[p];
            std::printf("%s{\"name\":", p ? "," : "");
            jsonStr(pg.name);
            std::printf(",\"group\":\"%s\",\"knobs\":[", kGroups[(int)pg.group]);
            bool first = true;
            for (int k = 0; k < cap::kPageKnobs; ++k)
                if (pg.knob[k] < d.nParams) {
                    std::printf("%s%d", first ? "" : ",", pg.knob[k]);
                    first = false;
                }
            std::printf("]}");
        }
        std::printf("],\"presets\":[");
        for (int i = 0; i < d.presets.count; ++i) {
            std::printf("%s{\"name\":", i ? "," : "");
            jsonStr(d.presets.name(i));
            std::printf(",\"v\":[");
            for (int k = 0; k < d.nParams; ++k) std::printf("%s%d", k ? "," : "", d.presets.values(i)[k]);
            std::printf("]}");
        }
        std::printf("]}");
    }
    std::printf("],\"colour\":");
    dumpParams(engines::colour::kParamDefs, engines::colour::kParams);
    std::printf("}\n");
    return 0;
}

}   // namespace enginedump
