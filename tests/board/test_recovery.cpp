// board/Recovery.h frees a bus from a chip abandoned at any clock of a transfer, and restarts a dead audio transfer.
// codec/Settle.h times the codec.
#include <cstdio>

#include "board/Recovery.h"
#include "codec/Settle.h"

static int failures = 0;
#define CHECK(c) \
    do { \
        if (!(c)) { \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            ++failures; \
        } \
    } while (0)

// One chip on a two-wire bus. Open drain: a line is low if anyone pulls it.
struct Bus {
    bool mScl = true, mSda = true;   // true = released
    bool sclShort = false, sdaShort = false;
    bool drives = false;   // the chip pulls SDA low
    enum { Idle, Receive, Send } state = Idle;
    int bit = 0;   // of the byte under way; 8 = the acknowledge
    unsigned char data = 0;   // what the chip sends, every byte
    int clocks = 0, stops = 0;
    bool scl() const { return mScl && !sclShort; }
    bool sdaLine() const { return mSda && !drives && !sdaShort; }

    void setScl(bool high) {
        const bool was = scl();
        mScl = high;
        const bool now = scl();
        if (was && !now) fall();
        // no acknowledge: it stops sending
        if (!was && now) {
            ++clocks;
            if (state == Send && bit == 8 && sdaLine()) state = Idle;
        }
    }
    void setSda(bool high) {
        const bool was = sdaLine();
        mSda = high;
        const bool now = sdaLine();
        if (scl() && !was && now) {
            state = Idle;
            drives = false;
            ++stops;
        }   // STOP
    }
    void fall() {
        if (state == Idle) {
            drives = false;
            return;
        }
        bit = (bit + 1) % 9;
        drives = state == Send ? bit < 8 && !((data >> (7 - bit)) & 1) : bit == 8;
    }
    void abandon(bool sending, int atBit, unsigned char value, bool sclHigh) {   // the master vanished here
        state = sending ? Send : Receive;
        data = value;
        bit = atBit;
        drives = sending ? bit < 8 && !((data >> (7 - bit)) & 1) : bit == 8;
        mScl = sclHigh;
    }
};

struct Pins {
    Bus& b;
    void scl(bool h) { b.setScl(h); }
    void sda(bool h) { b.setSda(h); }
    bool sclHigh() const { return b.scl(); }
    bool sdaHigh() const { return b.sdaLine(); }
    void wait() {}
};

static void everyAbandonedTransfer() {
    int cases = 0, held = 0, most = 0;
    for (int sending = 0; sending < 2; ++sending)
        for (int bit = 0; bit < 9; ++bit)
            for (int value = 0; value < 256; ++value)
                for (int high = 0; high < 2; ++high) {
                    if (!sending && value) continue;
                    Bus b;
                    b.abandon(sending, bit, (unsigned char)value, high);
                    held += !b.sdaLine();
                    Pins p{b};
                    CHECK(board::freeBus(p));
                    CHECK(b.scl() && b.sdaLine() && !b.drives);
                    CHECK(b.state == Bus::Idle && b.stops >= 1);
                    if (b.clocks > most) most = b.clocks;
                    ++cases;
                }
    CHECK(held > 1000);
    CHECK(most <= 11);   // the release at the start, nine, and the STOP's
    std::printf("free: %d abandoned transfers, %d holding SDA, at most %d clocks\n", cases, held, most);
}

static void whatCannotBeFreed() {
    {
        Bus b;
        b.sclShort = true;
        Pins p{b};
        CHECK(!board::freeBus(p));
        CHECK(b.mScl && b.mSda);
    }
    {
        Bus b;
        b.sdaShort = true;
        Pins p{b};
        CHECK(!board::freeBus(p));
        CHECK(b.mScl && b.mSda);
    }
    {
        Bus b;
        Pins p{b};
        CHECK(board::freeBus(p));
    }
}

