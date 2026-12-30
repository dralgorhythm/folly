#ifndef __APP_CARDSLOTS_H
#define __APP_CARDSLOTS_H

#include "app/roles/CardStore.h"

// The SD card's project slots as last read; the PROJECT screen draws from this, never from the card. Reading all at
// once blocks the keys for up to half a second, so the main loop reads one a pass (readOne()); an earlier query reads
// what it needs. Ui must call refresh(i) after a save, an undo or a delete, and readAgain() when the card may have
// changed otherwise. Main loop only.
namespace app {

class CardSlots {
   public:
    explicit CardSlots(CardStore& card) : card_(card) {}

    void refresh(int i) {
        if (coming_ == i) coming_ = -1;
        look(i);
        lookForLeft(i);
    }
    // refresh() without asking whether the song was left with changes.
    void look(int i) {
        if (coming_ == i) return;
        SlotInfo now = info_[i];
        const bool has = ask(i, now);
        if (now.unread) dumb(i);
        else holds(i, has, now);
    }
    // Changes when the slot gets another song (Beside::tape). Must stay one byte: the journal keeps only changed bytes.
    uint8_t tape(int i) {
        if (i < 0) return 0;
        has(i);   // reading the slot may move it
        return other_[i];
    }

    // kCardSlots: none is free.
    int firstFree() {
        ensureRead();
        int i = 0;
        while (i < kCardSlots && (has_[i] || info_[i].other)) ++i;
        return i;
    }
    // `song` is being written to that empty slot (CardStore::keepLeft), which has a new tape from now on; refresh(i)
    // says if it got there, missed(i) that it did not.
    void takes(int i, const Project& song) {
        coming_ = (int8_t)i;
        ++other_[i];
        has_[i] = true;
        info_[i] = SlotInfo();   // so the next look counts it as the same song
        memcpy(info_[i].name, song.name, sizeof(info_[i].name));
        info_[i].bpm = song.bpm;
    }
    void missed(int i) {
        coming_ = -1;
        ++other_[i];
        has_[i] = false;
        info_[i] = SlotInfo();
    }

    // Asks the card once for a slot's `missing`, until the slot or the list of samples changes. True: it has changed.
    bool countMissing(int i) {
        if (!has_[i] || coming_ == i || !(toCount_ >> i & 1)) return false;
        toCount_ &= ~(1u << i);
        const int n = card_.samplesMissing(i, info_[i].left);
        const uint8_t was = info_[i].missing;
        info_[i].missing = (uint8_t)(n < 255 ? n : 255);
        return info_[i].missing != was;
    }
    void samplesChanged() { toCount_ = kAll; }

    // Until re-read, info() const has the old ones. Skips the slot a song is on its way to: refresh(i) reads that.
    void readAgain() { toLook_ = toRead_ = coming_ >= 0 ? kAll & ~(1u << coming_) : kAll; }

    // Reads the next unread slot. False: none left.
    bool readOne() {
        if (!toRead_) return false;
        const int i = __builtin_ctz(toRead_);
        has(i);
        if (info_[i].unread) toRead_ &= ~(1u << i);
        else lookForLeft(i);
        return true;
    }

    bool info(int i, SlotInfo& out) {
        ensureRead();
        if (!has_[i]) return false;
        out = info_[i];
        return true;
    }

    // Never touches the card: call ensureRead() first.
    bool info(int i, SlotInfo& out) const {
        if (!has_[i]) return false;
        out = info_[i];
        return true;
    }

    void ensureRead() {
        while (readOne()) {}
    }

    // The first saved song's row, or kNewRow.
    int first() {
        ensureRead();
        for (int i = 0; i < kCardSlots; ++i)
            if (has_[i]) return i;
        return kNewRow;
    }

    // Reads only that slot. If the card does not answer the slot stays as it was, or the song in memory would lose it;
    // the caller must readAgain() when the card is back.
    bool has(int i) {
        if (toLook_ >> i & 1) {
            SlotInfo now = info_[i];
            const bool has = ask(i, now);
            if (now.unread) dumb(i);
            else holds(i, has, now);
        }
        return has_[i];
    }

   private:
    bool ask(int i, SlotInfo& out) {
        out.unread = false;
        return card_.slotInfo(i, out);
    }
    void dumb(int i) {
        info_[i].unread = true;
        toLook_ &= ~(1u << i);
    }
    void holds(int i, bool has, const SlotInfo& now) {
        if (has && info_[i].save && now.save != info_[i].save) ++other_[i];
        has_[i] = has;
        info_[i] = now;
        toLook_ &= ~(1u << i);
        toCount_ |= 1u << i;
    }
    void lookForLeft(int i) {
        info_[i].left = has_[i] && card_.hasLeft(i, info_[i].save);
        toCount_ |= 1u << i;   // it may be another of the slot's songs that comes next
        toRead_ &= ~(1u << i);
    }

    static_assert(kCardSlots < 32, "a bit a slot");
    static constexpr uint32_t kAll = (1u << kCardSlots) - 1;
    CardStore& card_;
    SlotInfo info_[kCardSlots];
    bool has_[kCardSlots] = {};
    uint8_t other_[kCardSlots] = {};
    int8_t coming_ = -1;   // the slot takes() named; -1: none
    // a bit a slot: not looked at yet; not known yet if it was left with changes
    uint32_t toLook_ = kAll, toRead_ = kAll, toCount_ = kAll;
};

}   // namespace app

#endif
