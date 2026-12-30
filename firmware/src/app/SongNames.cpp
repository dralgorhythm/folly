#include "app/SongNames.h"

#include <cstring>

#include "app/CardSlots.h"

namespace app {
namespace {
// 64 each. Files do not hold places in these, so a word may change.
constexpr char kFirst[] =
    "PAPER\0VELVET\0COPPER\0BROKEN\0CROOKED\0SLOW\0LATE\0BORROWED\0PATIENT\0HOLLOW\0RUBBER\0TIN\0"
    "GLASS\0WOOLLEN\0SALTED\0TOASTED\0FOLDED\0PAINTED\0SLEEPY\0CARELESS\0DOUBLE\0SECOND\0LOOSE\0"
    "SPARE\0QUIET\0BRIGHT\0DUSTY\0LUCKY\0STUBBORN\0GENTLE\0PLASTIC\0BRASS\0CHALK\0LINEN\0MARBLE\0"
    "AMBER\0SILVER\0VIOLET\0YELLOW\0CRIMSON\0WINDUP\0SHY\0ODD\0HEAVY\0LITTLE\0LONG\0WARM\0COLD\0"
    "SOFT\0ROUND\0TILTED\0FADED\0SINGING\0HUMMING\0NERVOUS\0POLITE\0PATCHED\0LOST\0SPOTTED\0"
    "MIDDLE\0SUNDAY\0MIDNIGHT\0WOBBLY\0STATIC\0";
constexpr char kSecond[] =
    "TRAM\0PIANO\0LIFT\0KETTLE\0STAIRS\0WINDOW\0PARADE\0ENGINE\0LADDER\0TICKET\0POCKET\0BUTTON\0"
    "HOTEL\0CINEMA\0MAP\0BICYCLE\0UMBRELLA\0GARAGE\0CLOCK\0LETTER\0BRIDGE\0CARPET\0ELBOW\0SPOON\0"
    "WALTZ\0TUNNEL\0BALCONY\0PENCIL\0MOTOR\0BLANKET\0CORNER\0ORBIT\0KIOSK\0TEAPOT\0SUITCASE\0"
    "PUDDLE\0LAMP\0TOWER\0GARDEN\0STATION\0PICNIC\0HARBOUR\0MIRROR\0SOFA\0ROCKET\0CURTAIN\0"
    "SANDWICH\0FOUNTAIN\0ATTIC\0STAMP\0COMPASS\0BALLOON\0ARCADE\0CANDLE\0MITTEN\0RIBBON\0"
    "BATTERY\0DRAWER\0WHISTLE\0ALLEY\0MARKET\0TEACUP\0SATELLITE\0LAUNDRY\0";

constexpr int words(const char* list, int size) {
    int n = 0;
    for (int i = 0; i + 1 < size; ++i) n += !list[i];
    return n;
}
static_assert(words(kFirst, sizeof(kFirst)) == 64 && words(kSecond, sizeof(kSecond)) == 64, "nameAt counts on it");

const char* wordOf(const char* list, uint32_t i) {
    while (i--) list += strlen(list) + 1;
    return list;
}

// a whole word of both
bool shareWord(const char* a, const char* b) {
    for (const char* w = a; *w;) {
        const size_t n = strcspn(w, " ");
        for (const char* v = b; *v;) {
            const size_t m = strcspn(v, " ");
            if (n == m && n > 1 && !strncmp(w, v, n) && (*w < '0' || *w > '9')) return true;
            v += m + strspn(v + m, " ");
        }
        w += n + strspn(w + n, " ");
    }
    return false;
}
}   // namespace

bool nameAt(uint32_t at, Str<24>& out) {
    // odd, so every pair comes once; each next one moves both words
    const uint32_t i = at * 1597 % kNamesMade;
    const char *a = wordOf(kFirst, i % 64), *b = wordOf(kSecond, i / 64);
    if (strlen(a) + 1 + strlen(b) > 13) return false;
    out.clear();
    out.add(a).ch(' ').add(b);
    return true;
}

bool nameOfFirmware(const char* name) {
    if (!name[0] || !strcmp(name, "PROJECT")) return true;
    for (int row = kDemoRow; row < 0; ++row)
        if (!strcmp(factoryProjectName(row - kDemoRow), name)) return true;
    return false;
}

bool nameIsFree(CardSlots& card, const char* name) {
    if (nameOfFirmware(name)) return false;
    SlotInfo si;
    for (int i = 0; i < kCardSlots; ++i)
        if (card.info(i, si) && shareWord(si.name, name)) return false;
    return true;
}

uint32_t nextName(CardSlots& card, uint32_t at, int step, Str<24>& out) {
    for (int tries = 0; tries < kNamesMade; ++tries, at += (uint32_t)step)
        if (nameAt(at, out) && nameIsFree(card, out.c_str())) break;
    return at;
}

void nameSound(const char* song, const char* job, uint32_t skip, Str<24>& out) {
    size_t n = strcspn(song, " ");
    if (skip) n = strlen(song = wordOf(kFirst, skip * 29 % 64));
    const auto word = [&](const char* w, size_t len) {
        for (size_t i = 0; i < len; ++i) out.ch(i && w[i] >= 'A' && w[i] <= 'Z' ? (char)(w[i] + 32) : w[i]);
    };
    out.clear();
    word(song, n < 10 ? n : 10);
    out.ch(' ');
    word(job, strlen(job));
}

}   // namespace app
