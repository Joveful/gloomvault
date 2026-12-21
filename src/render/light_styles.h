#pragma once

#include <array>
#include <string_view>

namespace gv {

constexpr int kNumLightStyles = 64;
// Styles from here up belong to lights a trigger can switch on and off (assigned by mapc).
constexpr int kFirstSwitchStyle = 32;
constexpr int kLightStyleUnit = 256;   // scale meaning "normal brightness"
constexpr float kLightStyleRate = 10;  // pattern steps per second

// Animated light patterns, one letter per step: 'a' = dark, 'm' = normal, 'z' = double.
// Our own set; a light entity picks one with its "style" key.
inline constexpr std::array<std::string_view, 7> kLightStylePatterns = {
    "m",                                 // 0 steady
    "mlnmkmnolmmnkmlmnpmlkmnm",          // 1 torch flicker
    "acegikmoqsuwyywusqomkigeca",        // 2 slow pulse
    "mmmnnmlmmnmmnnmmlmmnmmmk",          // 3 candle
    "mmaammaa",                          // 4 fast strobe
    "mmmmmmmmammmmmammmmmmmmmamm",       // 5 failing fluorescent
    "jklmnopqrstuvwxyzyxwvutsrqponmlkj", // 6 throb
};

// Brightness scale (kLightStyleUnit = normal) of a style at time t seconds.
inline int light_style_value(int style, float t) {
    if (style < 0 || style >= static_cast<int>(kLightStylePatterns.size())) return kLightStyleUnit;
    const std::string_view p = kLightStylePatterns[static_cast<std::size_t>(style)];
    const auto step = static_cast<std::size_t>(t * kLightStyleRate) % p.size();
    // 'm' (12) maps to 256: the same 22-per-letter scale the era's engines used.
    return (p[step] - 'a') * 22 * kLightStyleUnit / 264;
}

}  // namespace gv
