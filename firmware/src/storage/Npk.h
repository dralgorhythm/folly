#ifndef __STORAGE_NPK_H
#define __STORAGE_NPK_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

// A data pack (NPK1, tools/bake_pack.py is the format's home) read in place: the header and the section table are checked against the file,
// then a section is read by offset when it is wanted, so a pack of megabytes (PRISM's card banks) never sits in memory. Every number is
// little endian; every length is checked against the file; a reader skips a tag it does not know.
//   header 16 bytes: "NPK1", u16 format (1), u16 sections, u32 file size, u32 CRC-32 (zlib) of bytes 16..size
//   table  sections x 12 bytes: 4-byte tag, u32 offset from the file start, u32 length
// npkOpen does not read the whole file for its CRC (a 3 MB pack would stall the main loop): a section that needs to be trusted carries its own
// CRC (audio/WaveBanks.h "BANK"), and npkCrcOk checks the file's for a pack small enough to read through.
namespace storage {

// Where a pack's bytes come from: a card file on the board, a file or a buffer in the host tests.
class NpkSource {
   public:
    virtual ~NpkSource() {}
    virtual uint32_t size() = 0;
    virtual bool readAt(uint32_t offset, void* dst, uint32_t bytes) = 0;   // exactly that many, or false
};

constexpr uint32_t kNpkHeader = 16, kNpkEntry = 12;
constexpr uint16_t kNpkFormat = 1;
constexpr uint16_t kNpkMaxSections = 1024;

struct NpkSection { char tag[4]; uint32_t offset, bytes; };

inline uint32_t npkRd16(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8); }
inline uint32_t npkRd32(const uint8_t* p) { return npkRd16(p) | (npkRd16(p + 2) << 16); }
inline void npkWr16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
inline void npkWr32(uint8_t* p, uint32_t v) { npkWr16(p, v); npkWr16(p + 2, v >> 16); }

// CRC-32 (zlib's) in steps: from 0xFFFFFFFF, complement at the end.
inline uint32_t npkCrcUpdate(uint32_t c, const uint8_t* d, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        c ^= d[i];
        for (int k = 0; k < 8; ++k) c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));   // count-ok: bits in a byte
    }
    return c;
}

// The header and the table's place in the file. false: not a pack this firmware reads.
inline bool npkOpen(NpkSource& s, uint16_t& sections) {
    uint8_t h[kNpkHeader];
    const uint32_t size = s.size();
    if (size < kNpkHeader || !s.readAt(0, h, kNpkHeader)) return false;
    if (memcmp(h, "NPK1", 4) != 0 || npkRd16(h + 4) != kNpkFormat || npkRd32(h + 8) != size) return false;
    const uint32_t n = npkRd16(h + 6);
    if (n > kNpkMaxSections || kNpkHeader + n * kNpkEntry > size) return false;
    sections = (uint16_t)n;
    return true;
}

// Section i of an opened pack. false: it lies outside the file (or over the table).
inline bool npkSection(NpkSource& s, uint16_t sections, int i, NpkSection& out) {
    if (i < 0 || i >= sections) return false;
    uint8_t e[kNpkEntry];
    if (!s.readAt(kNpkHeader + (uint32_t)i * kNpkEntry, e, kNpkEntry)) return false;
    memcpy(out.tag, e, 4);
    out.offset = npkRd32(e + 4);
    out.bytes = npkRd32(e + 8);
    const uint32_t size = s.size(), table = kNpkHeader + (uint32_t)sections * kNpkEntry;
    return out.offset >= table && out.offset <= size && out.bytes <= size - out.offset;
}

// The whole file against the header's CRC, read through buf. For small packs only.
inline bool npkCrcOk(NpkSource& s, uint8_t* buf, uint32_t bufBytes) {
    uint8_t h[kNpkHeader];
    if (!bufBytes || !s.readAt(0, h, kNpkHeader)) return false;
    uint32_t c = 0xFFFFFFFFu;
    for (uint32_t at = kNpkHeader, size = s.size(); at < size;) {
        const uint32_t n = size - at < bufBytes ? size - at : bufBytes;
        if (!s.readAt(at, buf, n)) return false;
        c = npkCrcUpdate(c, buf, n);
        at += n;
    }
    return ~c == npkRd32(h + 12);
}

}  // namespace storage

#endif
