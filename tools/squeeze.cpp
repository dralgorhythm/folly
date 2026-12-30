// Writes the packed form that memory::unpack() reads (firmware/src/memory/PackedForm.h, which both ends share).
// tools/pack_image.py builds and runs it.
//
//     squeeze CODE_BYTES < RAW > PACKED        the first CODE_BYTES of RAW are Thumb-2 code. PACKED: the checksum of
//     RAW, then the packed form
//
// It looks for the cheapest way through the next 128 bytes, goes half of it and looks again. It does so twice: the
// second time the prices are the mean of what the model has learned by then and of what it will learn soon, which the
// first time has shown. It reads its own work back before it writes it. All its numbers are whole, so that every
// machine makes the same file.
#include "memory/PackedForm.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace memory::packed;

namespace {

using Bytes = std::vector<uint8_t>;
using Price = uint32_t;   // of a bit's 1/256
constexpr Price kNever = ~0u >> 1;
constexpr uint32_t kAhead = 128, kGo = 64;   // bytes planned at once, and how many of them are then written
constexpr int kWays =
    8;   // ways to one place that are followed: they end in different states or at different distances
constexpr int kLooks = 4000;   // earlier places with the same three bytes that are tried
constexpr int kAlike = 8;   // more copies of one length that are noted: how far back each is counts later
constexpr uint32_t kShown = 4096, kSoon = 2048;   // bytes between two notes of the model, and how far ahead "soon" is

Price kPrice[4097];
Price priceOf(uint32_t share, int b) { return kPrice[b ? 4096 - (share >> 20) : share >> 20]; }
Price price(Chance p, int b) { return priceOf(share(p), b); }

// The range coder's other end.
class Writer {
   public:
    void bit(Chance& p, int b) {
        at(share(p), b);
        p = learned<kAlone>(p, b);
    }
    void bit(Chance& p, Chance& q, int b) {
        at(share(p, q), b);
        p = learned<kFirst>(p, b);
        q = learned<kOther>(q, b);
    }
    void even(uint32_t v, int bits) {
        while (bits--) {
            range_ >>= 1;
            if (v >> bits & 1) low_ += range_;
            settle();
        }
    }
    void tree(Chance* p, int bits, uint32_t v) {
        for (uint32_t node = 1; bits--;) {
            const int b = v >> bits & 1;
            bit(p[node], b);
            node = node << 1 | b;
        }
    }
    void backwards(Chance* p, int bits, uint32_t v) {
        for (uint32_t node = 1; bits--; v >>= 1) {
            bit(p[node], v & 1);
            node = node << 1 | (v & 1);
        }
    }
    Bytes done() {
        for (int i = 0; i < 5; ++i) shift();
        return out_;
    }

