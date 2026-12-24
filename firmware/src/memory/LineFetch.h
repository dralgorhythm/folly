// Copies out of the SDRAM that the chip's own copier (MDMA channel 0) makes while the processor works, for a reader that knows a block ahead what it will
// read. DBOY_PLATE_FETCH is the only user (fx/FxPlate.cpp).
//
// The copier does not see the processor's data cache: what it is to read must have been written back, long enough before. So a writer says what it wrote
// (`written`), and nothing asks for a sample until two blocks after. A copy that is not done when it is wanted is not waited for: the reader reads the
// SDRAM itself, and hears the same.
#pragma once
#include <stdint.h>

namespace memory {

class LineFetch {
   public:
    static constexpr int kMost = 13;    // count-ok: copies in one go: every place FxPlate reads its long lines at
    static constexpr int kLine = 32;    // count-ok: bytes in a cache line. A copy starts on one, at both ends, and is whole lines
    void watch(const void* from, int bytes);   // once, before anything else: the memory the copies come from, as it is now
    void written(const void* at, int bytes);   // the processor wrote here
    bool idle();                               // the last go is done (never again after a copier's error)
    void add(int k, void* to, const void* from, int bytes);   // copy k of the next go; only while idle
    void go(int count);
    uint32_t found = 0, missed = 0;            // blocks whose reader found its copies there, and not (NEMDIAG.TXT)
};
extern LineFetch lineFetch;

}  // namespace memory
