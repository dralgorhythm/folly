#ifndef __WEB_WEBSTATE_H
#define __WEB_WEBSTATE_H

#include "app/FxSettings.h"
#include "core/Capacity.h"

// The indices of wb_state's values, from WebState.def: WS_<name> is where a value (or the first of a group) sits,
// WS_COUNT how many there are.
enum WebStateIndex : int {
#define WS(name, n) WS_##name, WS_##name##_last = WS_##name + (n) - 1,
#include "WebState.def"
#undef WS
    WS_COUNT
};

#endif
