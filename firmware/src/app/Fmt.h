#ifndef __APP_FMT_H
#define __APP_FMT_H

#include <stdint.h>
#include <string.h>

// The glyphs the screen text uses, as UTF-8 bytes. They are macros, not constants, so that they join adjacent string literals at
// compile time ("LOADING" GLYPH_ELLIPSIS): the toast table (app/Toasts.h) is static strings.
#define GLYPH_DOT " \xC2\xB7 "         // " · ", the separator between the parts of a message
#define GLYPH_MIDDOT "\xC2\xB7"        // "·" on its own
#define GLYPH_RING "\xE2\x97\x8B"      // "○", the CLEAR key as it is printed: the small ring
// The keys' other printed symbols (private codepoints, drawn by tools/gen_fonts.py). A screen that names a key shows its symbol: no key says OK or SHIFT.
#define GLYPH_OK "\xEE\x80\x80"        // three vertical bars
#define GLYPH_SHIFT "\xEE\x80\x88"     // nine dots
#define GLYPH_KNOB "\xEE\x80\x89"      // the ring with a line
#define GLYPH_RIGHT "\xE2\x96\xB7"     // the hollow right arrow
#define GLYPH_LEFT "\xE2\x97\x81"      // the hollow left arrow
#define GLYPH_SINE "\xEE\x80\x81"      // the sine wave
#define GLYPH_FORK "\xEE\x80\x82"      // the tuning fork
#define GLYPH_KEEP "\xE2\x97\x8F"        // the filled dot on the key that keeps
#define GLYPH_STEP "\xEE\x80\x83"      // the ring between two dots, STEP's key
#define GLYPH_REC "\xEE\x80\x8A"       // the large ring
#define GLYPH_ENDASH "\xE2\x80\x93"    // "–", no value
#define GLYPH_ELLIPSIS "\xE2\x80\xA6"  // "…"
#define GLYPH_PLUSMINUS "\xC2\xB1"     // "±"
#define GLYPH_PLAY "\xE2\x96\xB6"      // "▶"
#define GLYPH_STOP "\xE2\x96\xA0"      // "■"
#define GLYPH_NEXT "\xE2\x96\xB8"      // "▸", the pattern queued next

// A fixed-capacity string for screen text. No heap, no printf (newlib-nano's printf has no floats unless linked in), and it never
// overflows: appends past the end are cut off.
namespace app {

// One copy of each in the firmware, however many files write text: without noipa GCC makes a private, trimmed clone in every file that
// calls add or num (ten of add on a 96-character Str alone), which the linker cannot merge.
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
    Str(const char* t) { s[0] = 0; add(t); }
    const char* c_str() const { return s; }
    int size() const { return n; }
    bool empty() const { return n == 0; }
    void clear() { n = 0; s[0] = 0; }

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
    Str& upper(const char* t) {   // `t` in capitals, as the panel writes names (a card's "Porch Light" is PORCH LIGHT)
        while (t && *t) ch(*t >= 'a' && *t <= 'z' ? (char)(*t++ - 32) : *t++);
        return *this;
    }
    // A signed integer in decimal.
    DBOY_STR_SHARED Str& num(long v) {
        char b[24];
        int k = 0;
        unsigned long u = v < 0 ? (unsigned long)(-(v + 1)) + 1u : (unsigned long)v;
        do { b[k++] = (char)('0' + u % 10u); u /= 10u; } while (u);
        if (v < 0) ch('-');
        while (k) ch(b[--k]);
        return *this;
    }
    // "+7", "0", "-3": the sign only when not zero, as the mockup's signed values.
    Str& sgn(long v) {
        if (v > 0) ch('+');
        return num(v);
    }
    // Zero-padded to `width` digits (non-negative values).
    Str& pad(long v, int width) {
        Str<24> t;
        t.num(v);
        for (int i = t.n; i < width; ++i) ch('0');
        return add(t.s);
    }
    // JavaScript's toFixed(d) for the values the screen shows (|v| < 1e9): rounds half away from zero.
    Str& fixed(double v, int d) {
        double m = 1.0;
        for (int i = 0; i < d; ++i) m *= 10.0;
        const bool neg = v < 0;
        // toFixed rounds the binary value, not its decimal spelling, so 1.005 gives "1.00" in both.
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

using Text = Str<96>;   // the longest toast is 67 characters

// JavaScript Math.round: half up (towards +infinity).
inline long jsRound(double v) {
    double f = (double)(long long)v;
    if (f > v) f -= 1.0;   // floor
    return (long)(v - f >= 0.5 ? f + 1.0 : f);
}

}  // namespace app

#endif
