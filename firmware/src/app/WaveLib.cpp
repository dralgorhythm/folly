#include "app/WaveLib.h"

namespace app {

struct BankInfo { const char* name; uint8_t nearest; };
static const BankInfo kBanks[kWaveBanks] = {
#include "app/WaveNames.inc"
};
static const char* const kBasic[kBasicWaves] = {"SIN", "TRI", "SAW", "SQR"};

const char* waveBankName(int b) { return b >= 0 && b < kWaveBanks ? kBanks[b].name : ""; }
int waveBankNearest(int b) { return b >= 0 && b < kWaveBanks ? kBanks[b].nearest : 2; }

WaveSet& waveSet() {
    static WaveSet s;
    return s;
}


void formatWave(Text& out, int v) {
    if (v < 0) v = 0;
    if (v < kBasicWaves) { out.add(kBasic[v]); return; }
    const int b = v - kBasicWaves;
    out.add(waveBankName(b));
    if (b >= kWaveBanks || !waveSet().present[b]) out.add(" ?");
}

}  // namespace app
