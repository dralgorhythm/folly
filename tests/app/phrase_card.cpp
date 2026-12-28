// phrase_card <dir>: writes the phrases that are not compiled in (FactoryPhrases.h) as <dir>/FACTORY1.PHR ..., project
// files of cap::kProjectPhrases phrases each, which board::Card::readPhrases reads from /PHRASES/FACTORY. Built with
// DBOY_ALL_PHRASES; tools/phrases.py card runs it.
#include <stdio.h>

#include <string>
#include <vector>

#include "SaveTo.h"
#include "app/FactoryPhrases.h"
#include "app/ProjectFile.h"

namespace {
bool isBuiltin(uint16_t id) {   // PhraseTable.inc's ids, as text: this build has every phrase
    static std::vector<uint16_t> ids;
    if (ids.empty()) {
        FILE* f = fopen(DBOY_PHRASE_TABLE, "r");
        char line[4096];
        bool rows = false;
        while (f && fgets(line, sizeof line, f)) {
            if (std::string(line).find("kFactoryPhrases[]") != std::string::npos) {
                rows = true;
                continue;
            }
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
}   // namespace

int main(int argc, char** argv) {
    if (argc != 2) {
        fprintf(stderr, "usage: phrase_card <dir>\n");
        return 2;
    }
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
            app::makeProject(pj, nullptr);   // the smallest project
            snprintf(pj.name, sizeof pj.name, "PHRASES %d", (file + 1) % 100);
        }
        if (app::keepPhrase(pj, ph) < 0) {
            fprintf(stderr, "phrase %d did not fit\n", ph.id);
            return 1;
        }
        ++total;
        if (++inFile == cap::kProjectPhrases && !flush()) return 1;
    }
    if (!flush()) return 1;
    printf("phrase_card: %d phrases in %d files\n", total, file);
    return 0;
}
