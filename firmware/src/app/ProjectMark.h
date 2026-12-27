#ifndef __APP_PROJECTMARK_H
#define __APP_PROJECTMARK_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "app/Model.h"
#include "app/ProjectParts.h"

// A 32-bit fingerprint of what the player made in a project (Ui::edited), without what the device works out itself
// (idle, ampHeld, the loop fits) and library phrases no lane plays. Reads some 150 KB of SDRAM: on a key press, never
// every tick. Main loop only.
namespace app {

inline uint32_t markBytes(uint32_t h, const void* from, size_t n) {
    const uint8_t* p = (const uint8_t*)from;
    for (; n >= sizeof(uint32_t); n -= sizeof(uint32_t), p += sizeof(uint32_t)) {
        uint32_t w;
        memcpy(&w, p, sizeof(w));
        h = (h ^ w) * 0x01000193u;
        h ^= h >> 15;   // else a word's top bits never reach the low ones
    }
    for (; n; --n, ++p) h = (h ^ *p) * 0x01000193u;
    return h;
}

inline uint32_t projectMark(const v10::Project& pj) {
    using P = v10::Project;
    const uint8_t* b = (const uint8_t*)&pj;
    uint32_t h = markBytes(0x811c9dc5u, b, parts::kOwnFrom);
    h = markBytes(h, b + parts::kOwnTo, offsetof(P, loops) - parts::kOwnTo);
    for (const v10::Phrase& p : pj.phrases)
        if (isOwnPhrase(p.id) || (p.id && phraseInUse(pj, p.id))) h = markBytes(h, &p, sizeof(p));
    constexpr size_t kAfter = offsetof(P, phrases) + sizeof(P::phrases);
    return markBytes(h, b + kAfter, sizeof(P) - kAfter);
}

}   // namespace app

#endif
