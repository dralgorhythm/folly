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

    // One slot, after a change to it: thirty slots are not read again for that. A card that does not answer: as has().
    void refresh(int i) {
        if (coming_ == i) coming_ = -1;
        look(i);
        lookForLeft(i);
    }
    // ... and not whether it was left with changes, which nobody asks before the first load (a start)
    void look(int i) {
        SlotInfo now = info_[i];
        const bool has = ask(i, now);
        if (now.unread) dumb(i);
        else holds(i, has, now);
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
        coming_ = (int8_t)i;
        ++other_[i];
        has_[i] = true;
        info_[i] = SlotInfo();   // (no save: the next look is not another one's)
        memcpy(info_[i].name, song.name, sizeof(info_[i].name));
        info_[i].bpm = song.bpm;
    }
    // It did not come to it: the slot is empty as before, and the song is not of that tape, whatever a card that goes in later has there.
    void missed(int i) {
        coming_ = -1;
        ++other_[i];
        has_[i] = false;
        info_[i] = SlotInfo();
    }

    // Every slot is to be read afresh, by readOne() or by the next query. A picture drawn meanwhile (info() const) has them as they were.
    // But the slot a song is on its way to, where the card has nothing yet: refresh(i) reads that.
    void readAgain() { toLook_ = toRead_ = coming_ >= 0 ? kAll & ~(1u << coming_) : kAll; }

    // The next slot that was not read yet. False: there is none, and the card was not touched.
    bool readOne() {
        if (!toRead_) return false;
        const int i = __builtin_ctz(toRead_);
        has(i);
        if (info_[i].unread) toRead_ &= ~(1u << i);
        else lookForLeft(i);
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

    // Whether the slot holds anything. One that was not looked at yet is, and no other. A card that does not answer (it is out, or has a fault) says nothing
    // about it: the slot stays as it was, or the song in memory would be of no slot any more. The card's return reads all of them again.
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
    void dumb(int i) { info_[i].unread = true; toLook_ &= ~(1u << i); }   // (the card does not answer: has())
    void holds(int i, bool has, const SlotInfo& now) {
        if (has && info_[i].save && now.save != info_[i].save) ++other_[i];
        has_[i] = has;
        info_[i] = now;
        toLook_ &= ~(1u << i);
    }
    void lookForLeft(int i) {
        info_[i].left = has_[i] && card_.hasLeft(i, info_[i].save);
        toRead_ &= ~(1u << i);
    }

    static_assert(kCardSlots < 32, "a bit a slot");
    static constexpr uint32_t kAll = (1u << kCardSlots) - 1;
    CardStore& card_;
    SlotInfo info_[kCardSlots];
    bool has_[kCardSlots] = {};
    uint8_t other_[kCardSlots] = {};
    int8_t coming_ = -1;   // takes(); -1: none
    uint32_t toLook_ = kAll, toRead_ = kAll;   // a bit a slot: not looked at yet; and not whether it was left with changes
};

}   // namespace app

#endif
