#pragma once
// The ids of a mover's waves and starts, which a song stores. audio/MoverWave.h plays them.
#include <stdint.h>

namespace audio {

// Append only: songs, kits and presets store them.
enum class Wave : uint8_t { Sine = 0, Triangle = 1, Saw = 2, Square = 3, Pluck = 4, Random = 5, Wander = 6 };
constexpr int kWaves = 7;
enum class WaveStart : uint8_t { WithSong = 0, EachNote = 1, Once = 2, Hold = 3 };
constexpr int kWaveStarts = 4;

}   // namespace audio
