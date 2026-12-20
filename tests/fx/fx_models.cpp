// The effect-model registries (fx/FxDelay.h kDelayModels, fx/FxReverb.h kReverbModels) held to their committed, append-only id lists in tests/core/ids: a project stores a
// model as its index, so a row may only ever be appended (check_ids.py holds each file to main's).
#include <cstdio>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "fx/FxDelay.h"
#include "fx/FxReverb.h"

int main() {
    std::vector<IdRow> d, r;
    for (int i = 0; i < fx::kDelayModelCount; ++i) d.push_back({std::to_string(i), fx::kDelayModels[i].name});
    for (int i = 0; i < fx::kReverbModelCount; ++i) r.push_back({std::to_string(i), fx::kReverbModels[i].name});
    std::string e = checkIdList(std::string(DBOY_IDS_DIR) + "/delay_models.ids", d);
    if (e.empty()) e = checkIdList(std::string(DBOY_IDS_DIR) + "/reverb_models.ids", r);
    std::printf("%s fx_models%s%s\n", e.empty() ? "ok" : "FAIL", e.empty() ? "" : ": ", e.c_str());
    return e.empty() ? 0 : 1;
}
