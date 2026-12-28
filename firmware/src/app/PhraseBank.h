// The phrases a lane can scroll through, in SDRAM, filled at start-up and never while playing. Picking one copies it
// into the project (keepPhrase): a lane never plays from here, so a project plays without the card.
#pragma once
#include <string.h>

#include "core/capacity/Phrases.h"
#include "app/Model.h"
#include "app/PhraseChords.h"

namespace app {

class PhraseBank {
   public:
    // as many as `store`; null: the bank keeps none
    void init(Phrase* store, int capacity, PhraseChords* chords = nullptr) {
        store_ = store;
        chords_ = chords;
        cap_ = capacity;
        n_ = 0;
    }
    void clear() { n_ = 0; }
    void cut(int n) {
        if (n < n_) n_ = n;
    }
    // Sanitized. False: full, the id is 0, or already held.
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
    const PhraseChords* chordsOf(uint16_t id) const {   // null: none
        const int i = chords_ ? find(id) : -1;
        return i >= 0 && chords_[i].length ? &chords_[i] : nullptr;
    }
    int find(uint16_t id) const {
        for (int i = 0; i < n_; ++i)
            if (store_[i].id == id) return i;
        return -1;
    }
    // `kind` None: any. `dir` +1 or -1. -1: none.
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

// The bank's phrases, then the project's own.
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

}   // namespace app
