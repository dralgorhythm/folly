#ifndef __STORAGE_NPK_H
#define __STORAGE_NPK_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "core/Bytes.h"

// A data pack (NPK1; tools/bake_pack.py is the format's home) read in place: a section is read by offset when wanted,
// so a big pack never sits in memory. Little endian; every length is checked against the file; a reader skips a tag it
// does not know.
//   header 16 bytes: "NPK1", u16 format (1), u16 sections, u32 file size, u32 CRC-32 (zlib) of bytes 16..size
//   table  sections x 12 bytes: 4-byte tag, u32 offset from the file start, u32 length
// npkOpen does not check the file's CRC (a 3 MB pack would stall the main loop): a section that must be trusted carries
// its own (audio/WaveBanks.h "BANK").
namespace storage {

class NpkSource {
   public:
    virtual ~NpkSource() {}
    virtual uint32_t size() = 0;
    virtual bool readAt(uint32_t offset, void* dst, uint32_t bytes) = 0;   // exactly that many, or false
};

constexpr uint32_t kNpkHeader = 16, kNpkEntry = 12;
constexpr uint16_t kNpkFormat = 1;
constexpr uint16_t kNpkMaxSections = 1024;

struct NpkSection {
    char tag[4];
    uint32_t offset, bytes;
};

// false: not a pack this firmware reads.
inline bool npkOpen(NpkSource& s, uint16_t& sections) {
    uint8_t h[kNpkHeader];
    const uint32_t size = s.size();
    if (size < kNpkHeader || !s.readAt(0, h, kNpkHeader)) return false;
    if (memcmp(h, "NPK1", 4) != 0 || core::rd16(h + 4) != kNpkFormat || core::rd32(h + 8) != size) return false;
    const uint32_t n = core::rd16(h + 6);
    if (n > kNpkMaxSections || kNpkHeader + n * kNpkEntry > size) return false;
    sections = (uint16_t)n;
    return true;
}

// false: section i lies outside the file or over the table.
inline bool npkSection(NpkSource& s, uint16_t sections, int i, NpkSection& out) {
    if (i < 0 || i >= sections) return false;
    uint8_t e[kNpkEntry];
    if (!s.readAt(kNpkHeader + (uint32_t)i * kNpkEntry, e, kNpkEntry)) return false;
    memcpy(out.tag, e, 4);
    out.offset = core::rd32(e + 4);
    out.bytes = core::rd32(e + 8);
    const uint32_t size = s.size(), table = kNpkHeader + (uint32_t)sections * kNpkEntry;
    return out.offset >= table && out.offset <= size && out.bytes <= size - out.offset;
}

}   // namespace storage

#endif
