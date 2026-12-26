// A grey picture as a PNG file, for the screen references (test_screens_golden.cpp): 8 bits a pixel, no loss, a thirtieth of the raw bytes, and a
// pull request on GitHub shows what changed in it. Host tests only; zlib does the packing.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <vector>

#include <zlib.h>

namespace greypng {

inline void put32(std::vector<uint8_t>& o, uint32_t v) { for (int s = 24; s >= 0; s -= 8) o.push_back((uint8_t)(v >> s)); }
inline uint32_t get32(const uint8_t* p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
inline void chunk(std::vector<uint8_t>& o, const char* type, const uint8_t* d, size_t n) {
    put32(o, (uint32_t)n);
    const size_t at = o.size();
    o.insert(o.end(), type, type + 4);
    o.insert(o.end(), d, d + n);
    put32(o, (uint32_t)crc32(0, o.data() + at, (uInt)(n + 4)));
}
static const uint8_t kSign[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

inline bool write(const std::string& path, int w, int h, const uint8_t* grey) {
    std::vector<uint8_t> rows((size_t)h * (w + 1)), o(kSign, kSign + 8);
    for (int y = 0; y < h; ++y) {   // each row as it is (filter 0): flat screens pack best that way
        rows[(size_t)y * (w + 1)] = 0;
        memcpy(&rows[(size_t)y * (w + 1) + 1], grey + (size_t)y * w, (size_t)w);
    }
    uLongf n = compressBound((uLong)rows.size());
    std::vector<uint8_t> z(n);
    if (compress2(z.data(), &n, rows.data(), (uLong)rows.size(), 9) != Z_OK) return false;
    std::vector<uint8_t> head;
    put32(head, (uint32_t)w);
    put32(head, (uint32_t)h);
    for (const uint8_t b : {8, 0, 0, 0, 0}) head.push_back(b);   // 8 bits, grey, deflate, no filter choice, not interlaced
    chunk(o, "IHDR", head.data(), head.size());
    chunk(o, "IDAT", z.data(), n);
    chunk(o, "IEND", nullptr, 0);
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    const bool good = fwrite(o.data(), 1, o.size(), f) == o.size();
    return fclose(f) == 0 && good;
}

// False: no file, not an 8-bit grey PNG of w by h, or damaged. Every row filter is read, so a picture saved again by another tool still opens
inline bool read(const std::string& path, int w, int h, std::vector<uint8_t>& grey) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    std::vector<uint8_t> b;
    uint8_t buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) b.insert(b.end(), buf, buf + n);
    fclose(f);
    if (b.size() < 8 || memcmp(b.data(), kSign, 8) != 0) return false;
    std::vector<uint8_t> z;
    bool head = false;
    for (size_t at = 8; at + 12 <= b.size();) {
        const uint32_t n = get32(&b[at]);
        if (at + 12 + n > b.size()) return false;
        const uint8_t* d = &b[at + 8];
        if (!memcmp(&b[at + 4], "IHDR", 4)) head = n == 13 && get32(d) == (uint32_t)w && get32(d + 4) == (uint32_t)h && d[8] == 8 && d[9] == 0 && d[12] == 0;
        if (!memcmp(&b[at + 4], "IDAT", 4)) z.insert(z.end(), d, d + n);
        at += 12 + n;
    }
    if (!head) return false;
    std::vector<uint8_t> rows((size_t)h * (w + 1));
    uLongf n = (uLongf)rows.size();
    if (uncompress(rows.data(), &n, z.data(), (uLong)z.size()) != Z_OK || n != rows.size()) return false;
    grey.assign((size_t)w * h, 0);
    for (int y = 0; y < h; ++y) {
        const uint8_t* in = &rows[(size_t)y * (w + 1)];
        uint8_t* out = &grey[(size_t)y * w];
        const uint8_t* up = y ? out - w : nullptr;
        for (int x = 0; x < w; ++x) {
            const int a = x ? out[x - 1] : 0, c = up ? up[x] : 0, d = x && up ? up[x - 1] : 0;
            int add = 0;
            if (in[0] == 1) add = a;
            else if (in[0] == 2) add = c;
            else if (in[0] == 3) add = (a + c) / 2;
            else if (in[0] == 4) { const int p = a + c - d, pa = abs(p - a), pb = abs(p - c), pc = abs(p - d); add = pa <= pb && pa <= pc ? a : pb <= pc ? c : d; }
            else if (in[0] != 0) return false;
            out[x] = (uint8_t)(in[1 + x] + add);
        }
    }
    return true;
}

}  // namespace greypng
