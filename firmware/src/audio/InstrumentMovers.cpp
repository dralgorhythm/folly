// The movers' part of a block (audio/Movers.h). Not in Instrument.cpp, which is compiled for size: this runs for every
// lane of every block.
#include "audio/Instrument.h"
#include "engines/Points.h"

#include <string.h>

namespace audio {
using namespace app;

// Gathered once a block, only if a lane or the mix asks
void Instrument::readForMovers(MoverHost::Block& b, int frames) {
    for (int s = 0; s < cap::kWorldSlots; ++s)
        for (int i = 0; i < cap::kReadings; ++i) b.world[s][i] = seq_->reading(s, i);
    seq_->zeroReadings(b.zero);
    b.bar = barPosValid_ && b.zero[0] < lastBarPos_;
    seq_->songPlace(moverTick_, moverPart_);
    b.tick = moverTick_;
    b.part = moverPart_;
    b.sample = (uint32_t)clock_;
    b.invRate = 1.0f / sr_;
    b.seconds = (float)frames * b.invRate;
    b.ticksPerSecond = (float)bpm() * (float)(cap::kTicksPerStep * cap::kStepsPerBeat) * (1.0f / 60.0f);
}

void Instrument::updateMixMovers(MoverHost::Block& b) {
    // Every second block, and not one with notes to start: the next one takes its time and its hits too
    const bool dear = starts_ || nev_ > lateEnds_;
    if ((dear || !movers_.waits()) && movers_.wait(b)) return;
    // REPEAT and TAPE are held at a place, not swept
    const uint32_t mix = 1u << app::kMixLane, filter = 1u << (app::MIX_RESO - app::MIX_FILTER) | 1u;
    // gone quiet: one more block of zeros, as a lane
    moving_ = (moving_ & ~mix) | (movers_.quiet(app::kMixLane, pj_->mixMovers) ? 0u : mix);
    movers_.mix(pj_->mixMovers, pj_->fx.punch[app::kPunchModel] == fx::FxPunch::FILTER ? ~0u : ~filter, b,
                seq_->runSeed(), mixMoved_);
    mixDue_ = true;
}

void Instrument::updateMovers(int frames) {
    MoverHost::Block b;
    bool have = false;
    for (int p = 0; p < kSounds; ++p) {
        // what they moved goes on home
        if (!((movable_ | moving_) >> p & 1)) {
            lanes_->move(p, 0.0f, 0.0f, 0.0f);
            continue;
        }
        const app::Mover* m = sound(p).movers;
        const bool quiet = movers_.quiet(p, m);
        if (quiet && !(moving_ >> p & 1)) {
            movers_.skip(p);
            lanes_->move(p, 0.0f, 0.0f, 0.0f);
            continue;
        }
        if (!have) {
            readForMovers(b, frames);
            have = true;
        }
        moving_ = (moving_ & ~(1u << p)) | (uint32_t)!quiet << p;
        const engines::EngineDesc* d = lanes_->engine(p);
        MoverSum sum;
        movers_.block(p, m,
                      d                                     ? d->listen
                          : type_[p] == core::unit::Sampler ? engines::kSamplerPoints
                                                            : nullptr,
                      d ? (d->flags & engines::kBends) != 0 : type_[p] == core::unit::Sampler, b, seq_->runSeed(), sum);
        lanes_->move(p, sum.lane[app::MTGT_FILTER - app::MTGT_PITCH], sum.lane[app::MTGT_LEVEL - app::MTGT_PITCH],
                     sum.lane[app::MTGT_PAN - app::MTGT_PITCH], sum.lane[app::MTGT_RESO - app::MTGT_PITCH]);
        for (int s = 0; s < cap::kSendSlots; ++s) fx_.moveSend(p, s, sum.lane[app::MTGT_SEND_A - app::MTGT_PITCH + s]);
        // one that had something goes back to its knob
        for (uint32_t t = sum.slots | slotMoved_[p]; t; t &= t - 1) {
            const int i = __builtin_ctz(t);
            fx_.moveLane(p, i / app::kSlotRoom, i % app::kSlotRoom, (sum.slots >> i) & 1 ? sum.slot[i] : 0.0f);
        }
        slotMoved_[p] = sum.slots;
        fx_.moveStrip(p, sum.lane + (app::MTGT_LOW - app::MTGT_PITCH),
                      sum.lane + (app::MTGT_LOW_CUT - app::MTGT_PITCH));
        if (const float by = sum.lane[app::MTGT_PUMP - app::MTGT_PITCH]; by != duckMoved_[p]) {
            duckMoved_[p] = by;
            layDuck(p);
        }
        if (memcmp(mod_[p].listen, sum.point, sizeof sum.point) != 0) {
            memcpy(mod_[p].listen, sum.point, sizeof sum.point);
            lanes_->setMod(p, mod_[p]);
            sampler_[p].setCut(sum.point[0]);
        }
        const uint32_t bit = 1u << p;
        if (sum.notes || (parted_ & bit)) {   // for older hits' notes still sounding
            bool apart = false;
            for (int j = 0; j < (d ? cap::kLaneVoices : Sampler::kVoices); ++j)
                if (NoteMove* n = d ? lanes_->noteMove(p, j) : sampler_[p].noteMove(j))
                    apart |= movers_.note(p, *n, sum, b);
            parted_ = (parted_ & ~bit) | (uint32_t)apart << p;
            lanes_->partNotes(p, apart);
        }
        if (sum.lane[0] != moverBend_[p]) {
            moverBend_[p] = sum.lane[0];
            layBend(p);
        }
    }
    if (!movers_.quiet(app::kMixLane, pj_->mixMovers) || moving_ >> app::kMixLane & 1) {
        if (!have) readForMovers(b, frames);
        have = true;
        updateMixMovers(b);
    }
    loudFrom_ = have ? guides() : 0;
    movers_.heard();
    barPosValid_ = have;
    if (have) lastBarPos_ = b.zero[0];
}

__attribute__((noinline)) uint16_t Instrument::guides() const {   // not in ITCM
    uint32_t bits = loudLanes(pj_->mixMovers);
    for (uint32_t t = movable_; t; t &= t - 1) bits |= loudLanes(sound(__builtin_ctz(t)).movers);
    return (uint16_t)bits;
}

// Before the fader, PUMP and the lane's own effects.
void Instrument::hearLanes(int frames) {
    for (uint32_t t = loudFrom_; t; t &= t - 1) {
        const int p = __builtin_ctz(t);
        movers_.loud(p, sounding_ & t & -t ? loudnessOf(outL_[p], outR_[p], frames) : 0.0f);
        // a stem: it played only to be heard here
        if (onlyLane_ < 0 || p == onlyLane_ || (p == duckSource_ && fx_.unheard())) continue;
        memset(outL_[p], 0, (size_t)frames * sizeof(float));
        memset(outR_[p], 0, (size_t)frames * sizeof(float));
        sounding_ &= ~(t & -t);
    }
}

}   // namespace audio
