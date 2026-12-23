#include "app/Ui.h"
#include "app/Toasts.h"

#if DBOY_FINDS
// FINDS on the panel (app/Finds.h): what it is shown of a pass, and how it tells: after STOP, one name after another.
namespace app {

void Ui::findsTick() {
    const bool quiet = exportSess_.running() || show_.on;
    FindsIn in{pj_, lib_};
    in.ground = tp_.pat < kGrounds ? tp_.pat : 0;
    in.ownSong = undo_.beside.slot >= 0;
    in.bent = tp_.temp.held && tp_.temp.n >= 2;   // count-ok: one value is a turn, two are a sound
    for (int s = 0; s < cap::kSendSlots; ++s) in.thrown[s] = thrown(s);
    finds_.tick(in, tp_, !quiet);
    const uint32_t now = clock_.nowMs();
    if (onFinds() && findsMode_.onShore()) dirty();   // (its water moves)
    else if (onFinds())
        for (int i = firstOf(kFindRows[findsMode_.picked()].place), n = 0; n < kFindsAPlace; ++i, ++n)
            if (finds_.found(i) && findsMode_.moving(i, now)) { dirty(); break; }
    if (tp_.playing || quiet) return;
    if (finds_.due()) writeFinds();
    if (toast()) return;
    if (const int r = finds_.tell(); r >= 0) {
        if (onFinds() && !findsMode_.onShore() && kFindRows[r].place != kFindRows[findsMode_.picked()].place) findsMode_.entered(now);   // (found in another place: the shore shows where)
        findsMode_.turnedUp(r, now, onFinds());
        say(Toast::NameFound, kFindRows[r].name);
        dirty();
    }
}

bool Ui::findsKey(int i) {
    if (!onFinds()) return false;
    if (findsMode_.onShore()) {   // a lane key for each place
        if (i >= (int)FindPlace::Count) return false;
        findsMode_.open((FindPlace)i, clock_.nowMs());
        dirty();
        return true;
    }
    if (i >= kFindsAPlace) return false;
    findsMode_.play(firstOf(kFindRows[findsMode_.picked()].place) + i, clock_.nowMs());
    dirty();
    return true;
}

// (noinline: their text must not lie on the stack under the rest of a pass)
__attribute__((noinline)) void Ui::writeFinds() {
    finds_.wrote();   // (one try, as with the controllers: a card that takes no writes says so)
    Str<Finds::kText> text;
    finds_.print(text);
    if (!card_.writeFinds(text.c_str(), (size_t)text.size()) && card_.cardProblem() != Toast::None) say(card_.cardProblem());
}

__attribute__((noinline)) void Ui::readFinds() {
    char text[Finds::kText];
    if (card_.readFinds(text, sizeof(text))) finds_.parse(text);
}

}  // namespace app
#endif
