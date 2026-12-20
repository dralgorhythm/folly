#include "app/modes/MixerMode.h"

#include "app/Panel.h"

namespace app {

void MixerMode::bindings(Bind b[8]) const {
    // ten sounds and eight knobs: the selected lane's sound (UP/DOWN and the lane keys pick it), and the master
    const int s = p_.curSound();
    setBind(b, 0, BD::PartLevel, s); setBind(b, 1, BD::PartVoices, s); setBind(b, 2, BD::PartPrio, s);
    setBind(b, 7, BD::Master);
}

// the MIXER key again goes back (one key, one place: design §11.2); from another mode it opens the mixer (Panel::pressKey)
bool MixerMode::key(Key k) {
    if (k != Key::Mixer) return false;
    p_.goBack();
    return true;
}

}  // namespace app
