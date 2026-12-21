#include "platform/audio.h"

#include <SDL3/SDL.h>

#include <vector>

#include "audio/synth.h"

namespace gv {

namespace {

void SDLCALL feed(void* userdata, SDL_AudioStream* stream, int additional, int /*total*/) {
    auto* mixer = static_cast<Mixer*>(userdata);
    const int frames = additional / static_cast<int>(2 * sizeof(std::int16_t));
    if (frames <= 0) return;
    std::vector<std::int16_t> buf(static_cast<std::size_t>(frames) * 2);
    mixer->mix(buf.data(), frames);
    SDL_PutAudioStreamData(stream, buf.data(), static_cast<int>(buf.size() * sizeof(std::int16_t)));
}

}  // namespace

bool Audio::init() {
    mixer_ = std::make_unique<Mixer>(synthesize_sounds());
    SDL_AudioSpec spec{};
    spec.format = SDL_AUDIO_S16;
    spec.channels = 2;
    spec.freq = kSampleRate;
    stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, feed, mixer_.get());
    if (!stream_) {
        SDL_Log("audio disabled: %s", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(stream_);
    return true;
}

Audio::~Audio() {
    if (stream_) SDL_DestroyAudioStream(stream_);  // stops the callback before the mixer goes
}

}  // namespace gv
