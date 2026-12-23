// A toast as the code passes it around: which entry of the table (app/Toasts.h) and what fills its `#`s and `@`. This header does not hold the
// table: a file that only hands a toast on includes this one, and is not compiled again when a toast is added or reworded. A file that names a
// toast (Toast::NoCard) includes app/Toasts.h.
#pragma once
#include <stdint.h>
#include <string.h>

#include "app/Fmt.h"

namespace app {

enum class Toast : uint16_t;           // the entries: app/Toasts.h
inline constexpr Toast kNoToast{};     // Toast::None (asserted there)

// One toast: the entry and what fills its `#`s and `@`.
struct ToastMsg {
    Toast id = kNoToast;
    int a = 0, b = 0;
    const char* name = nullptr;
    explicit operator bool() const { return id != kNoToast; }
};

// app/Toasts.cpp
void toastWrite(char* out, int cap, const ToastMsg& m);   // `m` as the panel shows it (toastText)
bool toastStaysUp(Toast t);                               // an error: until the next press or turn (toastStays)
bool toastOfPage(Toast t);                                // a face's or a row's name, or why a knob does nothing here: it means nothing on another page
template <int N>
void toastInto(Str<N>& out, const ToastMsg& m) {
    toastWrite(out.s, N, m);
    out.n = (int)strlen(out.s);
}

}  // namespace app
