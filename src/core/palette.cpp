#include "core/palette.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gv {

namespace {

struct Tint {
    float r, g, b;
};

// Brightest tone of each lit ramp, as a fraction of full white.
constexpr Tint kLitRamps[] = {
    {1.00f, 1.00f, 1.00f},  // grey
    {0.85f, 0.62f, 0.40f},  // brown
    {0.80f, 0.42f, 0.22f},  // rust
    {0.90f, 0.80f, 0.60f},  // tan
    {0.62f, 0.66f, 0.36f},  // olive
    {0.36f, 0.56f, 0.30f},  // moss
    {0.56f, 0.63f, 0.73f},  // slate
    {0.63f, 0.48f, 0.58f},  // mauve
    {0.86f, 0.20f, 0.14f},  // blood
    {0.96f, 0.71f, 0.56f},  // skin
    {0.96f, 0.78f, 0.30f},  // brass
    {0.40f, 0.66f, 0.62f},  // verdigris
    {0.76f, 0.69f, 0.62f},  // warm stone
    {0.30f, 0.36f, 0.62f},  // deep blue
};
static_assert(std::size(kLitRamps) * kRampLength == kFullbrightStart);

std::uint8_t to_byte(float v) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(v), 0L, 255L));
}

Rgb lerp_rgb(Rgb a, Rgb b, float t) {
    return {to_byte(a.r + (b.r - a.r) * t), to_byte(a.g + (b.g - a.g) * t),
            to_byte(a.b + (b.b - a.b) * t)};
}

}  // namespace

std::uint8_t nearest_lit_color(const Palette& pal, int r, int g, int b) {
    int best = 0;
    int best_dist = std::numeric_limits<int>::max();
    for (int i = 0; i < kFullbrightStart; ++i) {
        const Rgb c = pal.colors[static_cast<std::size_t>(i)];
        const int dr = c.r - r, dg = c.g - g, db = c.b - b;
        // Rough perceptual weighting: green matters most, blue least.
        const int dist = 3 * dr * dr + 4 * dg * dg + 2 * db * db;
        if (dist < best_dist) {
            best_dist = dist;
            best = i;
            if (dist == 0) break;
        }
    }
    return static_cast<std::uint8_t>(best);
}

Palette make_default_palette() {
    Palette pal;
    int index = 0;
    for (const Tint& tint : kLitRamps) {
        for (int s = 0; s < kRampLength; ++s) {
            // Slight gamma so dark shades are spread out: that's where most of a dim level lives.
            const float t = std::pow(static_cast<float>(s + 1) / kRampLength, 1.25f);
            pal.colors[static_cast<std::size_t>(index++)] = {
                to_byte(tint.r * t * 255.0f), to_byte(tint.g * t * 255.0f),
                to_byte(tint.b * t * 255.0f)};
        }
    }
    // Fullbright ramps: fire (embers -> white-hot) and glow (sickly green-yellow).
    const Rgb fire_lo{110, 18, 0}, fire_mid{240, 120, 10}, fire_hi{255, 245, 170};
    const Rgb glow_lo{24, 72, 20}, glow_hi{205, 255, 120};
    for (int s = 0; s < kRampLength; ++s) {
        const float t = static_cast<float>(s) / (kRampLength - 1);
        pal.colors[static_cast<std::size_t>(index++)] =
            t < 0.5f ? lerp_rgb(fire_lo, fire_mid, t * 2.0f)
                     : lerp_rgb(fire_mid, fire_hi, (t - 0.5f) * 2.0f);
    }
    for (int s = 0; s < kRampLength; ++s) {
        const float t = static_cast<float>(s) / (kRampLength - 1);
        pal.colors[static_cast<std::size_t>(index++)] = lerp_rgb(glow_lo, glow_hi, t);
    }
    return pal;
}

Colormap build_colormap(const Palette& pal) {
    Colormap cm;
    for (int light = 0; light < kLightLevels; ++light) {
        const float f = static_cast<float>(light) / kLightIdentity;
        for (int c = 0; c < kPaletteSize; ++c) {
            const auto idx = static_cast<std::size_t>(light * kPaletteSize + c);
            if (c >= kFullbrightStart) {
                cm.table[idx] = static_cast<std::uint8_t>(c);
                continue;
            }
            const Rgb src = pal.colors[static_cast<std::size_t>(c)];
            if (light == kLightIdentity) {
                cm.table[idx] = static_cast<std::uint8_t>(c);
                continue;
            }
            cm.table[idx] = nearest_lit_color(pal, std::min(255, static_cast<int>(src.r * f)),
                                              std::min(255, static_cast<int>(src.g * f)),
                                              std::min(255, static_cast<int>(src.b * f)));
        }
    }
    return cm;
}

}  // namespace gv
