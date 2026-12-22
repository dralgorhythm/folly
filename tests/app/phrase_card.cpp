// The factory phrases' card files (F04 #310, the flash freeze): every phrase that is not compiled in (FactoryPhrases.h), cap::kProjectPhrases
// to a file, as project files that hold only phrases: <dir>/FACTORY1.PHR, FACTORY2.PHR ... board::Card::loadPhrases reads them from
// /PHRASES/FACTORY with their ids. Built with DBOY_ALL_PHRASES (every phrase); tools/phrases.py card runs it, and check compares.
//   phrase_card <dir>
#include <stdio.h>

#include <string>
#include <vector>

#include "SaveTo.h"
#include "app/FactoryPhrases.h"
#include "app/ProjectFile.h"

namespace {
bool isBuiltin(uint16_t id) {   // the firmware's own: PhraseTable.inc's ids, read back as text (this build has every phrase)
    static std::vector<uint16_t> ids;
    if (ids.empty()) {
        FILE* f = fopen(DBOY_PHRASE_TABLE, "r");
        char line[4096];
        bool rows = false;
        while (f && fgets(line, sizeof line, f)) {
            if (std::string(line).find("kFactoryPhrases[]") != std::string::npos) { rows = true; continue; }
            unsigned v;
            if (rows && sscanf(line, " {%u,", &v) == 1) ids.push_back((uint16_t)v);
        }
        if (f) fclose(f);
    }
    for (uint16_t i : ids)
        if (i == id) return true;
    return false;
}
struct FileSink : app::ByteSink {
    FILE* f;
    bool write(const void* d, size_t n) override { return fwrite(d, 1, n, f) == n; }
};
}  // namespace

int main(int argc, char** argv) {
    if (argc != 2) { fprintf(stderr, "usage: phrase_card <dir>\n"); return 2; }
    static app::Project pj;
    app::Phrase ph;
    int file = 0, inFile = 0, total = 0;
    auto flush = [&]() {
        if (!inFile) return true;
        const std::string path = std::string(argv[1]) + "/FACTORY" + std::to_string(++file) + ".PHR";
        FileSink s;
        s.f = fopen(path.c_str(), "wb");
        const bool ok = s.f && app::writeProject(pj, s);
        if (s.f) fclose(s.f);
        inFile = 0;
        return ok;
    };
    for (int i = 0; i < app::factoryPhraseCount(); ++i) {
        if (!app::factoryPhrase(i, ph) || isBuiltin(ph.id)) continue;
        if (!inFile) {
            app::makeProject(pj, nullptr);   // the smallest project: no sounds, empty Grounds (only its phrases matter)
            snprintf(pj.name, sizeof pj.name, "PHRASES %d", (file + 1) % 100);
        }
        if (app::keepPhrase(pj, ph) < 0) { fprintf(stderr, "phrase %d did not fit\n", ph.id); return 1; }
        ++total;
        if (++inFile == cap::kProjectPhrases && !flush()) return 1;
    }
    if (!flush()) return 1;
    printf("phrase_card: %d phrases in %d files\n", total, file);
    return 0;
}
