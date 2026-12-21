#pragma once

#include <vector>

#include "audio/mixer.h"

namespace gv {

// Builds every game sound procedurally (our own: oscillators, noise and envelopes), indexed
// by SoundId. Deterministic.
std::vector<SoundBuffer> synthesize_sounds();

}  // namespace gv
