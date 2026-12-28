#include "app/Take.h"

// Under AudioHold. Must stay a file of its own, kept in flash when the panel's code is packed (tools/pack_image.py,
// HELD_MOST).
namespace app {

int Take::table(Project& pj, const SongDraft& d, uint32_t& places) {
    uint32_t took = 0;
    int lost = 0;
    for (int i = 0; i < pj.nRowEvents; ++i)
        if (const int s = landSubject(pj, pj.rowEvents[i].what); s >= kSubjectCards) took |= 1u << (s - kSubjectCards);
    for (int s = 0; s < kTableSlots; ++s)
        for (int under = 1; under >= 0; --under) {
            if (took >> s & 1 || d.cards[s][under] == kNoCard) continue;
            if (atStart(pj, core::LandKind::CardLand, d.cardSel[s][under], d.cards[s][under])) places |= 1u << s;
            else ++lost;
        }
    return lost;
}

int Take::write(Project& pj, uint32_t* places) {
    int lost = 0, fill = -1;
    // all before the first goes in: what the take itself writes stays
    for (int i = 0; i < n_; ++i) clearOf(pj, hits_[i]);
    for (int i = 0; i < n_; ++i) {
        const TakeHit& h = hits_[i];
        seed(pj, h);
        if (!rowEventAdd(pj, h.e.slot, h.e.step, h.e.what)) {
            ++lost;
            continue;
        }
        if (h.e.what.kind == core::LandKind::Fill) fill = h.e.what.a ? i : -1;
        if (const int c = landSubject(pj, h.e.what) - kSubjectCards; places && c >= 0 && c < kTableSlots)
            *places |= 1u << c;
    }
    if (fill >= 0) letGo(pj, hits_[fill].e);
    clear();
    return lost;
}

}   // namespace app
