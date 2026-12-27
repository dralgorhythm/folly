// The card's kit files: writes the kits described on its input (KitSpec.h), as card_kit does, without the instrument
// that plays them. So a build that only needs the files (the web job, tools/card_files.py) compiles a sixth of what the
// bench takes. tools/card_kits.py gen runs it.
//   kit_card < spec
#include <iostream>

#include "KitSpec.h"

int main() {
    static kitspec::Spec spec;
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream in(line);
        std::string op;
        in >> op;
        if (!op.empty() && !spec.take(op, in).value_or(false)) {
            fprintf(stderr, "kit_card: cannot do: %s\n", line.c_str());
            return 1;
        }
    }
    return 0;
}
