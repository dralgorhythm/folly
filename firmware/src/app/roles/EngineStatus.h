#ifndef __APP_ROLES_ENGINESTATUS_H
#define __APP_ROLES_ENGINESTATUS_H

#include "app/FxSettings.h"
#include "worlds/WorldHost.h"

namespace audio {
class Strip;
class WaveBanks;
}

namespace app {

class HitRing;

class EngineStatus {
   public:
    virtual ~EngineStatus() {}
    virtual int activeVoices(int part) { return 0; }
    virtual float cpuLoad() { return 0.0f; }   // smoothed, 0..1+
    virtual int degradeLevel() { return 0; }   // the ladder's steps applied now
    virtual const HitRing* hitRing() { return nullptr; }   // for PRINT; read under an AudioHold; null: none
    virtual const audio::Strip* strip() { return nullptr; }   // what Folly hears; null: nobody listens
    // a copy; call under an AudioHold
    virtual bool worldView(int slot, worlds::SlotView& out) {
        (void)slot;
        (void)out;
        return false;
    }
    // 0..1 of full scale; asking keeps the meter running
    virtual float laneLevel(int lane) {
        (void)lane;
        return 0.0f;
    }
    // laneScope: a lane's last gfx/Spectrum.h kSamples after its effects, as at 0 dB, before PUMP, 16 bits at 22 kHz,
    // the oldest at `head`; kSounds: the mix; null: can't be read. laneLoud: 0..1 of full scale and over. Asking keeps
    // both running; a page starts from silence.
    virtual const int16_t* laneScope(int lane, int& head) {
        (void)lane;
        (void)head;
        return nullptr;
    }
    virtual float laneLoud(int lane) {
        (void)lane;
        return 0.0f;
    }
    virtual MixNow mixNow() { return {}; }
    // what a listen point gets now, -1..1
    virtual float listenOut(int lane, int point) {
        (void)lane;
        (void)point;
        return 0.0f;
    }
    virtual MoverNow moverNow(int lane, int i) {
        (void)lane;
        (void)i;
        return {};
    }
    // part k of a lane's effect now, 0..1 (RESONATOR's strings)
    virtual float slotLevel(int lane, int record, int k) {
        (void)lane;
        (void)record;
        (void)k;
        return 0.0f;
    }
    // an effect's own slow motion now, 0..1 (PHASER)
    virtual float slotSweep(int lane, int record) {
        (void)lane;
        (void)record;
        return 0.5f;
    }
    // effects the load control holds off now, a bit a record
    virtual uint8_t slotsResting(int lane) {
        (void)lane;
        return 0;
    }
    virtual const audio::WaveBanks* waveBanks() { return nullptr; }   // PRISM's card banks; null: none
};

}   // namespace app

#endif
