#ifndef __PACKEDFORM_H
#define __PACKEDFORM_H

#include <stddef.h>
#include <stdint.h>

// The packed form: tools/squeeze.cpp writes it, memory::unpack() reads it at start-up. LZMA, with two changes: the code
// comes first, each halfword high byte first and an instruction's two halfwords modelled apart; a literal's bits are
// predicted by the mean of two contexts.
namespace memory::packed {

using Chance = uint16_t;   // that a bit is 0, of 65,536, less kOff: it stays that far off either end
constexpr uint32_t kOff = 512, kMost = 65536 - 2 * kOff;
constexpr Chance kEven = kMost / 2;
template <int kSlow>
[[gnu::always_inline]] inline Chance learned(uint32_t p, int b) {
    return (Chance)(p - (p >> kSlow) + (b ? 0 : kMost >> kSlow));
}
// adaptation shifts: a chance used alone, and the two of a mean
constexpr int kAlone = 5, kFirst = 4, kOther = 3;
// of 2^32
inline uint32_t share(uint32_t p) { return (p + kOff) << 16; }
inline uint32_t share(uint32_t p, uint32_t q) { return (p + q + 2 * kOff) << 15; }
inline uint32_t part(uint32_t range, uint32_t share) { return (uint32_t)((uint64_t)range * share >> 32); }

constexpr int kStates = 12, kFirstLiteral = 7;   // states below that: the last item was a literal
// of byte: in the code high or low, of a first or a second halfword; after it even or odd
constexpr int kKinds = 4;
constexpr int kLenStates = 4, kAlignedBits = 4, kAligned = 1 << kAlignedBits;
// slots below this have modelled bits; above, all but the last four bits are even chances
constexpr int kNearSlots = 14;
constexpr int kTrees = 96, kNearlyTrees = kKinds + 1;
constexpr uint32_t kLongest = 273, kShortNear = 10, kShortMid = 18;

struct Length {
    Chance far, farther, near[kKinds][8], mid[kKinds][8], high[256];
};

struct Model {
    Chance match[kStates][kKinds], rep[kStates], rep0[kStates], rep1[kStates], rep2[kStates], rep0Long[kStates][kKinds];
    Chance slot[kLenStates][64], dist[128], aligned[kAligned];
    Length matchLen, repLen;
    // a literal's; and one's whose match byte (at the last distance) predicts it, by the bit predicted
    Chance plain[kTrees][256], nearly[kNearlyTrees][2][256];
};
constexpr int kRows = 192;
struct Second {
    Chance plain[kRows][256];
};   // a literal's second context

// An upper byte that says much about the lower one has a row of its own. By its upper four bits: the first row, and how
// many of the lower four are ignored.
constexpr struct {
    uint8_t row, shift;
} kUpper[16] = {{0, 3},  {2, 4},  {3, 4},  {4, 4},  {5, 0},  {21, 4}, {22, 2}, {26, 4},
                {27, 4}, {28, 4}, {29, 4}, {30, 1}, {38, 4}, {39, 1}, {47, 0}, {63, 0}};

template <typename T>
void clear(T& t) {
    for (Chance* p = (Chance*)&t; p < (Chance*)(&t + 1); ++p) *p = kEven;
}

inline int afterLiteral(int state) { return state < 4 ? 0 : state < 10 ? state - 3 : state - 6; }
inline int lenState(uint32_t n) { return n < kLenStates + 2 ? (int)n - 2 : kLenStates - 1; }

// The place in the output: both ends know it from the bytes before.
class Place {
   public:
    Place(const uint8_t* out, uint32_t code) : out_(out), code_(code) {}

