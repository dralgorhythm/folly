#include "app/SampleLib.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <utility>

#include "app/Fmt.h"
#include "app/Roles.h"

namespace app {

static char upc(char c) { return c >= 'a' && c <= 'z' ? (char)(c - 32) : c; }
static bool sameWord(const char* a, size_t na, const char* b);

int SampleLib::addCategory(const char* name) {
    constexpr int kLen = sizeof(cats[0]) - 1, kHead = 6;
    const auto taken = [&](const char* n) {
        for (int i = 0; i < catCount; ++i)
            if (!strcmp(cats[i], n)) return true;
        return false;
    };
    if (catCount == 0) {
        strcpy(cats[0], "ALL");
        catCount = 1;
    }
    char cut[kLen + 1] = "";
    uint32_t whole = 2166136261u;
    int n = 0;
    for (; name[n]; ++n) {
        const char c = upc(name[n]);
        whole = (whole ^ (uint8_t)c) * 16777619u;
        if (n < kLen) cut[n] = c;
    }
    for (int i = 1; i < catCount; ++i)
        if (whole_[i] == whole) return i;
    if (strcmp(cut, "REC") != 0 && catCount >= kMaxSampleCats - 1) {   // the last place is the takes'
        int more = kMaxSampleCats - 2;
        if (!strcmp(cats[more], "REC")) --more;
        if (!inMore_++) {
            strcpy(cats[more], "MORE");
            inMore_ = 2;
        }
        return more;
    }
    if (n > kLen && taken(cut)) {   // DRUM M~909
        const char* end = name + n - (kLen - kHead - 1);
        while (*end == ' ') ++end;
        char* p = cut + kHead;
        for (*p++ = '~'; *end; ++end) *p++ = upc(*end);
        *p = 0;
    }
    for (int k = 2; k < 100 && taken(cut); ++k) {   // DRUM MAC~2
        char* p = cut;
        while (p - cut < kLen - 3 && name[p - cut]) {
            *p = upc(name[p - cut]);
            ++p;
        }
        *p++ = '~';
        if (k > 9) *p++ = (char)('0' + k / 10);
        *p++ = (char)('0' + k % 10);
        *p = 0;
    }
    whole_[catCount] = whole;
    strcpy(cats[catCount], cut);
    return catCount++;
}

void SampleLib::sortCategories(int from) {
    uint8_t now[kMaxSampleCats];
    for (int i = 0; i < kMaxSampleCats; ++i) now[i] = (uint8_t)i;
    int end = catCount;
    for (int i = from; inMore_ && i < end; ++i)
        if (!strcmp(cats[i], "MORE")) end = i;
    if (from < 1) from = 1;
    for (int i = from; i < end; ++i) {
        int least = i;
        for (int k = i + 1; k < end; ++k)
            if (strcmp(cats[k], cats[least]) < 0) least = k;
        if (least == i) continue;
        std::swap(cats[i], cats[least]);
        std::swap(whole_[i], whole_[least]);
        for (int k = 0; k < kMaxSampleCats; ++k)
            now[k] = now[k] == i ? (uint8_t)least : now[k] == least ? (uint8_t)i : now[k];
    }
    for (int i = 0; i < count; ++i) items[i].cat = now[items[i].cat];
    foundOf_ = -1;
}

static SampleLib* gLib = nullptr;
void setSampleLib(SampleLib* lib) { gLib = lib; }
const SampleLib* sampleLib() { return gLib; }
int listedSample(const char* key, bool missing) {
    if (!gLib) return -1;
    const int i = gLib->find(key);
    return i >= 0 || key[0] == '*' || (!missing && gLib->lacks(key)) ? i : gLib->addMissing(key);
}

void SampleLib::keyOf(int i, char* out, int size) const {
    if (size <= 0) return;
    out[0] = 0;
    if (i < 0 || i >= count) return;
    const SampleItem& it = items[i];
    if (packs && it.packed) {
        Str<kSamplePathMax> at;
        at.add(packs).ch('/');
        packedName(i, at);
        strncpy(out, at.c_str(), (size_t)size - 1);
        out[size - 1] = 0;
        return;
    }
    if (it.path) {
        strncpy(out, it.path, (size_t)size - 1);
        out[size - 1] = 0;
        return;
    }
    out[0] = '@';
    strncpy(out + 1, it.name, (size_t)size - 2);
    out[size - 1] = 0;
}

void SampleLib::keyWithin(int i, char* out, int size) const {
    keyOf(i, out, size);
    if (i < 0 || i >= count || !items[i].path) return;
    const size_t n = strlen(items[i].path), room = (size_t)size - 1;
    if (n <= room) return;
    out[0] = '*';
    strcpy(out + 1, items[i].path + n - (room - 1));
}

int SampleLib::find(const char* key) const {
    if (!key || !*key) return -1;
    if (key[0] == '*') {
        const size_t k = strlen(++key);
        for (int i = 0; i < count; ++i) {
            const char* p = items[i].path;
            const size_t n = p ? strlen(p) : 0;
            if (n > k && strcmp(p + n - k, key) == 0) return i;
        }
        return -1;
    }
    if (key[0] == '@') {
        for (int i = 0; i < count; ++i)
            if (!items[i].path && strcmp(items[i].name, key + 1) == 0) return i;
        return -1;
    }
    if (const int i = whole(key); i >= 0) return i;
    // FAT does not tell Rec/ from REC/
    const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; };
    for (int i = 0; i < count; ++i) {
        const char* a = items[i].path;
        if (!a) continue;
        const char* b = key;
        while (*a && lower(*a) == lower(*b)) {
            ++a;
            ++b;
        }
        if (!*a && !*b) return i;
    }
    return -1;
}

