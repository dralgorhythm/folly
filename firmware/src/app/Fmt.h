#ifndef __APP_FMT_H
#define __APP_FMT_H

#include <stdint.h>
#include <string.h>

// The screen's glyphs, as UTF-8 bytes: macros, so they join string literals.
#define GLYPH_DOT " \xC2\xB7 "
#define GLYPH_MIDDOT "\xC2\xB7"
#define GLYPH_RING "\xE2\x97\x8B"   // the CLEAR key
// The keys' other printed symbols (private codepoints, tools/gen_fonts.py). A screen names a key by its symbol, never
// OK or SHIFT.
#define GLYPH_OK "\xEE\x80\x80"   // three vertical bars
#define GLYPH_SHIFT "\xEE\x80\x88"   // nine dots
#define GLYPH_KNOB "\xEE\x80\x89"   // the ring with a line
#define GLYPH_RIGHT "\xE2\x96\xB7"
#define GLYPH_LEFT "\xE2\x97\x81"
#define GLYPH_SINE "\xEE\x80\x81"
#define GLYPH_FORK "\xEE\x80\x82"   // the tuning fork
#define GLYPH_KEEP "\xE2\x97\x8F"   // the key that keeps
#define GLYPH_STEP "\xEE\x80\x83"   // the ring between two dots
#define GLYPH_REC "\xEE\x80\x8A"   // the large ring
#define GLYPH_ENDASH "\xE2\x80\x93"   // no value
#define GLYPH_ELLIPSIS "\xE2\x80\xA6"
#define GLYPH_PLUSMINUS "\xC2\xB1"
#define GLYPH_PLAY "\xE2\x96\xB6"
#define GLYPH_STOP "\xE2\x96\xA0"
#define GLYPH_NEXT "\xE2\x96\xB8"   // queued next

// Screen text of fixed capacity: no heap, no printf (newlib-nano's has no floats). What passes the end is cut off.
namespace app {

// noipa: else GCC clones a trimmed add and num into every file that calls them, and the linker cannot merge those.
#if defined(__GNUC__) && !defined(__clang__)
#define DBOY_STR_SHARED __attribute__((noipa))
#else
#define DBOY_STR_SHARED
#endif
template <int N>
struct Str {
    char s[N];
    int n = 0;

    Str() { s[0] = 0; }
    Str(const char* t) {
        s[0] = 0;
        add(t);
    }
    const char* c_str() const { return s; }
    int size() const { return n; }
    bool empty() const { return n == 0; }
    void clear() {
        n = 0;
        s[0] = 0;
    }

    DBOY_STR_SHARED Str& add(const char* t) {
        while (t && *t && n < N - 1) s[n++] = *t++;
        s[n] = 0;
        return *this;
    }
    Str& ch(char c) {
        if (n < N - 1) s[n++] = c;
        s[n] = 0;
        return *this;
    }
    Str& upper(const char* t) {
        while (t && *t) ch(*t >= 'a' && *t <= 'z' ? (char)(*t++ - 32) : *t++);
        return *this;
    }
    DBOY_STR_SHARED Str& num(long v) {
        char b[24];
        int k = 0;
        unsigned long u = v < 0 ? (unsigned long)(-(v + 1)) + 1u : (unsigned long)v;
        do {
            b[k++] = (char)('0' + u % 10u);
            u /= 10u;
        } while (u);
        if (v < 0) ch('-');
        while (k) ch(b[--k]);
        return *this;
    }
    Str& sgn(long v) {
        if (v > 0) ch('+');
        return num(v);
    }
    Str& pad(long v, int width) {
        Str<24> t;
        t.num(v);
        for (int i = t.n; i < width; ++i) ch('0');
        return add(t.s);
    }
    // As JavaScript's toFixed: half away from zero, |v| < 1e9.
    Str& fixed(double v, int d) {
        double m = 1.0;
        for (int i = 0; i < d; ++i) m *= 10.0;
        const bool neg = v < 0;
        // rounds the binary value: 1.005 gives "1.00"
        const long long r = (long long)((neg ? -v : v) * m + 0.5);
        const long long ip = r / (long long)m, fp = r % (long long)m;
        if (neg && r != 0) ch('-');
        num((long)ip);
        if (d > 0) {
            ch('.');
            pad((long)fp, d);
        }
        return *this;
    }
    bool operator==(const char* t) const { return strcmp(s, t) == 0; }
};

using Text = Str<96>;   // the longest toast is 67

// As JavaScript's Math.round: half up.
inline long jsRound(double v) {
    double f = (double)(long long)v;
    if (f > v) f -= 1.0;
    return (long)(v - f >= 0.5 ? f + 1.0 : f);
}

}   // namespace app

#endif
