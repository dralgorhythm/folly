#include "app/modes/MixerMode.h"

#include "app/Panel.h"

namespace app {

void MixerMode::bindings(Bind b[8]) const {
    // ten sounds and eight knobs: the selected lane's sound (UP/DOWN and the lane keys pick it), and the master
    const int s = p_.curSound();
    setBind(b, 0, BD::PartLevel, s); setBind(b, 1, BD::PartVoices, s); setBind(b, 2, BD::PartPrio, s);
    setBind(b, 7, BD::Master);
}

// MIX's key again goes home: the panel map's rule (Ui::openPlace), so MIX has no keys of its own
bool MixerMode::key(Key) { return false; }

}  // namespace app
