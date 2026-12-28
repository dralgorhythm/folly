// A project or kit file into a ByteSink, for a test that collects it, writes it to a disk or a modelled card, or
// refuses it.
#pragma once

#include <vector>

#include "app/Kit.h"
#include "app/ProjectFile.h"

namespace app {

template <class Encode>
bool saveTo(ByteSink& out, Encode&& encode) {
    // (kept: clearing a megabyte for each save was a tenth of the panel tests' time)
    static std::vector<uint8_t> file(v10::kMaxFileBytes);
    const uint32_t n = encode(file.data(), (uint32_t)file.size());
    return n && out.write(file.data(), n);
}
inline bool writeProject(const Project& pj, ByteSink& out, const SampleLib* lib = nullptr) {
    return saveTo(out, [&](uint8_t* p, uint32_t room) { return encodeProject(pj, p, room, lib); });
}
inline bool writeKit(const Kit& k, ByteSink& out, const SampleLib* lib = nullptr) {
    return saveTo(out, [&](uint8_t* p, uint32_t room) { return encodeKit(k, p, room, lib); });
}

}   // namespace app