   private:
    void at(uint32_t share, int b) {
        const uint32_t zero = part(range_, share);
        if (b) low_ += zero, range_ -= zero;
        else range_ = zero;
        settle();
    }
    void settle() {
        while (range_ < 1u << 24) range_ <<= 8, shift();
    }
    void shift() {
        if ((uint32_t)low_ < 0xFF000000u || low_ >> 32) {
            const uint8_t carry = (uint8_t)(low_ >> 32);
            do out_.push_back((uint8_t)(held_ + carry)), held_ = 0xFF;
            while (--waiting_);
            held_ = (uint8_t)(low_ >> 24);
        }
        ++waiting_;
        low_ = (low_ & 0x00FFFFFF) << 8;
    }
    uint64_t low_ = 0, waiting_ = 1;
    uint32_t range_ = 0xFFFFFFFFu;
    uint8_t held_ = 0;
    Bytes out_;
};

Price treePrice(const Chance* p, int bits, uint32_t v) {
    Price sum = 0;
    for (uint32_t node = 1; bits--;) {
        const int b = v >> bits & 1;
        sum += price(p[node], b);
        node = node << 1 | b;
    }
    return sum;
}
Price backwardsPrice(const Chance* p, int bits, uint32_t v) {
    Price sum = 0;
    for (uint32_t node = 1; bits--; v >>= 1) {
        sum += price(p[node], v & 1);
        node = node << 1 | (v & 1);
    }
    return sum;
}

struct Distance {   // how it is written: a slot, then the bits below its first two
    int slot, bits = 0;
    uint32_t top = 0;
    explicit Distance(uint32_t d) : slot((int)d) {
        if (d < 4) return;
        const int high = 31 - __builtin_clz(d);
        slot = high * 2 + (d >> (high - 1) & 1);
        bits = high - 1;
        top = (2 | (slot & 1)) << bits;
    }
};

enum class What : uint8_t { Literal, Match, One, Rep };   // One: a single byte at the last distance
struct Step {
    What what;
    uint8_t which;
    uint16_t n;
    uint32_t d;
};
struct Found {
    uint32_t n, d;
};

int after(int state, What w) {
    const bool plain = state < kFirstLiteral;
    switch (w) {
        case What::Literal: return afterLiteral(state);
        case What::Match: return plain ? 7 : 10;
        case What::One: return plain ? 9 : 11;
        default: return plain ? 8 : 11;
    }
}
void toFront(uint32_t* back, int which) { std::rotate(back, back + which, back + which + 1); }

struct Learned {
    Model m;
    Second second;
};

class Squeezer {
   public:
    Squeezer(const Bytes& raw, uint32_t code) : raw_(raw), size_((uint32_t)raw.size()), plan_(kAhead + kLongest + 1) {
        for (Place at(raw.data(), code); at.pos() < size_; at.pass(1))
            kind_.push_back((uint8_t)at.kind()), rows_.push_back(at.rows()), nearly_.push_back((uint8_t)at.nearly());
        look();
    }

    Bytes run() {
        clear(now_);
        out_ = Writer();
        pos_ = state_ = 0;
        std::fill(back_, back_ + 4, 0);
        std::vector<Learned> before;
        before.swap(shown_);
        while (pos_ < size_) {
            if (pos_ / kShown >= shown_.size()) shown_.push_back(now_);
            expect(before);
            const uint32_t to = pos_ + kGo;
            for (const Step& s : cheapest())
                if (pos_ < to) write(s);
        }
        return out_.done();
    }

   private:
    struct Node {   // a way to a place: over which one before it, by which step
        Price price = kNever;
        uint16_t from;
        uint8_t way, state;
        Step step;
        uint32_t back[4];
    };
    using Ways = std::array<Node, kWays>;   // the cheapest first

    // What the prices go by.
    void expect(const std::vector<Learned>& before) {
        const Learned& soon =
            before.empty() ? now_ : before[std::min(before.size() - 1, (size_t)(pos_ + kSoon + kShown / 2) / kShown)];
        const Chance *a = (const Chance*)&now_, *b = (const Chance*)&soon;
        for (Chance *p = (Chance*)&priced_, *const end = (Chance*)(&priced_ + 1); p < end; ++p)
            *p = (Chance)((*a++ + *b++) / 2);
    }

    uint32_t alike(uint32_t a, uint32_t b) const {
        const uint32_t most = std::min(kLongest, size_ - b);
        uint32_t n = 0;
        while (n + 8 <= most && !memcmp(&raw_[a + n], &raw_[b + n], 8)) n += 8;
        while (n < most && raw_[a + n] == raw_[b + n]) ++n;
        return n;
    }

