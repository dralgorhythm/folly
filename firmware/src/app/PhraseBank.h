// The phrases a lane can scroll through (design section 15, F01): the factory's, packs' and the card's, held in SDRAM (cap::kPhraseBank,
// 528 B each), filled at start-up and never while playing. A lane does not play from here: picking one copies it into the project
// (app/Model.h keepPhrase), so a project plays without the card. Header only, no state of its own beyond the store it is given.
#pragma once
#include <string.h>

#include "core/capacity/Phrases.h"
#include "app/Model.h"
#include "app/PhraseChords.h"

namespace app {

class PhraseBank {
   public:
    void init(Phrase* store, int capacity, PhraseChords* chords = nullptr) {   // chords: as many (none: the bank keeps no chords)
        store_ = store;
        chords_ = chords;
        cap_ = capacity;
        n_ = 0;
    }
    void clear() { n_ = 0; }
    void cut(int n) { if (n < n_) n_ = n; }   // the first `n` stay
    // Adds a copy, sanitized. False: the bank is full, the id is 0, or the bank holds that id already (the first one read wins).
    bool add(const Phrase& ph, const PhraseChords* chords = nullptr) {
        if (n_ >= cap_ || !ph.id || find(ph.id) >= 0) return false;
        store_[n_] = ph;
        sanitize(store_[n_]);
        if (chords_) chords_[n_] = chords ? *chords : PhraseChords{};
        ++n_;
        return true;
    }
    int count() const { return n_; }
    const Phrase& at(int i) const { return store_[i]; }
    const PhraseChords* chordsOf(uint16_t id) const {   // the chords phrase `id`'s file had; null: none
        const int i = chords_ ? find(id) : -1;
        return i >= 0 && chords_[i].length ? &chords_[i] : nullptr;
    }
    int find(uint16_t id) const {
        for (int i = 0; i < n_; ++i)
            if (store_[i].id == id) return i;
        return -1;
    }
    // The next phrase of `kind` (Role; NONE: any) from place `from`, `dir` +1 or -1: the scroll. -1 at the end, or none of that kind.
    int next(int from, int dir, uint8_t kind) const {
        for (int i = from + dir; i >= 0 && i < n_; i += dir)
            if (kind == (uint8_t)Role::None || store_[i].kind == kind) return i;
        return -1;
    }

   private:
    Phrase* store_ = nullptr;
    PhraseChords* chords_ = nullptr;
    int cap_ = 0, n_ = 0;
};

// What PHRASE scrolls: the bank's phrases, then the ones this project made from its own steps. The bank's calls, over both.
class PhraseShelf {
   public:
    PhraseShelf(const PhraseBank& bank, const Project& pj) : bank_(bank) {
        for (uint16_t id = kOwnPhraseId0; isOwnPhrase(id); ++id)
            if (const Phrase* ph = phraseAt(pj, id)) own_[n_++] = ph;
    }
    int count() const { return bank_.count() + n_; }
    const Phrase& at(int i) const { return i < bank_.count() ? bank_.at(i) : *own_[i - bank_.count()]; }
    int find(uint16_t id) const {
        for (int i = 0; i < n_; ++i)
            if (own_[i]->id == id) return bank_.count() + i;
        return bank_.find(id);
    }
    int next(int from, int dir, uint8_t kind) const {
        for (int i = from + dir; i >= 0 && i < count(); i += dir)
            if (kind == (uint8_t)Role::None || at(i).kind == kind) return i;
        return -1;
    }

   private:
    const PhraseBank& bank_;
    const Phrase* own_[cap::kOwnPhrases] = {};
    int n_ = 0;
};

}  // namespace app
