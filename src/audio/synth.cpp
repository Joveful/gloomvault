#include "audio/synth.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace gv {

namespace {

constexpr float kTwoPi = 6.28318530718f;
constexpr float kRate = static_cast<float>(kSampleRate);

struct Noise {
    std::uint32_t state;
    float next() {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return static_cast<float>(state) / 2147483648.0f - 1.0f;
    }
};

// One-pole low-pass, for rumbles and muffled noise.
struct LowPass {
    float a, y = 0;
    explicit LowPass(float cutoff) : a(1.0f - std::exp(-kTwoPi * cutoff / kRate)) {}
    float operator()(float x) { return y += a * (x - y); }
};

SoundBuffer make(float seconds) { return SoundBuffer(static_cast<std::size_t>(seconds * kRate), 0.0f); }

float t_of(std::size_t i) { return static_cast<float>(i) / kRate; }

// Attack-decay envelope: rises over `attack`, then falls exponentially with time constant `decay`.
float env(float t, float attack, float decay) {
    if (t < attack) return t / attack;
    return std::exp(-(t - attack) / decay);
}

void normalize_to(SoundBuffer& s, float peak) {
    float m = 0;
    for (float v : s) m = std::max(m, std::abs(v));
    if (m > 0)
        for (float& v : s) v *= peak / m;
}

// Fades both ends a little so short sounds never click.
void declick(SoundBuffer& s, float seconds = 0.004f) {
    const std::size_t n = std::min(s.size() / 2, static_cast<std::size_t>(seconds * kRate));
    for (std::size_t i = 0; i < n; ++i) {
        const float k = static_cast<float>(i) / static_cast<float>(n);
        s[i] *= k;
        s[s.size() - 1 - i] *= k;
    }
}

float saw(float phase) { return 2.0f * (phase - std::floor(phase + 0.5f)); }
float square(float phase) { return phase - std::floor(phase) < 0.5f ? 1.0f : -1.0f; }

SoundBuffer door_move() {
    // Grinding stone: low saw at a whole number of cycles per loop, plus rumbling noise.
    SoundBuffer s = make(1.0f);
    Noise n{0x1234567u};
    LowPass lp(180), lp2(900);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float grind = lp2(n.next()) * (0.6f + 0.4f * std::sin(kTwoPi * 7.0f * t));
        s[i] = 0.5f * lp(saw(48.0f * t) + n.next() * 0.8f) + 0.25f * grind;
    }
    normalize_to(s, 0.55f);
    return s;
}

SoundBuffer door_stop() {
    SoundBuffer s = make(0.45f);
    Noise n{0x9e3779b9u};
    LowPass lp(400);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float f = 70.0f - 30.0f * t;
        s[i] = (std::sin(kTwoPi * f * t) * 0.9f + lp(n.next()) * 1.5f) * env(t, 0.003f, 0.09f);
    }
    normalize_to(s, 0.8f);
    declick(s);
    return s;
}

SoundBuffer button() {
    SoundBuffer s = make(0.18f);
    Noise n{0xabcdefu};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float click = n.next() * env(t, 0.001f, 0.006f);
        const float tone = square(t * (t < 0.06f ? 660.0f : 880.0f)) * 0.3f * env(t, 0.002f, 0.06f);
        s[i] = click + tone;
    }
    normalize_to(s, 0.6f);
    declick(s);
    return s;
}

