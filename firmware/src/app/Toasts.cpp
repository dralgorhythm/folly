// The toast table's out-of-line half (app/Toast.h), for files that only hand a toast on.
#include "app/Toasts.h"

namespace app {

void toastWrite(char* out, int cap, const ToastMsg& m) {
    Str<128> text;
    toastText(text, m);
    int n = 0;
    for (; n < cap - 1 && text.s[n]; ++n) out[n] = text.s[n];
    out[n] = 0;
}
bool toastStaysUp(Toast t) { return toastStays(t); }
bool toastOfPage(Toast t) {
    return t == Toast::Name || t == Toast::NoEffectInPlace || t == Toast::NoWorldInSlot || t == Toast::OnlyOneSetting ||
        t == Toast::OnlyAWave || t == Toast::FadeNeedsNote || t == Toast::GlideNeedsSmooth ||
        t == Toast::ModelNotFilter || t == Toast::MixHasNoHits || t == Toast::NoAlternates;
}

}   // namespace app
