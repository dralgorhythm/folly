#ifndef __BOARD_BUILDID_H
#define __BOARD_BUILDID_H

namespace board {

// The commit the image was made from, 12 digits, and a + if files were changed after it. The build writes it (cmake/build_id.cmake). No date and no
// time go into the image, so two builds of one commit are the same bytes.
constexpr int kBuildIdBytes = 16;   // always this many: an image's size does not hang on its commit
extern const char kBuildId[kBuildIdBytes];

}  // namespace board

#endif
