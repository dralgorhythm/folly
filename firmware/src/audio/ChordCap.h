#ifndef __AUDIO_CHORD_CAP_H
#define __AUDIO_CHORD_CAP_H

#include <stdint.h>

namespace audio {

// Which notes of a chord wider than its lane's voices start (bit i: note i of `midi`, n <= 64, in the order they were queued). The top note
// always does, since it carries the tune; then the first of the others, which is the root of a chord queued from its root up.
inline uint64_t chordKept(const uint8_t* midi, int n, int voices) {
    if (n <= voices) return ~0ull;
    int top = 0;
    for (int i = 1; i < n; ++i) if (midi[i] > midi[top]) top = i;
    uint64_t kept = 1ull << top;
    for (int i = 0, k = 1; i < n && k < voices; ++i)
        if (i != top) { kept |= 1ull << i; ++k; }
    return kept;
}

}  // namespace audio

#endif