void SampleLib::nameOf(const char* file, char (&out)[kSampleNameLen]) {
    constexpr int kHead = 8, kTail = 8;   // together what a knob's cell shows
    const int all = (int)strlen(file), n = all < 4 ? all : all - 4;   // a damaged song's may have no .wav
    if (n < kSampleNameLen) {
        memcpy(out, file, (size_t)n);
        out[n] = 0;
        return;
    }
    memcpy(out, file, kHead);
    out[kHead] = '~';
    const char* end = file + n - kTail;
    int k = kTail;
    while (*end == ' ' && k > 1) {
        ++end;
        --k;
    }
    memcpy(out + kHead + 1, end, (size_t)k);
    out[kHead + 1 + k] = 0;
}

int SampleLib::takeName(const char* song, int but, int above, char (&out)[kSampleNameLen], int want) const {
    constexpr int kWord = 8;   // with four digits a file name of 18, which nameOf leaves whole
    int n = 0;
    for (; n < kWord && song[n] && song[n] != ' '; ++n) {
        const char c = song[n];
        const bool plain = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
        out[n] = plain ? c : '-';   // it is a file's name too
    }
    if (n) out[n++] = ' ';
    memcpy(out + n, "TAKE ", 5);
    n += 5;
    constexpr int kLast = 9999;
    const auto numberOf = [&](int i) {   // 0: not one of these
        const char* at = items[i].name;
        if (i == but || strncasecmp(at, out, (size_t)n)) return 0;
        const size_t digits = strspn(at + n, "0123456789");
        return digits && digits <= 4 && !at[(size_t)n + digits] ? atoi(at + n) : 0;
    };
    const auto taken = [&](int number) {
        for (int i = 0; i < count; ++i)
            if (numberOf(i) == number) return true;
        return false;
    };
    int number = want;
    if (!want || taken(want)) {
        number = above;
        for (int i = 0; i < count; ++i) number = numberOf(i) > number ? numberOf(i) : number;
        if (++number > kLast)
            for (number = above + 1; number <= kLast && taken(number);) ++number;
        if (number > kLast) return 0;
    }
    Str<12> digits;
    digits.num(number);
    strcpy(out + n, digits.c_str());
    return number;
}

