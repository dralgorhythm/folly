#ifndef __BOARD_BUILDID_H
#define __BOARD_BUILDID_H

namespace board {

// The commit the image was made from, 12 digits, and a + if files were changed after it. Written by
// cmake/build_id.cmake. No date or time, so two builds of one commit are the same bytes.
constexpr int kBuildIdBytes = 16;   // fixed: an image's size must not hang on its commit
extern const char kBuildId[kBuildIdBytes];

}   // namespace board

#endif
