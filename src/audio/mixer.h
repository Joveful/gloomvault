#pragma once

// Software sound mixer: mono float samples in, interleaved stereo int16 out, with distance
// attenuation and panning against a listener. No SDL here; the platform layer feeds an
// audio stream from mix().

#include <array>
#include <cstdint>
#include <mutex>
#include <vector>

#include "core/math.h"
#include "game/sounds.h"

namespace gv {

constexpr int kSampleRate = 22050;
constexpr int kMixChannels = 16;

using SoundBuffer = std::vector<float>;  // mono, -1..1, kSampleRate

class Mixer {
public:
    explicit Mixer(std::vector<SoundBuffer> sounds);

    void set_listener(Vec3 origin, Vec3 right);
    void set_volume(float v) { master_ = v; }
    void play(const SoundEvent& ev);
    void stop_all();
    int active_channels() const;

    // Mixes `frames` stereo frames into out (2 * frames int16s). Called on the audio thread.
    void mix(std::int16_t* out, int frames);

private:
    struct Channel {
        bool active = false;
        int sound = 0;
        std::size_t pos = 0;
        bool loop = false;
        bool positional = false;
        Vec3 origin;
        float volume = 1.0f, attenuation = 1.0f;
        int owner = -1;
        float left = 0, right = 0;  // current gains
    };
    void spatialize(Channel& c) const;

    std::vector<SoundBuffer> sounds_;
    std::array<Channel, kMixChannels> channels_{};
    mutable std::mutex mutex_;
    Vec3 listener_, right_{0, -1, 0};
    float master_ = 0.7f;
};

}  // namespace gv
