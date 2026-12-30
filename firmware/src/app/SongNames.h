#ifndef __APP_SONGNAMES_H
#define __APP_SONGNAMES_H

#include <cstdint>
#include <cstring>

#include "app/Fmt.h"

// Names made of two words, PAPER TRAM, for songs that have none of their own. All of them stand in one fixed order, in
// which neighbours share no word; a song starts where its mark (app/ProjectMark.h) says. Main loop only.
namespace app {

class CardSlots;

constexpr int kNamesMade = 64 * 64;
// at most 13 letters, so a number still fits. False: this pair is longer
bool nameAt(uint32_t at, Str<24>& out);
// a name the firmware gives a song: DEMO, NEW SONG, a Starter's
bool nameOfFirmware(const char* name);
// not on the card, no word of it in a song there, and not the firmware's
bool nameIsFree(CardSlots& card, const char* name);
// the next one that is free, from `at` on (`step` 1) or back (-1); returns its place
uint32_t nextName(CardSlots& card, uint32_t at, int step, Str<24>& out);
// a song's name as a file or folder has it
template <int N>
void addFileName(const char* song, Str<N>& out) {
    const int at = out.size();
    for (const char* p = song; *p; ++p) {
        const char c = *p;
        const bool ok = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == ' ' ||
            c == '-' || c == '_';
        out.ch(ok ? c : '_');
    }
    while (out.n > at && out.s[out.n - 1] == ' ') out.s[--out.n] = 0;   // FAT allows no name that ends in a space
    if (out.size() == at) out.add("PROJECT");
}
// What a sound made in a song is called: the song's first word and its job, "Paper Clap", as the firmware's sounds are
// written. `skip`: that many places on, another word than the song's
void nameSound(const char* song, const char* job, uint32_t skip, Str<24>& out);

// NAME's knob: another name each step on, back over the same ones, and between the two ways the name it began with.
class NameTurn {
   public:
    // spaces at its end don't count: a page may fill the name up with them
    bool made(const char* name) const {
        const size_t n = strlen(last_);
        return at_ && !strncmp(name, last_, n) && name[n + strspn(name + n, " ")] == 0;
    }
    // `next(at, step, out)` finds a name from place `at` on and returns its place; `from` is where places start
    template <class Next>
    void turn(char* name, size_t size, uint32_t from, int step, Next&& next) {
        if (!made(name)) {
            strncpy(own_, name, sizeof(own_) - 1);
            from_ = from;
            at_ = 0;
        }
        Str<24> out;
        const int to = (int)(next(from_ + (uint32_t)(at_ + step), step, out) - from_);
        at_ = at_ && (at_ < 0) != (to < 0) ? 0 : to;
        memset(name, 0, size);
        strncpy(name, at_ ? out.c_str() : own_, size - 1);
        strncpy(last_, name, sizeof(last_) - 1);
    }

   private:
    char own_[24] = {}, last_[24] = {};
    uint32_t from_ = 0;
    int at_ = 0;   // from from_; 0: the name it began with
};

}   // namespace app

#endif
