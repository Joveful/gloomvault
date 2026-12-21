#include "render/texture.h"

#include <algorithm>
#include <cmath>

namespace gv {

void build_mips(Texture& tex, const Palette& pal) {
    for (int m = 1; m < kMipLevels; ++m) {
        const int w = tex.mip_width(m), h = tex.mip_height(m);
        const int pw = tex.mip_width(m - 1);
        const auto& src = tex.mips[static_cast<std::size_t>(m - 1)];
        auto& dst = tex.mips[static_cast<std::size_t>(m)];
        dst.assign(static_cast<std::size_t>(w * h), 0);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                int r = 0, g = 0, b = 0, bright = 0;
                std::uint8_t a_bright = 0;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const std::uint8_t c =
                            src[static_cast<std::size_t>((y * 2 + dy) * pw + x * 2 + dx)];
                        const Rgb rgb = pal.colors[c];
                        r += rgb.r;
                        g += rgb.g;
                        b += rgb.b;
                        if (c >= kFullbrightStart) {
                            ++bright;
                            a_bright = std::max(a_bright, c);
                        }
                    }
                }
                dst[static_cast<std::size_t>(y * w + x)] =
                    bright >= 2 ? a_bright : nearest_lit_color(pal, r / 4, g / 4, b / 4);
            }
        }
    }
}

namespace {

constexpr int kSize = 64;

std::uint32_t hash2(int x, int y, std::uint32_t seed) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 0x8da6b343U ^
                      static_cast<std::uint32_t>(y) * 0xd8163841U ^ seed * 0xcb1ab31fU;
    h ^= h >> 13;
    h *= 0x5bd1e995U;
    h ^= h >> 15;
    return h;
}

float hashf(int x, int y, std::uint32_t seed) {
    return static_cast<float>(hash2(x, y, seed) & 0xFFFF) / 65535.0f;
}

// Tileable value noise in [0,1] with lattice spacing `cell` (must divide kSize).
float vnoise(int x, int y, int cell, std::uint32_t seed) {
    const int n = kSize / cell;
    const int x0 = x / cell, y0 = y / cell;
    const float fx = static_cast<float>(x % cell) / static_cast<float>(cell);
    const float fy = static_cast<float>(y % cell) / static_cast<float>(cell);
    const auto at = [&](int ix, int iy) { return hashf(ix % n, iy % n, seed); };
    const float sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
    const float a = at(x0, y0) + (at(x0 + 1, y0) - at(x0, y0)) * sx;
    const float b = at(x0, y0 + 1) + (at(x0 + 1, y0 + 1) - at(x0, y0 + 1)) * sx;
    return a + (b - a) * sy;
}

// Rough multi-octave grit, in about [-1, 1].
float grit(int x, int y, std::uint32_t seed) {
    return (vnoise(x, y, 16, seed) - 0.5f) * 1.0f + (vnoise(x, y, 4, seed + 1) - 0.5f) * 0.6f +
           (hashf(x, y, seed + 2) - 0.5f) * 0.5f;
}

std::uint8_t shade(int ramp, float s) {
    return ramp_color(ramp, std::clamp(static_cast<int>(std::lround(s)), 0, 15));
}

Texture blank(const char* name) {
    Texture t;
    t.name = name;
    t.width = t.height = kSize;
    t.mips[0].assign(kSize * kSize, 0);
    return t;
}

template <typename Fn>
Texture generate(const char* name, Fn fn) {
    Texture t = blank(name);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize; ++x) t.mips[0][static_cast<std::size_t>(y * kSize + x)] = fn(x, y);
    return t;
}

Texture make_brick() {
    return generate("brick", [](int x, int y) {
        const int row = y / 16;
        const int bx = (x + (row % 2) * 16) % kSize;
        const int brick_id = row * 4 + bx / 32 + (row % 2) * 7;
        const bool mortar = (y % 16) < 2 || (bx % 32) < 2;
        const float g = grit(x, y, 11);
        if (mortar) return shade(kRampGrey, 2.5f + g);
        const std::uint32_t bn = hash2(brick_id, 0, 99);
        const int ramp = (bn % 5 == 0) ? kRampRust : kRampBrown;
        // Bevel: top-left edge catches light, bottom-right falls into shadow.
        float edge = 0.0f;
        if ((y % 16) == 2 || (bx % 32) == 2) edge = 1.5f;
        if ((y % 16) == 15 || (bx % 32) == 31) edge = -1.5f;
        return shade(ramp, 8.0f + static_cast<float>(bn % 3) - 1.0f + g * 2.0f + edge);
    });
}

Texture make_floor_tiles() {
    return generate("floor_tiles", [](int x, int y) {
        const bool grout = (x % 32) < 1 || (y % 32) < 1;
        const float g = grit(x, y, 21);
        if (grout) return shade(kRampStone, 2.0f + g);
        const int tile = (y / 32) * 2 + x / 32;
        const float base = 7.0f + static_cast<float>(hash2(tile, 1, 5) % 3);
        // A crack meandering through one of the tiles.
        const bool crack = tile == 1 && std::abs((x % 32) - 16 - static_cast<int>(6 * std::sin(y * 0.35f))) < 1;
        float edge = 0.0f;
        if ((x % 32) == 1 || (y % 32) == 1) edge = 1.0f;
        if ((x % 32) == 31 || (y % 32) == 31) edge = -1.0f;
        return shade(kRampStone, base + g * 2.2f + edge - (crack ? 4.0f : 0.0f));
    });
}