    // For every place, the longest copies and how far back each is: one is only noted when it is longer than all nearer
    // ones, or as long as the longest of them.
    void look() {
        found_.resize(size_);
        std::vector<int> last2(1 << 16, -1), last3(1 << 24, -1), before(size_, -1);
        for (uint32_t i = 0; i + 1 < size_; ++i) {
            uint32_t best = 1;
            int same = 0;
            const auto offer = [&](int j) {
                const uint32_t n = alike((uint32_t)j, i);
                if (n < 2 || n < best || (n == best && same == kAlike)) return;
                same = n > best ? 0 : same + 1;
                best = n;
                found_[i].push_back({n, i - (uint32_t)j - 1});
            };
            int& two = last2[raw_[i] | raw_[i + 1] << 8];
            if (two >= 0) offer(two);
            two = (int)i;
            if (i + 2 >= size_) continue;
            int& three = last3[raw_[i] | raw_[i + 1] << 8 | raw_[i + 2] << 16];
            int looks = 0;
            for (int j = three; j >= 0 && best < kLongest && looks < kLooks; j = before[j], ++looks)
                if (same < kAlike || (i + best < size_ && raw_[j + best] == raw_[i + best])) offer(j);
            before[i] = three;
            three = (int)i;
        }
    }

    void priceLengths(const Length& l, Price (*to)[kLongest + 1]) const {
        for (int k = 0; k < kKinds; ++k)
            for (uint32_t n = 2; n <= kLongest; ++n)
                to[k][n] = n < kShortNear ? price(l.far, 0) + treePrice(l.near[k], 3, n - 2)
                    : n < kShortMid ? price(l.far, 1) + price(l.farther, 0) + treePrice(l.mid[k], 3, n - kShortNear)
                                    : price(l.far, 1) + price(l.farther, 1) + treePrice(l.high, 8, n - kShortMid);
    }
    Price distancePrice(uint32_t n, uint32_t d) const {
        const int l = lenState(n);
        if (d < 128) return nearPrice_[l][d];
        const Distance to(d);
        return slotPrice_[l][to.slot] + (Price)(to.bits - 4) * 256 + alignedPrice_[d & 15];
    }
    void setPrices() {
        for (int l = 0; l < kLenStates; ++l) {
            for (int s = 0; s < 64; ++s) slotPrice_[l][s] = treePrice(priced_.m.slot[l], 6, (uint32_t)s);
            for (uint32_t d = 0; d < 128; ++d) {
                const Distance to(d);
                nearPrice_[l][d] = slotPrice_[l][to.slot] +
                    (to.bits ? backwardsPrice(priced_.m.dist + to.top - to.slot, to.bits, d - to.top) : 0);
            }
        }
        for (uint32_t i = 0; i < kAligned; ++i) alignedPrice_[i] = backwardsPrice(priced_.m.aligned, 4, i);
        priceLengths(priced_.m.matchLen, matchPrice_);
        priceLengths(priced_.m.repLen, repPrice_);
    }
    Price literalPrice(uint32_t p, int state, uint32_t back) const {
        const Chance *const plain = priced_.m.plain[rows_[p].one], *const other = priced_.second.plain[rows_[p].other];
        const Chance(*near)[256] = priced_.m.nearly[nearly_[p]];
        bool on = state >= kFirstLiteral;
        const uint32_t guess = on ? raw_[p - back - 1] : 0;
        Price sum = 0;
        uint32_t node = 1;
        for (int i = 7; i >= 0; --i) {
            const int b = raw_[p] >> i & 1, g = guess >> i & 1;
            sum += on ? price(near[g][node], b) : priceOf(share(plain[node], other[node]), b);
            on = on && b == g;
            node = node << 1 | b;
        }
        return sum;
    }

