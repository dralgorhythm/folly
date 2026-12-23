#ifndef __APP_ROLES_ENGINESTATUS_H
#define __APP_ROLES_ENGINESTATUS_H

#include "app/FxSettings.h"
#include "worlds/WorldHost.h"

namespace audio { class WaveBanks; }

namespace app {

class HitRing;

// What the audio engine reports (read only): for the voice meters and the MIXER's cost bars.
class EngineStatus {
   public:
    virtual ~EngineStatus() {}
    virtual int activeVoices(int part) { return 0; }
    virtual float cpuLoad() { return 0.0f; }             // smoothed, 0..1+
    virtual int degradeLevel() { return 0; }             // steps of the ladder applied now
    virtual const HitRing* hitRing() { return nullptr; } // the sequencer's per-lane hit ring, for PRINT (read under an AudioHold); null: none
    virtual bool worldView(int slot, worlds::SlotView& out) { (void)slot; (void)out; return false; }   // a world slot, copied (under an AudioHold): the WORLD page
    virtual float laneLevel(int lane) { (void)lane; return 0.0f; }   // a lane's level in the mix now, 0..1 of full scale (MIX's meters; asking keeps the meter running)
    // The last gfx/Spectrum.h's kSamples of a lane, after its effects and as loud as with its fader at 0 dB, before PUMP, 16 bits at 22 kHz, the oldest at `head`; kSounds: of the
    // mix. null: it can't be read. laneLoud: how loud that is, 0..1 of full scale and over. Asking keeps both running, and a page that opens starts from silence.
    virtual const int16_t* laneScope(int lane, int& head) { (void)lane; (void)head; return nullptr; }
    virtual float laneLoud(int lane) { (void)lane; return 0.0f; }
    virtual MixNow mixNow() { return {}; }
    virtual float listenOut(int lane, int point) { (void)lane; (void)point; return 0.0f; }   // what a lane's listen point gets now, -1..1 (the sound pages' marks)
    virtual MoverNow moverNow(int lane, int i) { (void)lane; (void)i; return {}; }   // a lane's mover i (the MOD page)
    virtual float slotLevel(int lane, int record, int k) { (void)lane; (void)record; (void)k; return 0.0f; }   // how strong part k of a lane's effect sounds now, 0..1 (RESONATOR's strings)
    virtual float slotSweep(int lane, int record) { (void)lane; (void)record; return 0.5f; }   // where a lane's effect has its own slow motion now, 0..1 (PHASER's page)
    virtual uint8_t slotsResting(int lane) { (void)lane; return 0; }   // a lane's effects the load control holds off now, a bit a record (FX says so)
    virtual uint32_t laneMs(int lane) { (void)lane; return 0; }   // the lane's own clock (engines::ModIn::t), in ms: where an LFO that runs free is
    virtual const audio::WaveBanks* waveBanks() { return nullptr; }   // PRISM's card banks, for the pictures that draw a sound's wave; null: none
};

}  // namespace app

#endif
