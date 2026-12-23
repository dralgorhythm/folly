#include "app/Ui.h"
#include "app/Toasts.h"

#if DBOY_FINDS
// FINDS on the panel (app/Finds.h): what it is shown of a pass, and how it tells: after STOP, one name after another.
namespace app {

void Ui::findsTick() {
    const bool quiet = exportSess_.running() || show_.on;
    FindsIn in{pj_, lib_, tp_.pat < kGrounds ? tp_.pat : 0, 0, {}, tp_.temp.held && tp_.temp.n >= 2};   // count-ok: one value is a turn, two are a sound
    for (int s = 0; s < cap::kSendSlots; ++s) in.thrown[s] = thrown(s);
    finds_.tick(in, tp_, !quiet);
    const uint32_t now = clock_.nowMs();
    if (onFinds())
        for (int i = 0; i < kFinds; ++i)
            if (finds_.found(i) && findsMode_.moving(i, now)) { dirty(); break; }
    if (tp_.playing || quiet) return;
    if (finds_.due()) writeFinds();
    if (toast()) return;
    if (const int r = finds_.tell(); r >= 0) {
        findsMode_.turnedUp(r, now, onFinds());
        say(Toast::NameFound, kFindRows[r].name);
        dirty();
    }
}

bool Ui::findsKey(int i) {
    if (!onFinds()) return false;
    const FindPlace at = kFindRows[findsMode_.picked()].place;
    for (int r = 0, n = 0; r < kFinds; ++r)
        if (kFindRows[r].place == at && n++ == i) { findsMode_.play(r, clock_.nowMs()); dirty(); return true; }
    return false;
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
