// The effect-model registries (fx/FxDelay.h kDelayModels) held to their committed, append-only id lists in tests/core/ids: a project stores a
// model as its index, so a row may only ever be appended (check_ids.py holds each file to main's).
#include <cstdio>
#include <string>
#include <vector>

#include "../core/IdList.h"
#include "fx/FxDelay.h"

int main() {
    std::vector<IdRow> rows;
    for (int i = 0; i < fx::kDelayModelCount; ++i) rows.push_back({std::to_string(i), fx::kDelayModels[i].name});
    const std::string e = checkIdList(std::string(DBOY_IDS_DIR) + "/delay_models.ids", rows);
    std::printf("%s fx_models%s%s\n", e.empty() ? "ok" : "FAIL", e.empty() ? "" : ": ", e.c_str());
    return e.empty() ? 0 : 1;
}