    uint32_t pos() const { return pos_; }
    int kind() const { return (int)(pos_ & 1) | second_ << 1; }
    int nearly() const { return pos_ < code_ ? kind() : kKinds; }
    // The rows of Model::plain and of Second: an upper byte by the halfword before, a lower one by its upper one.
    struct Rows {
        int one, other;
    };
    Rows rows() const {
        const uint8_t* const at = out_ + pos_;
        if (pos_ >= code_) return {(int)(pos_ & 3), pos_ > 3 && !at[-4]};
        if (!pos_) return {4, 0};
        const int odd = pos_ & 1;
        if (second_) {
            const int first = at[odd ? -3 : -2];   // the upper byte of the first halfword: 0xE8 at least
            return odd ? Rows{80 + (first >> 1 & 15), 96 + (at[-2] >> 4)} : Rows{72 + (first >> 2 & 7), first & 31};
        }
        const int upper = at[odd ? -1 : -2];
        return odd ? Rows{8 + (upper >> 2), 112 + kUpper[upper >> 4].row + ((upper & 15) >> kUpper[upper >> 4].shift)}
                   : Rows{4, 32 + (upper >> 2)};
    }
    void passOne() {
        const uint32_t from = pos_++;
        if (!(from & 1) || from >= code_) return;
        second_ = !second_ && out_[from - 1] >= 0xE8 && pos_ < code_;
    }
    void pass(uint32_t n) {   // n bytes were added
        const uint32_t from = pos_;
        pos_ += n;
        if (from >= code_) return;
        for (const uint8_t *high = out_ + (from & ~1u), *const end = out_ + (pos_ & ~1u); high < end; high += 2)
            second_ = !second_ && *high >= 0xE8;   // Thumb-2: 0b11101 or 0b1111x starts a two-halfword instruction
        if (pos_ >= code_) second_ = 0;
    }

   private:
    const uint8_t* out_;
    uint32_t code_, pos_ = 0;
    int second_ = 0;
};

class Reader {
   public:
    // the first byte is always 0
    Reader(Model& m, Second& second, const uint8_t* in) : m_(m), second_(second), start_{0xFFFFFFFFu, 0, in + 1} {
        clear(m);
        clear(second);
        for (int i = 0; i < 4; ++i) start_.code = start_.code << 8 | *start_.in++;
    }

    // The first `code` bytes are code.
    void read(uint8_t* const out, uint32_t bytes, uint32_t code) {
        uint32_t back[4] = {0, 0, 0, 0};   // the last four distances, less one, as in LZMA
        int state = 0;
        Place at(out, code);
        Coder c = start_;   // passed by value, so that it stays in registers
        while (at.pos() < bytes) {
            const uint32_t pos = at.pos();
            const int kind = at.kind();
            if (!bit(c, m_.match[state][kind])) {
                const Place::Rows rows = at.rows();
                const bool guess = state >= kFirstLiteral;
                const Got byte = literal(c, m_.plain[rows.one], second_.plain[rows.other],
                                         guess ? m_.nearly[at.nearly()] : nullptr, guess ? out[pos - back[0] - 1] : 0);
                c = byte.then;
                out[pos] = (uint8_t)byte.v;
                at.passOne();
                state = afterLiteral(state);
                continue;
            }
            const bool plain = state < kFirstLiteral;
            uint32_t n = 1;
            if (!bit(c, m_.rep[state])) {
                back[3] = back[2];
                back[2] = back[1];
                back[1] = back[0];
                const Got length = this->length(c, m_.matchLen, kind),
                          d = distance(length.then, m_.slot[lenState(n = length.v)]);
                back[0] = d.v;
                c = d.then;
                state = plain ? 7 : 10;
            } else {
                bool one = false;
                if (!bit(c, m_.rep0[state])) {
                    one = !bit(c, m_.rep0Long[state][kind]);
                } else {
                    const int which = !bit(c, m_.rep1[state]) ? 1 : 2 + bit(c, m_.rep2[state]);
                    const uint32_t d = back[which];
                    for (int i = which; i > 0; --i) back[i] = back[i - 1];
                    back[0] = d;
                }
                if (!one) {
                    const Got length = this->length(c, m_.repLen, kind);
                    n = length.v;
                    c = length.then;
                }
                state = one ? (plain ? 9 : 11) : plain ? 8 : 11;
            }
            if (back[0] >= pos || n > bytes - pos) return;   // damaged: the checksum will fail
            for (uint8_t *to = out + pos, *const end = to + n; to < end; ++to) *to = to[-(int)back[0] - 1];
            at.pass(n);
        }
    }