int SampleLib::whole(const char* key) const {
    // one run sorted by path (Card::indexSamples)
    int lo = 0;
    while (lo < count && !items[lo].path) ++lo;
    const int run = sortedEnd > 0 ? sortedEnd : count;
    int hi = run - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        while (mid < hi && items[mid].moved) ++mid;
        if (items[mid].moved) {
            hi = (lo + hi) / 2 - 1;
            continue;
        }
        const int c = items[mid].path ? strcmp(items[mid].path, key) : -1;
        if (c == 0) return mid;
        if (c < 0) lo = mid + 1;
        else hi = mid - 1;
    }
    for (int i = 0; i < count; ++i)
        if ((i >= run || items[i].moved) && items[i].path && strcmp(items[i].path, key) == 0) return i;
    return -1;
}

const char* SampleLib::folderName(const char* folder) {
    const char* const slash = strrchr(folder, '/');
    if (!slash) return *folder ? folder : "NO FOLDER";
    return sameWord(slash + 1, strlen(slash + 1), "REC") ? "REC IN PACK" : slash + 1;   // REC is the takes'
}

void SampleLib::placed(SampleItem& it, char* p) {
    char* const slash = strrchr(p, '/');
    nameOf(slash ? slash + 1 : p, it.name);
    if (slash) *slash = 0;
    const char* const folder = folderName(slash ? p : "");
    it.cat = (uint8_t)addCategory(folder);
    it.role = roleOfFolder(folder);
    if (slash) *slash = '/';
    it.path = p;
}

int SampleLib::addMissing(const char* path) {
    const size_t n = strlen(path);
    char* const p =
        pathRoom && path[0] != '@' && n > 4 && count < kMaxSamples - kTakePlaces ? pathRoom((int)n + 1) : nullptr;
    if (!p) return -1;
    strcpy(p, path);
    SampleItem& it = items[count];
    memset(&it, 0, sizeof it);
    placed(it, p);
    it.gone = !elsewhere(path);
    it.untagged = 1;
    return count++;
}

bool SampleLib::elsewhere(const char* key) const {
    if (!onCard || strlen(key) >= kSamplePathMax || key[0] == '@' || key[0] == '*') return false;
    if (key[0] == '/') return onCard(key);
    if (!leftOut) return false;   // each question reads a whole folder
    char at[kSamplePathMax + 16];
    for (const char* root : {"Sample/", "FOLLY/SAMPLES/"}) {
        strcpy(at, root);
        strcat(at, key);
        if (onCard(at)) return true;
    }
    return false;
}

bool SampleLib::keyOfFile(const char* path, char (&key)[kSamplePathMax]) {
    size_t from = 0;
    for (const char* root : {"FOLLY/SAMPLES/", "Sample/"})
        if (sameWord(path, strlen(root), root)) from = strlen(root);
    if (strlen(path + from) + (from ? 1 : 2) > sizeof key) return false;
    key[0] = '/';
    strcpy(key + (from ? 0 : 1), path + from);
    return true;
}

bool SampleLib::keyAt(const char* path, char (&key)[kSamplePathMax]) const {
    if (!keyOfFile(path, key)) return false;
    // one of the same name in FOLLY/SAMPLES has the short key
    if (char twin[kSamplePathMax + 16]; sameWord(path, 7, "Sample/") && onCard && strlen(path) + 2 <= sizeof key) {
        strcpy(twin, "FOLLY/SAMPLES/");
        strcat(twin, key);
        if (onCard(twin)) {
            key[0] = '/';
            strcpy(key + 1, path);
        }
    }
    return true;
}

bool SampleLib::besideSong(const char* key, int& i) {
    if (!songAt || !onCard) return false;
    const char* const slash = strrchr(songAt, '/');
    const char* const file = slash ? slash + 1 : songAt;
    const size_t folder = (size_t)(file - songAt), all = strlen(file), stem = all < 4 ? 0 : all - 4;   // .DBP
    if (!stem || strncasecmp(key, file, stem) || key[stem] != '/') return false;
    const char* const own = key + stem + 1;
    char at[kSamplePathMax];
    if (strlen(own) <= 4 || strchr(own, '/') || folder + strlen(own) >= sizeof at) return false;
    memcpy(at, songAt, folder);
    strcpy(at + folder, own);
    if (!onCard(at)) return false;
    i = fileAt(at, true);
    return true;
}

