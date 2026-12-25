#include "memory/Packed.h"

#include "core/Crc32.h"
#include "main.h"
#include "memory/Mpu.h"
#include "memory/SdramHeap.h"

// The linker's: where it is unpacked to (the code for ITCM first, then the tables for RAM_D1), where those two go, and the end of the image, where tools/pack_image.py puts the packed form
extern "C" uint8_t _siitcm[], _epacked[], _copied_on[], _sdata[], _edata[];
extern "C" uint32_t _sitcm[], _eitcm[], _stables[], _etables[], _sd2code[], _ed2code[], _sd3code[], _ed3code[];
extern "C" const uint8_t _sidata[];

namespace {

// LZMA, as tools/pack_image.py's Python writes it (LC, LP, PB there: change both or neither).
constexpr int kLc = 3, kLp = 1, kPb = 1;
constexpr int kStates = 12, kPosStates = 1 << kPb, kLenStates = 4, kAligned = 16;
constexpr int kLiteral = 0x300;           // the tree of a byte, three times: plain, and behind each value of the byte it nearly was
constexpr int kFirstLiteral = 7;          // states below it: the last thing read was a literal
constexpr int kNearSlots = 14;            // distances below this slot have bits of their own; above it all but the last four are even chances

using Chance = uint16_t;                  // that a bit is 0, of 2048

struct Length { Chance far, farther, near[kPosStates << 3], mid[kPosStates << 3], high[256]; };

struct Model {
    Chance match[kStates][kPosStates], rep[kStates], rep0[kStates], rep1[kStates], rep2[kStates], rep0Long[kStates][kPosStates];
    Chance slot[kLenStates][64], dist[128], aligned[kAligned];
    Length matchLen, repLen;
    Chance literal[kLiteral << (kLc + kLp)];
};

class Lzma {
public:
    Lzma(Model& m, const uint8_t* in) : m_(m), in_(in + 1) {   // (the first byte is always 0)
        for (Chance* p = (Chance*)&m; p < (Chance*)(&m + 1); ++p) *p = 1024;
        for (int i = 0; i < 4; ++i) code_ = code_ << 8 | *in_++;   // count-ok: the bytes of a uint32_t
    }

    void unpack(uint8_t* const out, uint8_t* const end) {
        uint32_t back[4] = {0, 0, 0, 0};   // count-ok: LZMA keeps the last four distances, less one
        int state = 0;
        uint8_t* at = out;
        while (at < end) {
            const uint32_t pos = (uint32_t)(at - out);
            const int ps = pos & (kPosStates - 1);
            if (!bit(m_.match[state][ps])) {
                Chance* tree = m_.literal + kLiteral * (((pos & ((1 << kLp) - 1)) << kLc) + (pos ? at[-1] >> (8 - kLc) : 0));
                *at = literal(tree, state < kFirstLiteral ? -1 : at[-(int)back[0] - 1]);
                ++at;
                state = state < 4 ? 0 : state < 10 ? state - 3 : state - 6;
                continue;
            }
            const bool plain = state < kFirstLiteral;
            uint32_t n = 1;
            if (!bit(m_.rep[state])) {
                back[3] = back[2]; back[2] = back[1]; back[1] = back[0];
                n = length(m_.matchLen, ps);
                back[0] = distance(n);
                state = plain ? 7 : 10;
            } else {
                bool one = false;
                if (!bit(m_.rep0[state])) {
                    one = !bit(m_.rep0Long[state][ps]);
                } else {
                    const int which = !bit(m_.rep1[state]) ? 1 : 2 + bit(m_.rep2[state]);
                    const uint32_t d = back[which];
                    for (int i = which; i > 0; --i) back[i] = back[i - 1];
                    back[0] = d;
                }
                if (!one) n = length(m_.repLen, ps);
                state = one ? (plain ? 9 : 11) : plain ? 8 : 11;
            }
            if (back[0] >= pos || n > (uint32_t)(end - at)) return;   // not what was packed: the checksum says so
            for (; n; --n, ++at) *at = at[-(int)back[0] - 1];
        }
    }

private:
    void refill() {
        if (range_ >> 24) return;
        range_ <<= 8;
        code_ = code_ << 8 | *in_++;
    }
    int bit(Chance& p) {
        refill();
        const uint32_t zero = (range_ >> 11) * p;
        if (code_ < zero) {
            range_ = zero;
            p = (Chance)(p + ((2048 - p) >> 5));
            return 0;
        }
        range_ -= zero;
        code_ -= zero;
        p = (Chance)(p - (p >> 5));
        return 1;
    }
    uint32_t tree(Chance* p, int bits) {
        uint32_t node = 1;
        for (int i = 0; i < bits; ++i) node = node << 1 | bit(p[node]);
        return node - (1u << bits);
    }
    uint32_t backwards(Chance* p, int bits) {   // lowest bit first
        uint32_t node = 1, v = 0;
        for (int i = 0; i < bits; ++i) {
            const int b = bit(p[node]);
            node = node << 1 | b;
            v |= (uint32_t)b << i;
        }
        return v;
    }
    uint8_t literal(Chance* p, int nearly) {
        uint32_t node = 1;
        while (node < 0x100) {
            if (nearly < 0) {
                node = node << 1 | bit(p[node]);
                continue;
            }
            const int guess = nearly >> 7 & 1;
            nearly = nearly << 1 & 0xFF;
            const int b = bit(p[((1 + guess) << 8) + node]);
            node = node << 1 | b;
            if (b != guess) nearly = -1;
        }
        return (uint8_t)node;
    }
    uint32_t length(Length& l, int ps) {
        if (!bit(l.far)) return 2 + tree(l.near + (ps << 3), 3);
        if (!bit(l.farther)) return 10 + tree(l.mid + (ps << 3), 3);
        return 18 + tree(l.high, 8);
    }
    uint32_t distance(uint32_t n) {
        const uint32_t slot = tree(m_.slot[n < kLenStates + 2 ? n - 2 : kLenStates - 1], 6);
        if (slot < 4) return slot;
        const int bits = (int)(slot >> 1) - 1;
        const uint32_t top = (2 | (slot & 1)) << bits;
        if (slot < kNearSlots) return top + backwards(m_.dist + top - slot, bits);
        uint32_t v = 0;
        for (int i = 4; i < bits; ++i) {
            refill();
            range_ >>= 1;
            const uint32_t b = code_ >= range_;
            if (b) code_ -= range_;
            v = v << 1 | b;
        }
        return top + (v << 4) + backwards(m_.aligned, 4);
    }