SoundBuffer tones(std::initializer_list<float> freqs, float step, float decay, float peak, float overtone = 0.3f) {
    const float len = step * static_cast<float>(freqs.size()) + decay * 4.0f;
    SoundBuffer s = make(len);
    int k = 0;
    for (float f : freqs) {
        const float start = step * static_cast<float>(k++);
        for (std::size_t i = static_cast<std::size_t>(start * kRate); i < s.size(); ++i) {
            const float t = t_of(i) - start;
            s[i] += (std::sin(kTwoPi * f * t) + overtone * std::sin(kTwoPi * f * 2.0f * t)) * env(t, 0.004f, decay);
        }
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer clang() {
    // Inharmonic partials: struck plate.
    SoundBuffer s = make(0.7f);
    const float partials[] = {310.0f, 497.0f, 803.0f, 1187.0f, 1630.0f};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        float v = 0;
        int k = 0;
        for (float f : partials) v += std::sin(kTwoPi * f * t) * env(t, 0.002f, 0.25f / static_cast<float>(1 + k++));
        s[i] = v;
    }
    normalize_to(s, 0.6f);
    declick(s);
    return s;
}

SoundBuffer ammo() {
    SoundBuffer s = make(0.22f);
    Noise n{0x51515151u};
    LowPass lp(2500);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float a = env(t, 0.001f, 0.012f), b = t > 0.09f ? env(t - 0.09f, 0.001f, 0.015f) : 0.0f;
        s[i] = lp(n.next()) * (a + b) + std::sin(kTwoPi * 1400.0f * t) * 0.2f * (a + b);
    }
    normalize_to(s, 0.6f);
    declick(s);
    return s;
}

SoundBuffer secret() {
    // A slow, hollow minor chord swell.
    SoundBuffer s = make(1.6f);
    const float freqs[] = {220.0f, 261.6f, 329.6f, 440.0f};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        float v = 0;
        for (float f : freqs) v += std::sin(kTwoPi * f * t + std::sin(kTwoPi * 4.0f * t) * 0.3f);
        const float e = std::min(1.0f, t / 0.4f) * std::exp(-std::max(0.0f, t - 0.5f) / 0.35f);
        s[i] = v * e;
    }
    normalize_to(s, 0.5f);
    declick(s);
    return s;
}

SoundBuffer denied() {
    SoundBuffer s = make(0.35f);
    LowPass lp(1200);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        s[i] = lp(square(150.0f * t) + square(157.0f * t)) * (t < 0.3f ? 1.0f : 0.0f);
    }
    normalize_to(s, 0.45f);
    declick(s, 0.01f);
    return s;
}

SoundBuffer grunt(float seconds, float f0, float f1, std::uint32_t seed, float peak) {
    // A throaty voice: a falling buzz through a resonant-ish low-pass, plus breath.
    SoundBuffer s = make(seconds);
    Noise n{seed};
    LowPass lp(700), lp2(900), breath(1500);
    float phase = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float u = t / seconds;
        const float f = f0 + (f1 - f0) * u + 6.0f * std::sin(kTwoPi * 23.0f * t);
        phase += f / kRate;
        const float buzz = lp2(lp(saw(phase) + 0.3f * saw(phase * 2.01f)));
        const float e = std::min(1.0f, t / 0.02f) * (1.0f - u) * (1.0f - u);
        s[i] = (buzz * 1.6f + breath(n.next()) * 0.5f) * e;
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer thump(float seconds, float peak) {
    SoundBuffer s = make(seconds);
    Noise n{0x7777u};
    LowPass lp(250);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        s[i] = (std::sin(kTwoPi * (90.0f - 200.0f * t) * t) + lp(n.next()) * 2.0f) * env(t, 0.002f, 0.04f);
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer breath() {
    SoundBuffer s = make(0.16f);
    Noise n{0x2468aceu};
    LowPass lp(1800), lp2(600);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        s[i] = (lp(n.next()) - lp2(n.next()) * 0.5f) * env(t, 0.03f, 0.04f);
    }
    normalize_to(s, 0.25f);
    declick(s);
    return s;
}

SoundBuffer sizzle() {
    SoundBuffer s = make(0.5f);
    Noise n{0x13579bdu};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        s[i] = n.next() * (0.5f + 0.5f * std::sin(kTwoPi * 30.0f * t)) * env(t, 0.01f, 0.15f);
    }
    normalize_to(s, 0.4f);
    declick(s);
    return s;
}

