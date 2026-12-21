#pragma once

#include <array>
#include <cstdint>

namespace gv {

struct Rgb {
    std::uint8_t r, g, b;
};

constexpr int kPaletteSize = 256;
constexpr int kRampLength = 16;
// Indices [kFullbrightStart, 256) are emissive: lighting never changes them.
constexpr int kFullbrightStart = 224;
constexpr int kLightLevels = 64;
// Light level at which the colormap returns the color unchanged.
// Levels above it overbrighten (up to ~2x), levels below darken to black.
constexpr int kLightIdentity = 32;

struct Palette {
    std::array<Rgb, kPaletteSize> colors{};
};

// Index of the palette entry nearest to (r, g, b), searching lit colors only.
std::uint8_t nearest_lit_color(const Palette& pal, int r, int g, int b);

// Our own palette: 14 lit ramps of 16 shades (dark -> bright), 2 fullbright ramps.
Palette make_default_palette();

struct Colormap {
    std::array<std::uint8_t, kLightLevels * kPaletteSize> table{};

    std::uint8_t shade(int light, std::uint8_t color) const {
        return table[static_cast<std::size_t>(light) * kPaletteSize + color];
    }
    const std::uint8_t* row(int light) const {
        return table.data() + static_cast<std::size_t>(light) * kPaletteSize;
    }
};

Colormap build_colormap(const Palette& pal);

// Index of the first color in a ramp at the given shade (0 = darkest, 15 = brightest).
constexpr std::uint8_t ramp_color(int ramp, int shade) {
    return static_cast<std::uint8_t>(ramp * kRampLength + shade);
}

// Ramp ids, in palette order.
enum Ramp : int {
    kRampGrey,
    kRampBrown,
    kRampRust,
    kRampTan,
    kRampOlive,
    kRampMoss,
    kRampSlate,
    kRampMauve,
    kRampBlood,
    kRampSkin,
    kRampBrass,
    kRampVerdigris,
    kRampStone,
    kRampDeepBlue,
    kRampFire,  // fullbright
    kRampGlow,  // fullbright
};

}  // namespace gv
