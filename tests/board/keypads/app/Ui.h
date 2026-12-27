// test_keypads.cpp's stand-in for the panel: it keeps what the keypads tell it
#pragma once
#include <vector>
#include "app/PanelState.h"
namespace app {
struct Heard {
    int key;
    bool lane, down;
};
class Ui {
   public:
    std::vector<Heard> heard;
    struct {
        bool playing = true;
    } tp;
    auto& transport() { return tp; }
    void keyDown(Key k) { heard.push_back({(int)k, false, true}); }
    void keyUp(Key k) { heard.push_back({(int)k, false, false}); }
    void layerDown(int l, uint32_t, uint16_t) { heard.push_back({l, true, true}); }
    void layerUp(int l) { heard.push_back({l, true, false}); }
    void handTurn(int, int) {}
};
}   // namespace app