void SampleLib::moved(const char* from, const char* to) {
    char key[kSamplePathMax];
    if (!keyAt(from, key)) return;
    const int i = find(key);
    if (!keyAt(to, key)) return;
    if (const int there = find(key); there >= 0) {   // a song had missed it there
        items[there].gone = items[there].bad = 0;
        if (there == i) return;
    }
    char* const p = i >= 0 && pathRoom ? pathRoom((int)strlen(key) + 1) : nullptr;
    if (p) {
        placed(items[i], strcpy(p, key));
        items[i].moved = 1;
        items[i].untagged = 0;
        foundOf_ = -1;
    } else if (i < 0 && sameWord(to, 7, "Sample/")) fileAt(to, true);
}

void SampleLib::hide(const char* path, bool on) {
    char key[kSamplePathMax];
    if (!keyAt(path, key)) return;
    if (const int i = find(key); i >= 0) items[i].gone = on;
    if (strlen(path) + 2 > sizeof key) return;
    key[0] = '/';   // the name it had beside one in FOLLY/SAMPLES
    strcpy(key + 1, path);
    if (const int i = find(key); i >= 0) items[i].gone = on;
}

int SampleLib::fileAt(const char* path, bool stay) {
    char key[kSamplePathMax];
    if (!keyAt(path, key)) return -1;
    if (const int i = find(key); i >= 0) return i;
    if (stay) {
        const int i = addMissing(key);
        if (i < 0) return i;
        SampleItem& it = items[i];
        it.gone = 0;
        // what was read to be heard goes along: the lane that takes the file plays it at once
        for (int k = 0; k < kShownSamples; ++k)
            if (const SampleItem& was = items[kMaxSamples + k]; was.data && !strcmp(shown_[k], key)) {
                it.length = was.length;
                it.rate = was.rate;
                it.partial = was.partial;
                __atomic_signal_fence(__ATOMIC_SEQ_CST);
                it.data = was.data;
            }
        return i;
    }
    const int k = (int)(++shows % kShownSamples);
    SampleItem& it = items[kMaxSamples + k];
    it.data = nullptr;
    __atomic_signal_fence(__ATOMIC_SEQ_CST);   // the audio interrupt asks for the data first
    memset(&it, 0, sizeof it);
    strcpy(shown_[k], key);
    const char* const slash = strrchr(shown_[k], '/');
    nameOf(slash ? slash + 1 : shown_[k], it.name);
    it.path = shown_[k];
    return kMaxSamples + k;
}

const SampleLib::Cat& SampleLib::cat(int c) const {
    if (foundOf_ != count) {
        for (Cat& k : found_) k = Cat();
        for (int i = 0; i < count; ++i) {
            Cat& k = found_[items[i].cat];
            if (!k.n++) k.first = (int16_t)i;
            k.last = (int16_t)i;
        }
        foundOf_ = count;
    }
    return found_[c];
}

int SampleLib::catSize(int c) const { return c == 0 ? count : cat(c).n; }

int SampleLib::catPlace(int i) const {
    const int c = items[i].cat;
    const Cat& k = cat(c);
    int n = 0;
    if (i - k.first <= k.last - i) {
        for (int j = k.first; j < i; ++j) n += items[j].cat == c;
        return n;
    }
    for (int j = i; j <= k.last; ++j) n += items[j].cat == c;
    return k.n - n;
}

int SampleLib::catFirst(int c) const { return c == 0 ? (count ? 0 : -1) : cat(c).first; }

int SampleLib::catNext(int i, int dir) const {
    const int c = items[i].cat;
    if (i == (dir > 0 ? cat(c).last : cat(c).first)) return -1;
    for (int k = i + dir; k >= 0 && k < count; k += dir)
        if (items[k].cat == c) return k;
    return -1;
}