static void audioWatch() {
    using W = board::AudioWatch;
    {   // healthy, through a 600 ms card read
        W w;
        uint32_t blocks = 5000, n = 0;
        for (uint32_t ms = 4000; ms < 60000; ms += ms == 20000 ? 600 : 5) {
            blocks += 7;
            n += w.restartDue(ms, blocks, 0, true);
        }
        CHECK(n == 0);
    }
    {   // the input side stopped: restarted after kDeadMs, then every kRetryMs
        W w;
        uint32_t first = 0, n = 0;
        for (uint32_t ms = 1000; ms < 2000; ++ms)
            if (w.restartDue(ms, 77, 0, true)) {
                if (!n) first = ms;
                ++n;
            }
        CHECK(first == 1000 + W::kDeadMs);
        CHECK(n == 10);
    }
    {   // the codec did not answer at power-on
        W w;
        CHECK(w.restartDue(3000, 0, 0, false));
    }
    {   // the output side stopped: blocks go on, nothing is heard
        W w;
        CHECK(!w.restartDue(1000, 1, 0, true));
        CHECK(w.restartDue(1001, 2, 0, false));
        CHECK(!w.restartDue(1002, 3, 0, true));
    }
    {
        W w;
        uint32_t n = 0;
        for (uint32_t ms = 1000; ms < 9000; ++ms) n += w.restartDue(ms, ms, ms >= 2000 ? 1 : 0, true);
        CHECK(n == 1);
    }
    {   // steady slips for ten minutes: the restarts thin out
        W w;
        uint32_t n = 0;
        for (uint32_t ms = 1000; ms < 601000; ++ms) n += w.restartDue(ms, ms, ms, true);
        CHECK(n >= 8 && n <= 16);
        std::printf("watch: %u restarts in ten minutes of steady slips\n", n);
    }
    {   // the clocks may wrap
        W w;
        uint32_t ms = 0xFFFFFF00u;
        CHECK(!w.restartDue(ms, 1, 0, true));
        CHECK(w.restartDue(ms + 1, 2, 1, true));
        CHECK(!w.restartDue(ms + 50, 3, 1, false));
        CHECK(w.restartDue(ms + 300, 3, 1, false));
    }
}

// The clock is about to wrap.
static void codecSettles() {
    using codec::Due;
    using codec::Settle;
    Settle s;
    uint32_t ms = 0xFFFFFFF0u;
    const auto next = [&](Due want) {   // ms until something is due
        for (uint32_t t = 0; t < 5000; ++t, ++ms)
            if (const Due d = s.due(ms); d != Due::Nothing) {
                CHECK(d == want);
                return t;
            }
        return 5000u;
    };
    CHECK(next(Due::Nothing) == 5000);
    s.poweredOn(ms);
    CHECK(next(Due::Outputs) == Settle::kVagMs);
    CHECK(next(Due::Nothing) == 5000);
    s.stillMuted(ms);
    CHECK(next(Due::Outputs) == Settle::kRetryMs);

    // Left before it settled: the next time is still the long first one.
    s.lineInOn(ms);
    ms += Settle::kLineFirstMs / 2;
    CHECK(s.due(ms) == Due::Nothing && s.lineInSettles());
    s.lineInOff();
    CHECK(!s.lineInSettles() && next(Due::Nothing) == 5000);
    s.lineInOn(ms);
    CHECK(next(Due::LineInDigital) == Settle::kLineFirstMs);
    CHECK(next(Due::LineInOpen) == Settle::kDigitalMs);
    CHECK(!s.lineInSettles());
    s.lineInOn(ms);
    CHECK(next(Due::LineInDigital) == Settle::kLineMs);
    s.lineInOff();   // between its two steps
    CHECK(next(Due::Nothing) == 5000);

    // The pass took its time before the wait began: nothing is due yet.
    s.poweredOn(ms + 1);
    s.lineInOn(ms + 1);
    CHECK(s.due(ms) == Due::Nothing && s.due(ms) == Due::Nothing);
    ++ms;
    CHECK(next(Due::LineInDigital) == Settle::kLineMs);
    CHECK(next(Due::LineInOpen) == Settle::kDigitalMs);
    CHECK(next(Due::Outputs) == Settle::kVagMs - Settle::kLineMs - Settle::kDigitalMs);
}

int main() {
    everyAbandonedTransfer();
    whatCannotBeFreed();
    audioWatch();
    codecSettles();
    if (failures) std::printf("%d FAILED\n", failures);
    else std::printf("recovery: ok\n");
    return failures != 0;
}
