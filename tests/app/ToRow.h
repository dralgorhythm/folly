// PROJECTS to a row with the arrows, which stop at every row. The ROW knob goes from the first empty slot after the
// last song to EXPORT.
#ifndef TESTS_APP_TO_ROW_H
#define TESTS_APP_TO_ROW_H

#include "app/Ui.h"

inline void toRow(app::Ui& ui, int row) {
    for (int i = row > ui.slot() ? row - ui.slot() : ui.slot() - row; i > 0; --i) {
        const app::Key k = ui.slot() < row ? app::Key::Right : app::Key::Left;
        ui.keyDown(k);
        ui.keyUp(k);
    }
}

#endif