int SampleLib::catStep(int c, int dir, bool all) const {
    for (int k = c + dir; k >= (all ? 0 : 1) && k < catCount; k += dir)
        if (k == 0 || catFirst(k) >= 0) return k;
    return c;
}

int SampleLib::catsInUse(int c, int& place) const {
    int n = 0;
    place = 0;
    for (int k = 1; k < catCount; ++k) {
        if (!cat(k).n) continue;
        if (k < c) ++place;
        ++n;
    }
    return n;
}

int SampleRows::at(int row) const {
    if (row < 0 || row >= n_) return -1;
    int lo = 0, hi = kWords - 1;   // the last word with no more than `row` before it
    while (lo < hi) {
        const int mid = (lo + hi + 1) / 2;
        if (before_[mid] <= row) lo = mid;
        else hi = mid - 1;
    }
    uint32_t w = bits_[lo];
    for (int k = row - before_[lo]; k > 0; --k) w &= w - 1;
    return lo * 32 + __builtin_ctz(w);
}

int SampleRows::rowOf(int i) const {
    if (i < 0 || i >= kMaxSamples || !(bits_[i / 32] >> (i & 31) & 1)) return -1;
    int n = before_[i / 32];
    for (uint32_t w = bits_[i / 32] & ((1u << (i & 31)) - 1); w; w &= w - 1) ++n;
    return n;
}

namespace {

struct Gen {
    SampleLib& lib;
    int16_t* storage;
    size_t cap, used = 0;
    uint32_t seed = 20251026u;

    double rnd() {   // -1..1
        seed = seed * 1664525u + 1013904223u;
        return (seed / 4294967296.0) * 2.0 - 1.0;
    }

    struct St {
        double p = 0, l = 0, y = 0;
    };
    // float: no double libm in the link; the wrap keeps the argument small
    static double sine(double cycles) { return sinf((float)(6.283185307179586 * (cycles - floor(cycles)))); }
    static double hp(St& st, double x, double a) {
        st.l = st.l * a + x * (1 - a);
        return x - st.l;
    }

    // `peak`: the loudest the formula gets. After a change testFactoryLevels (test_app.cpp) says the new one.
    template <class Fn>
    void add(const char* name, const char* cat, double len, float peak, Fn fn) {
        make(name, cat, len, peak, &fn,
             [](void* f, double t, St& st) -> double { return (*static_cast<Fn*>(f))(t, st); });
    }
    // one loop a sample costs 2 KB of flash
    void make(const char* name, const char* cat, double len, float peak, void* of, double (*at)(void*, double, St&)) {
        const auto fn = [&](double t, St& st) { return at(of, t, st); };
        const size_t n = (size_t)floor(len * kFactoryRate);
        if (used + n > cap || lib.count >= kMaxSamples) return;
        St st;
        const double scale = 32767.0 / ((double)peak * 1.05);
        int16_t* d = storage + used;
        for (size_t i = 0; i < n; ++i) d[i] = (int16_t)lrint((float)fn((double)i / kFactoryRate, st) * scale);
        SampleItem& it = lib.items[lib.count++];
        strncpy(it.name, name, kSampleNameLen - 1);
        it.name[kSampleNameLen - 1] = 0;
        it.cat = (uint8_t)lib.addCategory(cat);
        it.length = (uint32_t)n;
        it.rate = kFactoryRate;
        it.data = d;
        it.path = nullptr;
        it.bad = 0;
        it.role = SampleLib::roleOfFolder(cat);
        it.root = 0;
        it.level = 0;
        it.partial = it.gone = 0;
        it.chord = 0;
        used += n;
    }
};

}   // namespace