    Model& m_;
    const uint8_t* in_;
    uint32_t range_ = 0xFFFFFFFFu, code_ = 0;
};

// Calls were packed with the address they reach in place of the distance to it, so that calls of one function look alike. Back to distances.
void callsToDistances(uint8_t* code, uint32_t bytes) {
    uint16_t* const op = (uint16_t*)code;
    for (uint32_t i = 0; i + 1 < bytes / 2; ++i) {
        if ((op[i] & 0xF800) != 0xF000 || (op[i + 1] & 0xF800) != 0xF800) continue;   // BL
        const uint32_t to = (op[i] & 0x7FFu) << 11 | (op[i + 1] & 0x7FFu);
        const uint32_t by = to - (i * 2 + 4) / 2;
        op[i] = (uint16_t)(0xF000 | (by >> 11 & 0x7FF));
        op[i + 1] = (uint16_t)(0xF800 | (by & 0x7FF));
        ++i;
    }
}

}  // namespace

namespace memory {

void unpack() {
    const uint8_t* const packed = _sidata + (_edata - _sdata);
    const uint32_t bytes = (uint32_t)(_epacked - _siitcm);
    Lzma(*(Model*)kSdram, packed + sizeof(uint32_t)).unpack(_siitcm, _epacked);
    callsToDistances(_siitcm, bytes);
    if (app::crc32(_siitcm, bytes) != *(const uint32_t*)packed) Error_Handler();
    const uint32_t* from = (const uint32_t*)_siitcm;
    for (uint32_t* to = _sitcm; to < _eitcm;) *to++ = *from++;
    for (uint32_t* to = _stables; to < _etables;) *to++ = *from++;
    for (uint32_t* to = _sd2code; to < _ed2code;) *to++ = *from++;   // (nothing, in a build with the debug mailbox)
    for (uint32_t* to = _sd3code; to < _ed3code;) *to++ = *from++;
    mpuSealPacked();   // (its barriers also stand between the copy and the first call of it)
}

size_t packedGiven() {
    const size_t steps = (size_t)_copied_on / kGivenStep;
    return (steps < kGivenSteps ? steps : kGivenSteps) * kGivenStep;
}

}  // namespace memory
