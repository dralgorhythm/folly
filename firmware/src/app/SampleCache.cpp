#include "app/SampleCache.h"

#include <string.h>

namespace app {

static bool within(const SampleItem& it, const int16_t* base, size_t frames) {
    return it.data && it.data >= base && it.data < base + frames;
}

void SampleCache::sort(const SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep) {
    n_ = 0;
    for (int i = 0; i < lib.count; ++i) {
        if (!keep[i] || !within(lib.items[i], base, used)) continue;
        const uint32_t at = (uint32_t)(lib.items[i].data - base);
        int k = n_++;
        for (; k > 0 && at_[k - 1] > at; --k) {
            at_[k] = at_[k - 1];
            order_[k] = order_[k - 1];
        }
        at_[k] = at;
        order_[k] = (int16_t)i;
    }
}

size_t SampleCache::makeHole(SampleLib& lib, const int16_t* base, size_t used, size_t limit, const SampleSet& keep,
                             size_t need) {
    if (!need) return kNone;
    sort(lib, base, used, keep);
    size_t at = 0;
    for (int k = 0; k <= n_; ++k) {
        const size_t end = k < n_ ? at_[k] : limit;
        if (end >= at && end - at >= need) {
            for (int i = 0; i < lib.count; ++i) {
                SampleItem& it = lib.items[i];
                if (!within(it, base, used)) continue;
                const size_t from = (size_t)(it.data - base);
                // a kept one never overlaps: the hole ends where it starts
                if (from < at + need && from + it.length > at) it.data = nullptr;
            }
            return at;
        }
        if (k < n_) at = at_[k] + lib.items[order_[k]].length;
    }
    return kNone;
}

void SampleCache::lift(SampleLib& lib, const int16_t* base, size_t used, const SampleSet& keep) {
    sort(lib, base, used, keep);
    for (int i = 0; i < lib.count; ++i)
        if (within(lib.items[i], base, used)) lib.items[i].data = nullptr;
}

size_t SampleCache::pack(SampleLib& lib, int16_t* base) {
    size_t at = 0;
    for (int k = 0; k < n_; ++k) {
        SampleItem& it = lib.items[order_[k]];
        if (at != at_[k]) memmove(base + at, base + at_[k], it.length * sizeof(int16_t));
        __atomic_signal_fence(__ATOMIC_SEQ_CST);   // the audio first: a hit may start the moment the pointer is back
        it.data = base + at;
        at += it.length;
    }
    n_ = 0;
    return at;
}

}   // namespace app