void buildFactorySamples(SampleLib& lib, int16_t* storage, size_t capacity) {
    Gen g{lib, storage, capacity};
    static const char* const kCats[] = {"KICK", "SNARE", "HAT", "PERC", "BASS", "FX"};
    for (const char* c : kCats) lib.addCategory(c);
    const double SR = kFactoryRate;
    using St = Gen::St;
    g.add("Kick 808", "KICK", 0.7, 1.10539234f, [&](double t, St& s) {
        s.p += (45 + 120 * expf(-t * 28)) / SR;
        return Gen::sine(s.p) * expf(-t * 4.5) + g.rnd() * expf(-t * 500) * 0.25;
    });
    // tanh(1.6 x): the library's is 0.9 KB
    g.add("Kick Punch", "KICK", 0.35, 0.912103415f, [&](double t, St& s) {
        s.p += (60 + 200 * expf(-t * 45)) / SR;
        return (1.0f - 2.0f / (expf(3.2 * Gen::sine(s.p)) + 1.0f)) * expf(-t * 11);
    });
    g.add("Snare Crack", "SNARE", 0.4, 1.42671251f, [&](double t, St& s) {
        s.p += (185 + 60 * expf(-t * 40)) / SR;
        return Gen::sine(s.p) * expf(-t * 22) * 0.7 + Gen::hp(s, g.rnd(), 0.6) * expf(-t * 16);
    });
    g.add("Clap Wide", "SNARE", 0.4, 0.862300217f, [&](double t, St& s) {
        double e = 0;
        constexpr int kSlaps = 3;
        for (int k = 0; k < kSlaps; ++k) {
            const double u = t - k * 0.011;
            if (u > 0) e += expf(-u * 160);
        }
        const double tail = t - 0.033 > 0 ? t - 0.033 : 0;
        return Gen::hp(s, g.rnd(), 0.55) * (e * 0.6 + expf(-tail * 22) * (t > 0.033 ? 1 : 0));
    });
    g.add("Rim Shot", "PERC", 0.12, 0.9545753f,
          [&](double t, St&) { return Gen::sine(1750 * t) * expf(-t * 180) * 0.6 + g.rnd() * expf(-t * 300) * 0.5; });
    g.add("Hat Closed", "HAT", 0.1, 0.917208254f,
          [&](double t, St& s) { return Gen::hp(s, g.rnd(), 0.9) * expf(-t * 70); });
    g.add("Hat Open", "HAT", 0.4, 1.0900954f,
          [&](double t, St& s) { return Gen::hp(s, g.rnd(), 0.9) * expf(-t * 10); });
    g.add("Crash", "HAT", 1.4, 1.09956169f, [&](double t, St& s) { return Gen::hp(s, g.rnd(), 0.85) * expf(-t * 3); });
    g.add("Conga", "PERC", 0.3, 0.991776109f, [&](double t, St& s) {
        s.p += (330 + 80 * expf(-t * 40)) / SR;
        return Gen::sine(s.p) * expf(-t * 14);
    });
    g.add("Tom Low", "PERC", 0.5, 0.990834057f, [&](double t, St& s) {
        s.p += (118 + 70 * expf(-t * 30)) / SR;
        return Gen::sine(s.p) * expf(-t * 7);
    });
    g.add("Bass Stab", "BASS", 0.7, 0.967715323f, [&](double t, St& s) {
        const double ph = fmod(55 * t, 1.0), x = 2 * ph - 1;
        s.y += (x - s.y) * (0.02 + 0.3 * expf(-t * 9));
        return s.y * expf(-t * 3.5);
    });
    g.add("FX Sweep", "FX", 1.1, 0.666440666f, [&](double t, St& s) {
        s.y += (g.rnd() - s.y) * (0.01 + 0.4 * t);
        const double w = sinf(3.141592653589793 * (t / 1.1 < 1 ? t / 1.1 : 1));
        return s.y * w * w;
    });
}

static bool sameWord(const char* a, size_t na, const char* b) {
    size_t i = 0;
    for (; i < na && b[i]; ++i)
        if (upc(a[i]) != upc(b[i])) return false;
    return i == na && !b[i];
}

