#pragma once
// What board/SampleFeed.cpp takes of firmware/src/board/Device.h, without the drivers: test_sample_trial.cpp has them.
#include "app/Model.h"
#include "app/SampleLib.h"
#include "app/Transport.h"
#include "app/Ui.h"
#include "audio/Hearing.h"
#include "audio/Instrument.h"
#include "audio/WaveBanks.h"

#define AUDIO_SAMPLE_RATE 44100.0
extern "C" void HAL_Delay(uint32_t ms);

namespace device {

extern audio::Instrument instrument;
extern app::Transport transport;
extern audio::Hearing hearing;
extern app::Project* project;
extern app::SampleLib* samples;
extern app::Ui* ui;
extern audio::WaveBanks* cardBanks;
extern bool rendering;
inline bool recording() { return false; }

}   // namespace device
