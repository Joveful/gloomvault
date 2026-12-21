#include "audio/mixer.h"

#include <algorithm>
#include <cmath>

namespace gv {

Mixer::Mixer(std::vector<SoundBuffer> sounds) : sounds_(std::move(sounds)) {}

void Mixer::set_listener(Vec3 origin, Vec3 right) {
    std::lock_guard<std::mutex> lock(mutex_);
    listener_ = origin;
    right_ = right;
}

void Mixer::spatialize(Channel& c) const {
    const float vol = c.volume * master_;
    if (!c.positional || c.attenuation <= 0.0f) {
        c.left = c.right = vol;
        return;
    }
    const Vec3 d = c.origin - listener_;
    const float dist = length(d);
    const float fade = std::max(0.0f, 1.0f - dist * c.attenuation / 1000.0f);
    // Pan like the era's mixers: one ear gets (1 + side), the other (1 - side), halved.
    const float side = dist > 1.0f ? dot(d * (1.0f / dist), right_) : 0.0f;
    c.right = vol * fade * (0.5f + 0.5f * side);
    c.left = vol * fade * (0.5f - 0.5f * side);
}

void Mixer::play(const SoundEvent& ev) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (ev.stop) {
        for (Channel& c : channels_)
            if (c.active && c.owner == ev.owner && ev.owner >= 0) c.active = false;
        return;
    }
    if (ev.sound < 0 || ev.sound >= static_cast<int>(sounds_.size()) || sounds_[static_cast<std::size_t>(ev.sound)].empty())
        return;
    // A looping owner replaces its own loop; otherwise take a free channel, or the one
    // closest to finishing.
    Channel* slot = nullptr;
    if (ev.owner >= 0 && ev.loop) {
        for (Channel& c : channels_)
            if (c.active && c.owner == ev.owner && c.loop) slot = &c;
    }
    if (!slot) {
        for (Channel& c : channels_)
            if (!c.active) {
                slot = &c;
                break;
            }
    }
    if (!slot) {
        std::size_t best_left = static_cast<std::size_t>(-1);
        for (Channel& c : channels_) {
            if (c.loop) continue;
            const std::size_t left = sounds_[static_cast<std::size_t>(c.sound)].size() - c.pos;
            if (left < best_left) {
                best_left = left;
                slot = &c;
            }
        }
    }
    if (!slot) return;
    Channel& c = *slot;
    c.active = true;
    c.sound = ev.sound;
    c.pos = 0;
    c.loop = ev.loop;
    c.positional = ev.positional;
    c.origin = ev.origin;
    c.volume = ev.volume;
    c.attenuation = ev.attenuation;
    c.owner = ev.owner;
}

void Mixer::stop_all() {
    std::lock_guard<std::mutex> lock(mutex_);
    for (Channel& c : channels_) c.active = false;
}

int Mixer::active_channels() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int>(std::count_if(channels_.begin(), channels_.end(), [](const Channel& c) { return c.active; }));
}

void Mixer::mix(std::int16_t* out, int frames) {
    std::vector<float> acc(static_cast<std::size_t>(frames) * 2, 0.0f);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (Channel& c : channels_) {
            if (!c.active) continue;
            spatialize(c);
            const SoundBuffer& s = sounds_[static_cast<std::size_t>(c.sound)];
            for (int i = 0; i < frames; ++i) {
                if (c.pos >= s.size()) {
                    if (!c.loop) {
                        c.active = false;
                        break;
                    }
                    c.pos = 0;
                }
                const float v = s[c.pos++];
                acc[static_cast<std::size_t>(i) * 2] += v * c.left;
                acc[static_cast<std::size_t>(i) * 2 + 1] += v * c.right;
            }
        }
    }
    for (std::size_t i = 0; i < acc.size(); ++i) {
        // Soft clip so many loud sounds at once squash instead of crackling.
        const float x = acc[i];
        const float y = x / (1.0f + std::abs(x) * 0.3f) * 1.3f;
        out[i] = static_cast<std::int16_t>(std::clamp(y, -1.0f, 1.0f) * 32767.0f);
    }
}

}  // namespace gv