static uint8_t roleOfWord(const char* w, size_t n) {
    for (int i = 1; i < kRoleCount; ++i)
        if (isSoundRole((uint8_t)i) && sameWord(w, n, kRoles[i].name)) return (uint8_t)i;
    // as sample_prep.py files them
    static const struct {
        const char* word;
        Role role;
    } kAlias[] = {{"HIHAT", Role::Hat}, {"HH", Role::Hat},      {"CLAP", Role::Snare},
                  {"RIM", Role::Snare}, {"CYMBAL", Role::Ride}, {"CRASH", Role::Ride},
                  {"SUB", Role::Bass},  {"KEYS", Role::Chord},  {"STAB", Role::Chord}};
    for (const auto& a : kAlias)
        if (sameWord(w, n, a.word)) return (uint8_t)a.role;
    return 0;
}

uint8_t SampleLib::roleOfFolder(const char* folder) {
    size_t end = strlen(folder);
    while (end > 0 && folder[end - 1] == ' ') --end;
    size_t at = end;
    while (at > 0 && folder[at - 1] != ' ' && folder[at - 1] != '_' && folder[at - 1] != '-') --at;
    const char* w = folder + at;
    const size_t n = end - at;
    if (const uint8_t r = roleOfWord(w, n)) return r;
    return n > 1 && upc(w[n - 1]) == 'S' ? roleOfWord(w, n - 1) : 0;   // KICKS, Hats
}

// name, role, root, (rms, bpm, seconds: not read), level, WHOLE
constexpr int kTagFields = 8, kTagRoot = 2, kTagLevel = 6, kTagWhole = 7;

// "-3.5" as half dBs
static int8_t halfDbs(const char* s, size_t n) {
    size_t i = 0;
    const bool neg = n && s[0] == '-';
    if (n && (s[0] == '-' || s[0] == '+')) ++i;
    int v = 0;
    for (; i < n && v < 100 && s[i] >= '0' && s[i] <= '9'; ++i) v = v * 10 + (s[i] - '0');
    v = v * 2 + (i + 1 < n && s[i] == '.' && s[i + 1] >= '5');
    v = v > 48 ? 48 : v;   // 24 dB
    return (int8_t)(neg ? -v : v);
}

int SampleLib::applyTags(int first, int end, const char* text, size_t n, size_t* used) {
    int tagged = 0;
    size_t at = 0;
    while (at < n) {
        size_t eol = at;
        while (eol < n && text[eol] != '\n') ++eol;
        if (eol == n && used) break;   // a part line: the caller reads on
        const char* f[kTagFields] = {text + at};
        size_t len[kTagFields] = {};
        int k = 0;
        for (size_t i = at; i <= eol && k < kTagFields; ++i) {
            if (i == eol || text[i] == '\t' || text[i] == '\r') {
                len[k] = (size_t)(text + i - f[k]);
                if (i == eol || text[i] == '\r') {
                    ++k;
                    break;
                }
                if (++k < kTagFields) f[k] = text + i + 1;
            }
        }
        at = eol + 1;
        if (k < 2 || len[0] == 0 || f[0][0] == '#') continue;
        int hit = -1;
        for (int i = first; i < end && hit < 0; ++i) {
            const char* p = items[i].path;
            if (!p) continue;
            const char* slash = strrchr(p, '/');
            if (sameWord(f[0], len[0], slash ? slash + 1 : p)) hit = i;
        }
        if (hit < 0) continue;
        items[hit].role = roleOfWord(f[1], len[1]);
        int root = 0;
        for (size_t i = 0; i < len[kTagRoot] && root < 128 && f[kTagRoot][i] >= '0' && f[kTagRoot][i] <= '9'; ++i)
            root = root * 10 + (f[kTagRoot][i] - '0');
        items[hit].root = (uint8_t)(root > 0 && root < 128 ? root : 0);
        items[hit].level = halfDbs(f[kTagLevel], len[kTagLevel]);
        items[hit].chord = k > kTagWhole && sameWord(f[kTagWhole], len[kTagWhole], "WHOLE");
        ++tagged;
    }
    if (used) *used = at < n ? at : n;
    return tagged;
}

}   // namespace app
