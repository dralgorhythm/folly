#ifndef __PACKEDFORM_H
#define __PACKEDFORM_H

#include <stddef.h>
#include <stdint.h>

// The packed form, for both ends: tools/squeeze.cpp writes it where the firmware is built, memory::unpack() reads it at start-up. It is LZMA, but the code
// comes first, each halfword with its high byte ahead of the low one, and what a byte is likely to be is learned apart for an instruction's first and second
// halfword: the high byte says what the rest of it can be. That is 3% smaller than plain LZMA, for 2% more bits to read.
namespace memory::packed {

using Chance = uint16_t;                  // that a bit is 0, of 2048
constexpr int kEven = 1024, kLearn = 5;

constexpr int kStates = 12, kFirstLiteral = 7;   // states below that: the last thing read was a literal
constexpr int kKinds = 4;                 // of byte: in the code high or low, of a first or a second halfword. What follows the code: even or odd
constexpr int kLenStates = 4, kAligned = 16;
constexpr int kNearSlots = 14;            // distances below this slot have bits of their own; above it all but the last four are even chances
constexpr int kTrees = 84, kNearlyTrees = kKinds + 1;
constexpr uint32_t kLongest = 273, kShortNear = 10, kShortMid = 18;

struct Length { Chance far, farther, near[kKinds][8], mid[kKinds][8], high[256]; };

struct Model {
    Chance match[kStates][kKinds], rep[kStates], rep0[kStates], rep1[kStates], rep2[kStates], rep0Long[kStates][kKinds];
    Chance slot[kLenStates][64], dist[128], aligned[kAligned];
    Length matchLen, repLen;
    Chance plain[kTrees][256], nearly[kNearlyTrees][2][256];   // a byte's; and that of one that the last distance foretells, by the bit it foretells

    void clear() { for (Chance* p = (Chance*)this; p < (Chance*)(this + 1); ++p) *p = kEven; }
};

inline int afterLiteral(int state) { return state < 4 ? 0 : state < 10 ? state - 3 : state - 6; }
inline int lenState(uint32_t n) { return n < kLenStates + 2 ? (int)n - 2 : kLenStates - 1; }

// The next byte's place, which both ends know from the bytes before it.
class Place {
public:
    Place(const uint8_t* out, uint32_t code) : out_(out), code_(code) {}

    uint32_t pos() const { return pos_; }
    int kind() const { return (int)(pos_ & 1) | second_ << 1; }
    int nearly() const { return pos_ < code_ ? kind() : kKinds; }
    int tree() const {
        if (!pos_) return 0;
        const uint8_t* const at = out_ + pos_;
        const int odd = pos_ & 1;
        if (pos_ >= code_) return 68 + (odd << 3 | at[-1] >> 5);
        if (second_) return 36 + (odd << 4 | (at[odd ? -3 : -2] >> 1 & 15));   // by the first halfword's high byte
        return odd ? 4 + (at[-1] >> 3) : at[-2] >> 6;
    }
    void pass(uint32_t n) {   // that many bytes are there now
        const uint32_t from = pos_;
        pos_ += n;
        if (from >= code_) return;
        for (const uint8_t *high = out_ + (from & ~1u), *const end = out_ + (pos_ & ~1u); high < end; high += 2)
            second_ = !second_ && *high >= 0xE8;   // Thumb-2: 0b11101, 0b1111x: there is a second one
        if (pos_ >= code_) second_ = 0;
    }

private:
    const uint8_t* out_;
    uint32_t code_, pos_ = 0;
    int second_ = 0;
};

class Reader {
public:
    Reader(Model& m, const uint8_t* in) : m_(m), in_(in + 1) {   // (the first byte is always 0)
        m.clear();
        for (int i = 0; i < 4; ++i) code_ = code_ << 8 | *in_++;   // count-ok: the bytes of a uint32_t
    }

