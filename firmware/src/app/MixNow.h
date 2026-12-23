#pragma once

namespace app {

// What the effects over all the lanes do to the sound now
struct MixNow {
    float pump = 1.0f;     // what PUMP leaves of a lane that follows it all the way, 0..1
    float comp = 1.0f;     // what COMP leaves of the mix, 0..1
    float reverb = 0.0f;   // how loud REVERB comes back, 0..1 of full scale
};

}  // namespace app