Texture make_metal_panel() {
    return generate("metal_panel", [](int x, int y) {
        const int px = x % 32, py = y % 32;
        const float g = grit(x, y, 31);
        if (px == 0 || py == 0) return shade(kRampSlate, 2.0f);
        if (px == 1 || py == 1) return shade(kRampSlate, 10.0f + g);
        const bool rivet = (px == 4 || px == 28) && (py == 4 || py == 28);
        if (rivet) return shade(kRampSlate, 13.0f);
        // Rust streaks run down from the rivets.
        const bool streak = ((px >= 3 && px <= 5) || (px >= 27 && px <= 29)) && py > 5 &&
                            hashf(x, 0, 7) > 0.35f && vnoise(x, y, 4, 8) > 0.45f;
        if (streak) return shade(kRampRust, 5.0f + g * 2.0f);
        return shade(kRampSlate, 6.5f + g * 1.6f);
    });
}

Texture make_crate() {
    return generate("crate", [](int x, int y) {
        const float g = grit(x, y, 41);
        const bool frame = x < 5 || x >= 59 || y < 5 || y >= 59;
        const bool brace = std::abs(x - y) < 3 && !frame;
        if (frame || brace) {
            const bool bolt = frame && (x % 20 == 2) && (y % 20 == 2);
            return bolt ? shade(kRampBrass, 12.0f) : shade(kRampRust, 7.0f + g * 2.5f);
        }
        if (y % 9 == 0) return shade(kRampBrown, 2.0f);  // plank gaps
        return shade(kRampBrown, 7.0f + g * 2.0f + static_cast<float>(hash2(0, y / 9, 3) % 3) - 1.0f);
    });
}

Texture make_lamp() {
    return generate("lamp", [](int x, int y) {
        const bool frame = x < 6 || x >= 58 || y < 6 || y >= 58;
        if (frame) return shade(kRampSlate, (x < 3 || y < 3) ? 11.0f : 5.0f);
        // Fullbright glow, brightest in the middle; grille bars are lit metal.
        if (y % 8 == 0) return shade(kRampSlate, 4.0f);
        const float dx = static_cast<float>(x - 32), dy = static_cast<float>(y - 32);
        const float d = std::sqrt(dx * dx + dy * dy);
        return ramp_color(kRampFire, std::clamp(15 - static_cast<int>(d / 3.0f), 4, 15));
    });
}

Texture make_rust_floor() {
    return generate("rust_floor", [](int x, int y) {
        const float g = grit(x, y, 51);
        // Diamond-plate bumps.
        const int u = (x + y) % 8, v = (x - y + 64) % 8;
        const bool bump = (u < 2 && (y / 4) % 2 == 0) || (v < 2 && (y / 4) % 2 == 1);
        return shade(kRampRust, 6.0f + g * 2.0f + (bump ? 2.5f : 0.0f));
    });
}

Texture make_stone() {
    return generate("stone", [](int x, int y) {
        const float g = grit(x, y, 61);
        const float big = vnoise(x, y, 32, 62);
        return shade(kRampGrey, 6.0f + g * 2.5f + (big - 0.5f) * 3.0f);
    });
}

Texture make_missing() {
    return generate("missing", [](int x, int y) {
        return ((x / 16 + y / 16) % 2) ? shade(kRampMauve, 11.0f) : shade(kRampGrey, 1.0f);
    });
}

Texture make_sky() {
    Texture t;
    t.name = "sky";
    t.width = 256;
    t.height = 128;
    t.mips[0].assign(static_cast<std::size_t>(t.width * t.height), 0);
    for (int y = 0; y < 128; ++y) {
        for (int x = 0; x < 128; ++x) {
            // Front: torn grey-violet clouds, holes where the noise is low.
            const float n = vnoise(x, y, 32, 71) * 0.6f + vnoise(x, y, 16, 72) * 0.3f + grit(x, y, 73) * 0.1f;
            std::uint8_t front = 0;
            if (n > 0.5f) front = shade(kRampMauve, 4.0f + (n - 0.5f) * 18.0f);
            t.mips[0][static_cast<std::size_t>(y * 256 + x)] = front;
            // Back: deep blue night with faint banding.
            const float b = vnoise(x, y, 64, 74) * 0.7f + vnoise(x, y, 16, 75) * 0.3f;
            t.mips[0][static_cast<std::size_t>(y * 256 + 128 + x)] = shade(kRampDeepBlue, 2.0f + b * 6.0f);
        }
    }
    return t;
}

Texture make_slime() {
    return generate("*slime", [](int x, int y) {
        const float n = vnoise(x, y, 16, 81) * 0.7f + vnoise(x, y, 8, 82) * 0.3f;
        const float bubble = hashf(x / 4, y / 4, 83) > 0.93f ? 3.0f : 0.0f;
        return shade(kRampMoss, 5.0f + n * 7.0f + bubble);
    });
}

}  // namespace

std::vector<Texture> make_procedural_textures(const Palette& pal) {
    std::vector<Texture> out;
    out.push_back(make_brick());
    out.push_back(make_floor_tiles());
    out.push_back(make_metal_panel());
    out.push_back(make_crate());
    out.push_back(make_lamp());
    out.push_back(make_rust_floor());
    out.push_back(make_stone());
    out.push_back(make_missing());
    for (auto& t : out) build_mips(t, pal);
    out.push_back(make_sky());  // the sky is sampled from mip 0 directly
    out.push_back(make_slime());
    build_mips(out[out.size() - 2], pal);
    build_mips(out.back(), pal);
    return out;
}

}  // namespace gv
