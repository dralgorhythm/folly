// Every script, played headless, must match its golden byte for byte. The WASM build is held to the same files
// (web/test/play.mjs).
//   ctest --test-dir tests/build -R '^play$'           the gate
//   DBOY_UPDATE_GOLDEN=1 tests/build/play/play_test    rewrites the goldens: say why in the pull request
#include <dirent.h>

#include <algorithm>

#include "PlayRun.h"

static std::vector<std::string> list(const std::string& dir, const char* ext) {
    std::vector<std::string> v;
    if (DIR* d = opendir(dir.c_str())) {
        while (dirent* e = readdir(d)) {
            const std::string n = e->d_name;
            const size_t k = strlen(ext);
            if (n.size() > k && n.compare(n.size() - k, k, ext) == 0) v.push_back(n.substr(0, n.size() - k));
        }
        closedir(d);
    }
    std::sort(v.begin(), v.end());
    return v;
}

int main() {
    const std::string dir = DBOY_PLAY_DIR;
    const bool update =
        getenv("DBOY_UPDATE_GOLDEN") && *getenv("DBOY_UPDATE_GOLDEN") && *getenv("DBOY_UPDATE_GOLDEN") != '0';
    int fails = 0;
    const std::vector<std::string> scripts = list(dir + "/scripts", ".play"), goldens = list(dir + "/golden", ".hits");
    if (scripts.empty()) {
        printf("FAIL no scripts in %s/scripts\n", dir.c_str());
        return 1;
    }
    for (const std::string& name : scripts) {
        const std::string have = play::playFile(dir + "/scripts/" + name + ".play"),
                          path = dir + "/golden/" + name + ".hits";
        if (have.find("\nerror ") != std::string::npos || have.rfind("error ", 0) == 0 ||
            have.find("\nproblem ") != std::string::npos) {
            printf("FAIL %s: the run reports errors:\n%s", name.c_str(), have.c_str());
            ++fails;
            continue;
        }
        if (update) {
            FILE* f = fopen(path.c_str(), "wb");
            if (!f || fwrite(have.data(), 1, have.size(), f) != have.size()) {
                printf("FAIL cannot write %s\n", path.c_str());
                ++fails;
            }
            if (f) fclose(f);
            continue;
        }
        std::string want;
        if (!play::readFile(path, want)) {
            printf("FAIL %s: no golden %s (DBOY_UPDATE_GOLDEN=1 writes it)\n", name.c_str(), path.c_str());
            ++fails;
            continue;
        }
        if (have != want) {
            size_t at = 0, line = 1;
            while (at < have.size() && at < want.size() && have[at] == want[at]) {
                if (have[at] == '\n') ++line;
                ++at;
            }
            auto lineAt = [&](const std::string& s) {
                size_t b = s.rfind('\n', at ? at - 1 : 0);
                b = b == std::string::npos || at == 0 ? 0 : b + 1;
                return s.substr(b, s.find('\n', b) - b);
            };
            printf("FAIL %s: differs from golden/%s.hits at line %zu\n  golden: %s\n  now:    %s\n", name.c_str(),
                   name.c_str(), line, lineAt(want).c_str(), lineAt(have).c_str());
            ++fails;
        }
    }
    if (!update)
        for (const std::string& g : goldens)
            if (std::find(scripts.begin(), scripts.end(), g) == scripts.end()) {
                printf("FAIL golden/%s.hits has no script (delete it, or DBOY_UPDATE_GOLDEN=1)\n", g.c_str());
                ++fails;
            }
    printf("%zu scripts %s, %d failed\n", scripts.size(), update ? "written" : "checked", fails);
    return fails ? 1 : 0;
}
