#include "app/modes/MixerMode.h"

#include "app/Panel.h"

namespace app {

void MixerMode::bindings(Bind b[8]) const {
    for (int i = 0; i < kSounds; ++i) setBind(b, i, BD::PartLevel, i);   // a knob for each sound's level, A on T1
    setBind(b, 7, BD::Master);
}

// the MIXER key again goes back (one key, one place: design §11.2); from another mode it opens the mixer (Panel::pressKey)
bool MixerMode::key(Key k) {
    if (k != Key::Mixer) return false;
    p_.goBack();
    return true;
}

}  // namespace app