   private:
    struct Coder {
        uint32_t range, code;
        const uint8_t* in;
    };
    struct Got {
        uint32_t v;
        Coder then;
    };

    [[gnu::always_inline]] static void refill(Coder& c) {
        if (c.range >> 24) return;
        c.range <<= 8;
        c.code = c.code << 8 | *c.in++;
    }
    // One bit, by one chance or the mean of two: `node` becomes twice itself, and one more if the bit is 1. By hand for
    // the board, which spends most of its start here, and without a branch on the bit, which nobody can foresee.
    // tools/pack_image.py compares what it unpacks with what went in, for every image.
    [[gnu::always_inline]] static void bit(Coder& c, uint32_t& node, Chance* one) {
#ifdef __ARM_ARCH_7EM__
        uint32_t p, zero, rest;
        asm("ldrh %[p], [%[one], %[node], lsl #1]\n\t"
            "cmp %[range], #0x1000000\n\t"
            "bcs 1f\n\t"
            "ldrb %[rest], [%[in]], #1\n\t"
            "lsl %[range], %[range], #8\n\t"
            "orr %[code], %[rest], %[code], lsl #8\n"
            "1:\n\t"
            "add %[zero], %[p], %[off]\n\t"
            "lsl %[zero], %[zero], #16\n\t"
            "sub %[p], %[p], %[p], lsr %[slow]\n\t"
            "umull %[rest], %[zero], %[range], %[zero]\n\t"
            "subs %[rest], %[code], %[zero]\n\t"
            "itete cs\n\t"
            "subcs %[range], %[range], %[zero]\n\t"
            "movcc %[range], %[zero]\n\t"
            "movcs %[code], %[rest]\n\t"
            "addcc %[p], %[p], %[up]\n\t"
            "strh %[p], [%[one], %[node], lsl #1]\n\t"
            "adc %[node], %[node], %[node]"
            : [range] "+&r"(c.range), [code] "+&r"(c.code), [in] "+&r"(c.in), [node] "+&r"(node), [p] "=&r"(p),
              [zero] "=&r"(zero), [rest] "=&r"(rest)
            : [one] "r"(one), [off] "I"(kOff), [slow] "I"(kAlone), [up] "I"(kMost >> kAlone)
            : "cc", "memory");
#else
        const int b = below(c, share(one[node]));
        one[node] = learned<kAlone>(one[node], b);
        node = node << 1 | (uint32_t)b;
#endif
    }
    [[gnu::always_inline]] static void bit(Coder& c, uint32_t& node, Chance* one, Chance* other) {
#ifdef __ARM_ARCH_7EM__
        uint32_t p, q, zero, rest;
        asm("ldrh %[p], [%[one], %[node], lsl #1]\n\t"
            "ldrh %[q], [%[other], %[node], lsl #1]\n\t"
            "cmp %[range], #0x1000000\n\t"
            "add %[zero], %[p], %[q]\n\t"
            "bcs 1f\n\t"
            "ldrb %[rest], [%[in]], #1\n\t"
            "lsl %[range], %[range], #8\n\t"
            "orr %[code], %[rest], %[code], lsl #8\n"
            "1:\n\t"
            "add %[zero], %[off], %[zero], lsl #15\n\t"
            "sub %[p], %[p], %[p], lsr %[slow]\n\t"
            "umull %[rest], %[zero], %[range], %[zero]\n\t"
            "sub %[q], %[q], %[q], lsr %[slowq]\n\t"
            "subs %[rest], %[code], %[zero]\n\t"
            "itete cs\n\t"
            "subcs %[range], %[range], %[zero]\n\t"
            "movcc %[range], %[zero]\n\t"
            "movcs %[code], %[rest]\n\t"
            "addcc %[p], %[p], %[up]\n\t"
            "it cc\n\t"
            "addcc %[q], %[q], %[upq]\n\t"
            "strh %[p], [%[one], %[node], lsl #1]\n\t"
            "strh %[q], [%[other], %[node], lsl #1]\n\t"
            "adc %[node], %[node], %[node]"
            : [range] "+&r"(c.range), [code] "+&r"(c.code), [in] "+&r"(c.in), [node] "+&r"(node), [p] "=&r"(p),
              [q] "=&r"(q), [zero] "=&r"(zero), [rest] "=&r"(rest)
            : [one] "r"(one), [other] "r"(other), [off] "r"(share(0, 0)), [slow] "I"(kFirst), [slowq] "I"(kOther),
              [up] "I"(kMost >> kFirst), [upq] "I"(kMost >> kOther)
            : "cc", "memory");
#else
        const int b = below(c, share(one[node], other[node]));
        one[node] = learned<kFirst>(one[node], b);
        other[node] = learned<kOther>(other[node], b);
        node = node << 1 | (uint32_t)b;
#endif
    }
    [[gnu::always_inline]] static bool bit(Coder& c, Chance& p) {
        uint32_t node = 0;
        bit(c, node, &p);
        return node;
    }
#ifndef __ARM_ARCH_7EM__
    static int below(Coder& c, uint32_t share) {
        refill(c);
        const uint32_t zero = part(c.range, share);
        const int b = c.code >= zero;
        c.range = b ? c.range - zero : zero;
        c.code -= b ? zero : 0;
        return b;
    }
#endif
    [[gnu::always_inline]] static Got literal(Coder c, Chance* plain, Chance* other, Chance (*near)[256],
                                              uint32_t guess) {
        uint32_t node = 1;
        while (near && node < 0x100) {   // until a bit differs from the predicted one
            const uint32_t g = guess >> 7 & 1;
            guess <<= 1;
            bit(c, node, near[g]);
            if ((node & 1) != g) break;
        }
        while (node < 0x100) bit(c, node, plain, other);
        return {node, c};
    }
    // Not inlined: each has the registers for itself. `end`: 1 << bits; `first`: the lowest value
    [[gnu::noinline]] static Got tree(Coder c, Chance* p, uint32_t end, uint32_t first) {
        uint32_t node = 1;
        while (node < end) bit(c, node, p);
        return {node - end + first, c};
    }
    [[gnu::noinline]] static Got length(Coder c, Length& l, int kind) {
        if (!bit(c, l.far)) return tree(c, l.near[kind], 8, 2);
        if (!bit(c, l.farther)) return tree(c, l.mid[kind], 8, kShortNear);
        return tree(c, l.high, 256, kShortMid);
    }
    [[gnu::noinline]] Got distance(Coder c, Chance* slots) {
        const Got slot = tree(c, slots, 64, 0);
        if (slot.v < 4) return slot;
        c = slot.then;
        uint32_t bits = (slot.v >> 1) - 1, d = (2 | (slot.v & 1)) << bits;
        Chance* low = m_.dist + d - slot.v;
        if (slot.v >= kNearSlots) {
            uint32_t v = 0;
            for (; bits > kAlignedBits; --bits) {
                refill(c);
                c.range >>= 1;
                const uint32_t b = c.code >= c.range;
                if (b) c.code -= c.range;
                v = v << 1 | b;
            }
            d += v << kAlignedBits;
            low = m_.aligned;
        }
        for (uint32_t node = 1, i = 0; i < bits; ++i) {   // lowest bit first
            bit(c, node, low);
            d += (node & 1) << i;
        }
        return {d, c};
    }

    Model& m_;
    Second& second_;
    Coder start_;
};

// A sum of the words, and a rotated sum of the sums, which depends on their order: a CRC-32 would add 20 ms to the
// start.
inline uint32_t checksum(const void* data, uint32_t bytes) {
    using Word [[gnu::may_alias]] = uint32_t;   // turnCode() writes halfwords
    uint32_t sum = 0, sums = 0;
    for (const Word *w = (const Word*)data, *const end = w + bytes / sizeof(Word); w < end; ++w) {
        sum += *w;
        sums = (sums << 5 | sums >> 27) + sum;
    }
    return sums;
}

// `way` 1: a call gets the address it reaches in place of the distance to it, so calls of one function look alike, and
// each halfword its high byte first. -1: back again.
inline void turnCode(uint8_t* bytes, uint32_t code, int way) {
    uint16_t *const op = (uint16_t*)bytes, *const end = op + code / 2;   // both ends are little-endian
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

}   // namespace memory::packed

#endif