SoundBuffer teleport() {
    SoundBuffer s = make(0.9f);
    Noise n{0xfeedu};
    LowPass lp(3000);
    float phase = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        phase += (200.0f + 1400.0f * t * t) / kRate;
        const float e = std::sin(kPi * t / 0.9f);
        s[i] = (std::sin(kTwoPi * phase) * 0.6f + lp(n.next()) * 0.7f * (1.0f - t)) * e;
    }
    normalize_to(s, 0.6f);
    declick(s);
    return s;
}

SoundBuffer drone() {
    // 4 s loop: 55 Hz and 55.25 Hz (whole cycles in 4 s, so the loop is seamless) beat
    // slowly against each other over a breathy floor.
    SoundBuffer s = make(4.0f);
    Noise n{0xd00du};
    LowPass lp(120);
    // Warm up the filter so the loop point matches.
    for (int i = 0; i < 4000; ++i) lp(n.next());
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        s[i] = std::sin(kTwoPi * 55.0f * t) * 0.5f + std::sin(kTwoPi * 55.25f * t) * 0.5f +
               std::sin(kTwoPi * 110.5f * t) * 0.15f + lp(n.next()) * 1.2f;
    }
    normalize_to(s, 0.35f);
    return s;
}

// A gunshot or blast: low-passed noise crack over a falling thump.
SoundBuffer blast(float seconds, float cutoff, float decay, float thump_f, float peak, std::uint32_t seed) {
    SoundBuffer s = make(seconds);
    Noise n{seed};
    LowPass lp(cutoff), lp2(cutoff * 0.3f);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float crack = lp(n.next()) * env(t, 0.001f, decay);
        const float body = lp2(n.next()) * 2.0f * env(t, 0.004f, decay * 3.0f);
        const float th = std::sin(kTwoPi * thump_f * (1.0f - t) * t) * env(t, 0.002f, decay * 1.5f);
        s[i] = crack * 1.2f + body + th * 0.8f;
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer sweep(float f0, float f1, float seconds, float peak, bool square_wave, float decay) {
    SoundBuffer s = make(seconds);
    float phase = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        phase += (f0 + (f1 - f0) * t / seconds) / kRate;
        const float v = square_wave ? square(phase) * 0.5f : std::sin(kTwoPi * phase);
        s[i] = v * env(t, 0.003f, decay);
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer rivet_shot() {
    SoundBuffer s = make(0.14f);
    Noise n{0x77aa11u};
    LowPass lp(3500);
    float phase = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        phase += (900.0f - 4000.0f * t) / kRate;
        s[i] = square(phase) * 0.35f * env(t, 0.001f, 0.02f) + lp(n.next()) * env(t, 0.001f, 0.012f);
    }
    normalize_to(s, 0.55f);
    declick(s);
    return s;
}

SoundBuffer whoosh(float seconds, float peak) {
    SoundBuffer s = make(seconds);
    Noise n{0x5a5au};
    LowPass lp(800);
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        lp.a = 1.0f - std::exp(-kTwoPi * (400.0f + 2500.0f * std::sin(kPi * t / seconds)) / kRate);
        s[i] = lp(n.next()) * std::sin(kPi * t / seconds);
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

// Several detuned voices: the Warden's hollow chant.
SoundBuffer chant(float seconds, float f0, float f1, float peak) {
    SoundBuffer s = make(seconds);
    LowPass lp(900);
    float ph[3] = {0, 0, 0};
    const float ratio[3] = {1.0f, 1.498f, 2.01f};
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float f = f0 + (f1 - f0) * t / seconds;
        float v = 0;
        for (int k = 0; k < 3; ++k) {
            ph[k] += f * ratio[k] * (1.0f + 0.004f * std::sin(kTwoPi * (5.0f + static_cast<float>(k)) * t)) / kRate;
            v += saw(ph[k]);
        }
        const float e = std::min(1.0f, t / 0.08f) * std::exp(-std::max(0.0f, t - seconds * 0.5f) / (seconds * 0.2f));
        s[i] = lp(v) * e;
    }
    normalize_to(s, peak);
    declick(s);
    return s;
}

SoundBuffer cast() {
    // Rising shimmer while the orb gathers.
    SoundBuffer s = make(0.7f);
    float phase = 0, phase2 = 0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        const float t = t_of(i);
        const float f = 300.0f + 900.0f * t;
        phase += f / kRate;
        phase2 += f * 1.5f / kRate;
        const float trem = 0.6f + 0.4f * std::sin(kTwoPi * 18.0f * t);
        s[i] = (std::sin(kTwoPi * phase) + 0.5f * std::sin(kTwoPi * phase2)) * trem * std::min(1.0f, t / 0.5f) *
               (t > 0.6f ? (0.7f - t) / 0.1f : 1.0f);
    }
    normalize_to(s, 0.45f);
    declick(s);
    return s;
}

}  // namespace