    std::vector<Step> cheapest() {
        setPrices();
        const Model& m = priced_.m;
        const uint32_t ahead = std::min(kAhead, size_ - pos_), most = std::min(kAhead + kLongest, size_ - pos_);
        std::fill(plan_.begin(), plan_.end(), Ways{});
        plan_[0][0] = {0, 0, 0, (uint8_t)state_, {}, {back_[0], back_[1], back_[2], back_[3]}};
        for (uint32_t i = 0; i < ahead; ++i) {
            const uint32_t p = pos_ + i;
            const int k = kind_[p];
            bool copied[2] = {false, false};
            for (int way = 0; way < kWays && plan_[i][way].price != kNever; ++way) {
                const Node x = plan_[i][way];
                const int s = x.state;
                const auto offer = [&](Price c, const Step& step, const uint32_t* back) {
                    Ways& to = plan_[i + step.n];
                    if (c >= to.back().price) return;
                    const uint8_t state = (uint8_t)after(s, step.what);
                    const auto alike = [&](const Node& n) { return n.state == state && n.back[0] == back[0]; };
                    int at = 0;
                    for (; to[at].price <= c; ++at)
                        if (alike(to[at])) return;
                    int last = at;   // the dearer one like it goes, or the dearest
                    while (last < kWays - 1 && to[last].price != kNever && !alike(to[last])) ++last;
                    std::move_backward(&to[at], &to[last], &to[last] + 1);
                    to[at] = {c, (uint16_t)i, (uint8_t)way, state, step, {back[0], back[1], back[2], back[3]}};
                };
                offer(x.price + price(m.match[s][k], 0) + literalPrice(p, s, x.back[0]), {What::Literal, 0, 1, 0},
                      x.back);
                const Price copy = x.price + price(m.match[s][k], 1), rep = copy + price(m.rep[s], 1),
                            match = copy + price(m.rep[s], 0);
                if (p > x.back[0] && raw_[p] == raw_[p - x.back[0] - 1])
                    offer(rep + price(m.rep0[s], 0) + price(m.rep0Long[s][k], 0), {What::One, 0, 1, x.back[0]}, x.back);
                for (int w = 0; w < 4; ++w) {
                    if (p <= x.back[w]) continue;
                    const Price c = rep +
                        (!w ? price(m.rep0[s], 0) + price(m.rep0Long[s][k], 1)
                            : price(m.rep0[s], 1) + price(m.rep1[s], w > 1) + (w > 1 ? price(m.rep2[s], w == 3) : 0));
                    uint32_t back[4] = {x.back[0], x.back[1], x.back[2], x.back[3]};
                    toFront(back, w);
                    for (uint32_t n = std::min(alike(p - x.back[w] - 1, p), most - i); n >= 2; --n)
                        offer(c + repPrice_[k][n], {What::Rep, (uint8_t)w, (uint16_t)n, back[0]}, back);
                }
                bool& done = copied[s < kFirstLiteral];   // a dearer way would end like this one
                if (done) continue;
                done = true;
                for (const Found& f : found_[p]) {
                    const uint32_t back[4] = {f.d, x.back[0], x.back[1], x.back[2]};
                    for (uint32_t n = 2; n <= std::min(f.n, most - i); ++n)
                        offer(match + matchPrice_[k][n] + distancePrice(n, f.d), {What::Match, 0, (uint16_t)n, f.d},
                              back);
                }
            }
        }
        uint32_t at = ahead;
        while (plan_[at][0].price == kNever) ++at;
        std::vector<Step> steps;
        for (int way = 0; at;) {
            const Node& n = plan_[at][way];
            steps.push_back(n.step);
            at = n.from;
            way = n.way;
        }
        std::reverse(steps.begin(), steps.end());
        return steps;
    }

