// Host side of the append-only id check: holds a registry's live rows to its committed list, tests/core/ids/<name>.ids
// (one `<key> <name>` line per id; check_ids.py holds the file itself to main's). Every live row must be in the file
// under the same name; a file line with no live row is a retired id and stays. Returns "" or the first problem.
#pragma once
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

struct IdRow { std::string key, name; };

static std::string checkIdList(const std::string& path, const std::vector<IdRow>& live) {
    std::ifstream f(path);
    if (!f) return path + ": missing (commit the registry's id list)";
    std::map<std::string, std::string> committed;
    for (std::string line; std::getline(f, line);) {
        std::istringstream in(line);
        std::string key, name, extra;
        if (!(in >> key) || key[0] == '#') continue;
        if (!(in >> name) || (in >> extra)) return path + ": `" + line + "` is not `<key> <name>`";
        if (!committed.emplace(key, name).second) return path + ": key " + key + " is listed twice";
    }
    std::map<std::string, int> seen;
    for (const IdRow& r : live) {
        if (seen[r.key]++) return "two live rows share key " + r.key;
        auto it = committed.find(r.key);
        if (it == committed.end()) return r.key + " " + r.name + ": not in " + path + " (append it)";
        if (it->second != r.name) return r.key + " is `" + it->second + "` in " + path + ", `" + r.name + "` in the table";
    }
    return "";
}