std::vector<SoundBuffer> synthesize_sounds() {
    std::vector<SoundBuffer> s(kSoundCount);
    s[kSndDoorMove] = door_move();
    s[kSndDoorStop] = door_stop();
    s[kSndButton] = button();
    s[kSndPickupHealth] = tones({392.0f, 523.3f}, 0.07f, 0.06f, 0.5f);
    s[kSndPickupMega] = tones({261.6f, 329.6f, 392.0f, 523.3f, 659.3f}, 0.06f, 0.1f, 0.55f);
    s[kSndPickupArmor] = clang();
    s[kSndPickupKey] = tones({1318.5f, 1975.5f}, 0.09f, 0.18f, 0.45f, 0.1f);
    s[kSndPickupAmmo] = ammo();
    s[kSndSecret] = secret();
    s[kSndMessage] = tones({880.0f}, 0.0f, 0.04f, 0.3f, 0.0f);
    s[kSndDenied] = denied();
    s[kSndPain] = grunt(0.28f, 150.0f, 110.0f, 0x31337u, 0.7f);
    s[kSndDeath] = grunt(1.1f, 140.0f, 55.0f, 0x4242u, 0.8f);
    s[kSndLand] = thump(0.18f, 0.6f);
    s[kSndJump] = breath();
    s[kSndHurt] = sizzle();
    s[kSndTeleport] = teleport();
    s[kSndAmbient] = drone();
    s[kSndScattergun] = blast(0.5f, 2600, 0.05f, 110, 0.95f, 0x1111u);
    s[kSndRivet] = rivet_shot();
    s[kSndMortar] = blast(0.4f, 900, 0.04f, 150, 0.8f, 0x2222u);
    s[kSndExplode] = blast(1.3f, 1400, 0.14f, 55, 1.0f, 0x3333u);
    s[kSndRicochet] = sweep(2600, 1300, 0.28f, 0.3f, false, 0.08f);
    s[kSndBounce] = tones({620.0f}, 0.0f, 0.03f, 0.5f, 0.6f);
    s[kSndFlesh] = thump(0.12f, 0.5f);
    s[kSndNoAmmo] = tones({1800.0f}, 0.0f, 0.02f, 0.4f, 0.0f);
    s[kSndWeaponUp] = ammo();
    s[kSndHuskSight] = grunt(0.7f, 90.0f, 150.0f, 0xaaa1u, 0.75f);
    s[kSndHuskSwing] = whoosh(0.3f, 0.5f);
    s[kSndHuskPain] = grunt(0.25f, 190.0f, 130.0f, 0xaaa2u, 0.7f);
    s[kSndHuskDeath] = grunt(1.0f, 130.0f, 40.0f, 0xaaa3u, 0.8f);
    s[kSndWardenSight] = chant(1.0f, 70.0f, 66.0f, 0.6f);
    s[kSndWardenCast] = cast();
    s[kSndWardenPain] = chant(0.35f, 95.0f, 80.0f, 0.55f);
    s[kSndWardenDeath] = chant(1.6f, 80.0f, 35.0f, 0.7f);
    s[kSndOrbHit] = sizzle();
    return s;
}

}  // namespace gv
