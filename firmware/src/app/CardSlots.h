#ifndef __APP_CARDSLOTS_H
#define __APP_CARDSLOTS_H

#include "app/roles/CardStore.h"

// The SD card's project slots as last read, split out of Ui: what each of the kCardSlots slots holds (name, tempo ...) and whether it holds
// anything. The PROJECT screen draws from this, not from the card, so a redraw never touches the SD: the card is read once (lazily, on the first
// query, or by refresh()), and after that only the slot a save, an undo or a delete has changed is read again (refresh(i)). Ui calls refresh(i) at
// each of those, and refresh() when the card may have changed outside it. It works over the CardStore slotInfo call. Main loop only. Header only.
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
    uint8_t tape(int i) const { return i >= 0 ? other_[i] : 0; }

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

    // Every slot, read afresh.
    void refresh() {
        for (int i = 0; i < kCardSlots; ++i) refresh(i);
        read_ = true;
    }

    // The slot as last read; false: it is empty. The first query reads the card.
    bool info(int i, SlotInfo& out) {
        if (!read_) refresh();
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

    // Read every slot if they were never read: what the first info() query would have done, ahead of a frame that draws them.
    void ensureRead() { if (!read_) refresh(); }

    // Where the shelf opens with no song of its own in memory: the player's first one; none saved yet: the first new song.
    int first() {
        ensureRead();
        for (int i = 0; i < kCardSlots; ++i) if (has_[i]) return i;
        return kNewRow;
    }

    // Whether the slot held anything when last read. Never reads the card (so before the first read every slot is 'empty').
    bool has(int i) const { return has_[i]; }

private:
    CardStore& card_;
    SlotInfo info_[kCardSlots];
    bool has_[kCardSlots] = {};
    uint8_t other_[kCardSlots] = {};
    bool read_ = false;
};

}   // namespace app

#endif