    // The first `code` bytes are code.
    void read(uint8_t* const out, uint32_t bytes, uint32_t code) {
        uint32_t back[4] = {0, 0, 0, 0};   // count-ok: LZMA keeps the last four distances, less one
        int state = 0;
        Place at(out, code);
        while (at.pos() < bytes) {
            const uint32_t pos = at.pos();
            const int kind = at.kind();
            if (!bit(m_.match[state][kind])) {
                Chance* const plain = m_.plain[at.tree()];
                out[pos] = state < kFirstLiteral ? (uint8_t)tree(plain, 8) : nearly(plain, m_.nearly[at.nearly()], out[pos - back[0] - 1]);
                at.pass(1);
                state = afterLiteral(state);
                continue;
            }
            const bool plain = state < kFirstLiteral;
            uint32_t n = 1;
            if (!bit(m_.rep[state])) {
                back[3] = back[2]; back[2] = back[1]; back[1] = back[0];
                n = length(m_.matchLen, kind);
                back[0] = distance(n);
                state = plain ? 7 : 10;
            } else {
                bool one = false;
                if (!bit(m_.rep0[state])) {
                    one = !bit(m_.rep0Long[state][kind]);
                } else {
                    const int which = !bit(m_.rep1[state]) ? 1 : 2 + bit(m_.rep2[state]);
                    const uint32_t d = back[which];
                    for (int i = which; i > 0; --i) back[i] = back[i - 1];
                    back[0] = d;
                }
                if (!one) n = length(m_.repLen, kind);
                state = one ? (plain ? 9 : 11) : plain ? 8 : 11;
            }
            if (back[0] >= pos || n > bytes - pos) return;   // not what was packed: the checksum says so
            for (uint8_t *to = out + pos, *const end = to + n; to < end; ++to) *to = to[-(int)back[0] - 1];
            at.pass(n);
        }
    }

private:
    [[gnu::always_inline]] void refill() {
        if (range_ >> 24) return;
        range_ <<= 8;
        code_ = code_ << 8 | *in_++;
    }
    int bit(Chance& p) { return quick(p); }
    [[gnu::always_inline]] int quick(Chance& p) {   // (inlined where nearly all of the time goes)
        refill();
        const uint32_t zero = (range_ >> 11) * p;
        if (code_ < zero) {
            range_ = zero;
            p = (Chance)(p + ((2048 - p) >> kLearn));
            return 0;
        }
        range_ -= zero;
        code_ -= zero;
        p = (Chance)(p - (p >> kLearn));
        return 1;
    }
    uint32_t tree(Chance* p, int bits) {
        uint32_t node = 1;
        for (int i = 0; i < bits; ++i) node = node << 1 | quick(p[node]);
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
    uint8_t nearly(Chance* plain, Chance (*near)[256], uint32_t guess) {   // until a bit is not the one foretold
        uint32_t node = 1;
        while (node < 0x100) {
            const int g = guess >> 7 & 1;
            guess <<= 1;
            const int b = quick(near[g][node]);
            node = node << 1 | b;
            if (b != g) break;
        }
        while (node < 0x100) node = node << 1 | bit(plain[node]);
        return (uint8_t)node;
    }
    uint32_t length(Length& l, int kind) {
        if (!bit(l.far)) return 2 + tree(l.near[kind], 3);
        if (!bit(l.farther)) return kShortNear + tree(l.mid[kind], 3);
        return kShortMid + tree(l.high, 8);
    }
    uint32_t distance(uint32_t n) {
        const uint32_t slot = tree(m_.slot[lenState(n)], 6);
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

// Calls are packed with the address they reach in place of the distance to it, so that calls of one function look alike (`way` 1), and every halfword of
// the code with its high byte first. Back again: `way` -1.
inline void turnCode(uint8_t* bytes, uint32_t code, int way) {
    uint16_t *const op = (uint16_t*)bytes, *const end = op + code / 2;   // (both ends are little-endian machines)
    const auto turned = [](uint32_t v, bool on) { return (uint16_t)(on ? v << 8 | v >> 8 : v); };
    for (uint16_t* p = op; p < end; ++p) {
        const uint32_t a = turned(p[0], way < 0), b = p + 1 < end ? turned(p[1], way < 0) : 0;
        if ((a & 0xF800) == 0xF000 && (b & 0xF800) == 0xF800) {   // BL
            const uint32_t to = ((a & 0x7FF) << 11 | (b & 0x7FF)) + (uint32_t)way * (uint32_t)(p - op + 2);
            *p++ = turned(0xF000 | (to >> 11 & 0x7FF), way > 0);
            *p = turned(0xF800 | (to & 0x7FF), way > 0);
        } else {
            *p = turned(a, way > 0);
        }
    }
}

}  // namespace memory::packed

#endif