    void writeLength(Length& l, int k, uint32_t n) {
        out_.bit(l.far, n >= kShortNear);
        if (n < kShortNear) return out_.tree(l.near[k], 3, n - 2);
        out_.bit(l.farther, n >= kShortMid);
        if (n < kShortMid) return out_.tree(l.mid[k], 3, n - kShortNear);
        out_.tree(l.high, 8, n - kShortMid);
    }
    void writeLiteral() {
        Chance *const plain = now_.m.plain[rows_[pos_].one], *const other = now_.second.plain[rows_[pos_].other];
        const uint8_t v = raw_[pos_];
        Chance(*near)[256] = now_.m.nearly[nearly_[pos_]];
        bool on = state_ >= kFirstLiteral;
        const uint32_t guess = on ? raw_[pos_ - back_[0] - 1] : 0;
        uint32_t node = 1;
        for (int i = 7; i >= 0; --i) {
            const int b = v >> i & 1, g = guess >> i & 1;
            if (on) out_.bit(near[g][node], b);
            else out_.bit(plain[node], other[node], b);
            on = on && b == g;
            node = node << 1 | b;
        }
    }
    void write(const Step& s) {
        const int k = kind_[pos_];
        out_.bit(now_.m.match[state_][k], s.what != What::Literal);
        if (s.what == What::Literal) {
            writeLiteral();
        } else if (s.what == What::Match) {
            out_.bit(now_.m.rep[state_], 0);
            writeLength(now_.m.matchLen, k, s.n);
            const Distance to(s.d);
            out_.tree(now_.m.slot[lenState(s.n)], 6, (uint32_t)to.slot);
            if (to.slot >= kNearSlots) {
                out_.even((s.d - to.top) >> 4, to.bits - 4);
                out_.backwards(now_.m.aligned, 4, s.d & 15);
            } else if (to.bits) {
                out_.backwards(now_.m.dist + to.top - to.slot, to.bits, s.d - to.top);
            }
            toFront(back_, 3);
            back_[0] = s.d;
        } else {
            out_.bit(now_.m.rep[state_], 1);
            out_.bit(now_.m.rep0[state_], s.which > 0);
            if (!s.which) {
                out_.bit(now_.m.rep0Long[state_][k], s.what == What::Rep);
            } else {
                out_.bit(now_.m.rep1[state_], s.which > 1);
                if (s.which > 1) out_.bit(now_.m.rep2[state_], s.which == 3);
            }
            toFront(back_, s.which);
            if (s.what == What::Rep) writeLength(now_.m.repLen, k, s.n);
        }
        state_ = after(state_, s.what);
        pos_ += s.n;
    }

    const Bytes& raw_;
    const uint32_t size_;
    std::vector<uint8_t> kind_, nearly_;
    std::vector<Place::Rows> rows_;
    std::vector<std::vector<Found>> found_;
    std::vector<Ways> plan_;
    Learned now_, priced_;
    std::vector<Learned> shown_;
    Price slotPrice_[kLenStates][64], nearPrice_[kLenStates][128], alignedPrice_[kAligned],
        matchPrice_[kKinds][kLongest + 1], repPrice_[kKinds][kLongest + 1];
    Writer out_;
    uint32_t pos_ = 0, back_[4] = {0, 0, 0, 0};
    int state_ = 0;
};

}   // namespace

int main(int argc, char** argv) {
    if (argc != 2) return fprintf(stderr, "squeeze CODE_BYTES < RAW > PACKED\n"), 2;
    const uint32_t code = (uint32_t)atoi(argv[1]) & ~1u;
    Bytes raw;
    for (int c; (c = getchar()) != EOF;) raw.push_back((uint8_t)c);
    if (code > raw.size()) return fprintf(stderr, "squeeze: more code than there is\n"), 2;
    kPrice[0] = 20 * 256;
    for (int i = 1; i <= 4096; ++i) kPrice[i] = (Price)std::lround(-std::log2(i / 4096.0) * 256);

    Bytes turned = raw;
    turnCode(turned.data(), code, 1);
    static Squeezer squeezer(turned, code);
    squeezer.run();
    const Bytes packed = squeezer.run();

    static Model model;
    static Second second;
    Bytes back(raw.size());
    Reader(model, second, packed.data()).read(back.data(), (uint32_t)back.size(), code);
    turnCode(back.data(), code, -1);
    if (back != raw) return fprintf(stderr, "squeeze: what was packed does not unpack to the same\n"), 1;
    const uint32_t sum = checksum(raw.data(), (uint32_t)raw.size());
    return fwrite(&sum, sizeof sum, 1, stdout) == 1 && fwrite(packed.data(), 1, packed.size(), stdout) == packed.size()
        ? 0
        : 1;
}
