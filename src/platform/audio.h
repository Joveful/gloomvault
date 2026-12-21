#pragma once

#include <memory>

#include "audio/mixer.h"

struct SDL_AudioStream;

namespace gv {

// SDL3 audio output: a device stream whose callback pulls from the Mixer.
class Audio {
public:
    ~Audio();
    bool init();  // false: no audio device (the game runs silent)
    Mixer* mixer() { return mixer_.get(); }

private:
    std::unique_ptr<Mixer> mixer_;
    SDL_AudioStream* stream_ = nullptr;
};

}  // namespace gv
