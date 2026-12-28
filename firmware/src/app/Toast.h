// A toast as passed around. Files that only hand one on include this, so they do not recompile when the table changes;
// one that names a toast includes app/Toasts.h.
#pragma once
#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"

namespace app {

enum class Toast : uint16_t;
inline constexpr Toast kNoToast{};   // Toast::None (asserted there)

// The entry, and what fills its `#`s and `@`.
struct ToastMsg {
    Toast id = kNoToast;
    int a = 0, b = 0;
    const char* name = nullptr;
    explicit operator bool() const { return id != kNoToast; }
};

void toastWrite(char* out, int cap, const ToastMsg& m);
bool toastStaysUp(Toast t);   // an error: until the next press or turn
bool toastOfPage(Toast t);   // it means nothing on another page
template <int N>
void toastInto(Str<N>& out, const ToastMsg& m) {
    toastWrite(out.s, N, m);
    out.n = (int)strlen(out.s);
}

}   // namespace app
