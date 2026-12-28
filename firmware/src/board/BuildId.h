#ifndef __BOARD_BUILDID_H
#define __BOARD_BUILDID_H

namespace board {

// The image's commit, 12 digits, and a + if files were changed after it. No date: two builds of one commit are the same
// bytes.
constexpr int kBuildIdBytes = 16;   // fixed, so an image's size does not depend on its commit
extern const char kBuildId[kBuildIdBytes];

}   // namespace board

#endif
