// The card's model under another clock's name, so that the test's own HAL_GetTick can play the blocks that fall due:
// the audio interrupt then comes in the middle of a read, as it does on the board.
#define HAL_GetTick modelTick
#include "../../storage/SdModel.cpp"
