#ifndef __APP_CARDSLOTS_H
#define __APP_CARDSLOTS_H

#include "app/roles/CardStore.h"

// The SD card's project slots as last read, split out of Ui: what each of the kCardSlots slots holds (name, tempo ...) and whether it holds
// anything. The PROJECT screen draws from this, not from the card, so a redraw never touches the SD. All of them in one go kept the keys waiting for a quarter to half a second (card K17, #1893),
// so the main loop reads them one a pass from the start on (readOne()); a query before that is done reads what it needs at once. After that only the slot a save,
// an undo or a delete has changed is read again (refresh(i)). Ui calls refresh(i) at each of those, and readAgain() when the card may have changed outside it.
// It works over the CardStore slotInfo call. Main loop only. Header only.
namespace app {

class CardSlots {
public:
    explicit CardSlots(CardStore& card) : card_(card) {}

    // One slot, after a change to it: thirty slots are not read again for that.
    void refresh(int i) {
        look(i);
        info_[i].left = has_[i] && card_.hasLeft(i, info_[i].save);
    }
    // ... and not whether it was left with changes, which nobody asks before the first load (a start)
    void look(int i) {
        const uint32_t was = info_[i].save;
        has_[i] = card_.slotInfo(i, info_[i]);
        if (has_[i] && was && info_[i].save != was) ++other_[i];
    }
    // A number for what is in the slot: a song that came from there is not of that tape any more once this has moved without it (Beside::tape). One byte:
    // the journal keeps only the bytes a gesture changed.
    uint8_t tape(int i) {
        if (i < 0) return 0;
        has(i);   // (it moves when the slot is read)
        return other_[i];
    }

    // The first empty one, kCardSlots if none is.
    int firstFree() {
        ensureRead();
        int i = 0;
        while (i < kCardSlots && (has_[i] || info_[i].other)) ++i;
        return i;
    }
    // `song` is on its way to that empty slot (CardStore::keepLeft): it is of that tape from now on, and refresh(i) says whether it came to it.
    void takes(int i, const Project& song) {
        ++other_[i];
        has_[i] = true;
        info_[i] = SlotInfo();   // (no save: the next look is not another one's)
        memcpy(info_[i].name, song.name, sizeof(info_[i].name));
        info_[i].bpm = song.bpm;
    }
    int named(const char* name) {   // the slot of that name, -1: none
        ensureRead();
        for (int i = 0; i < kCardSlots; ++i) if (has_[i] && !strcmp(info_[i].name, name)) return i;
        return -1;
    }

    // Every slot is to be read afresh, by readOne() or by the next query. A picture drawn meanwhile (info() const) has them as they were.
    void readAgain() { next_ = 0; }

    // The next slot that was not read yet. False: there is none, and the card was not touched.
    bool readOne() {
        if (next_ == kCardSlots) return false;
        refresh(next_++);
        return true;
    }

    // The slot as last read; false: it is empty. A query reads what was not read yet.
    bool info(int i, SlotInfo& out) {
        ensureRead();
        if (!has_[i]) return false;
        out = info_[i];
        return true;
    }

    // The slot as last read, never touching the card (the PROJECT screen draws from this: Ui::settle() reads the card first, ensureRead()).
    bool info(int i, SlotInfo& out) const {
        if (!has_[i]) return false;
        out = info_[i];
        return true;
    }

    // Read every slot that was not read yet: what an info() query does, ahead of a frame that draws them.
    void ensureRead() { while (readOne()) {} }

    // Where the shelf opens with no song of its own in memory: the player's first one; none saved yet: the first new song.
    int first() {
        ensureRead();
        for (int i = 0; i < kCardSlots; ++i) if (has_[i]) return i;
        return kNewRow;
    }

    // Whether the slot holds anything. One that was not read yet is read, and no other.
    bool has(int i) {
        if (i >= next_) refresh(i);
        return has_[i];
    }

private:
    CardStore& card_;
    SlotInfo info_[kCardSlots];
    bool has_[kCardSlots] = {};
    uint8_t other_[kCardSlots] = {};
    int next_ = 0;   // the first that was not read yet
};

}   // namespace app

#endif
