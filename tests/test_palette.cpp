#include "check.h"
#include "core/palette.h"

namespace {

int luma(gv::Rgb c) { return 3 * c.r + 4 * c.g + 2 * c.b; }

const gv::Palette& pal() {
    static const gv::Palette p = gv::make_default_palette();
    return p;
}
const gv::Colormap& cmap() {
    static const gv::Colormap c = gv::build_colormap(pal());
    return c;
}

}  // namespace

TEST_CASE("ramps go from dark to bright") {
    for (int ramp = 0; ramp < 16; ++ramp) {
        for (int s = 1; s < gv::kRampLength; ++s) {
            CHECK(luma(pal().colors[gv::ramp_color(ramp, s)]) >=
                  luma(pal().colors[gv::ramp_color(ramp, s - 1)]));
        }
    }
}

TEST_CASE("nearest_lit_color finds exact palette entries") {
    for (int c = 0; c < gv::kFullbrightStart; ++c) {
        const gv::Rgb want = pal().colors[static_cast<std::size_t>(c)];
        const gv::Rgb got = pal().colors[gv::nearest_lit_color(pal(), want.r, want.g, want.b)];
        CHECK(got.r == want.r && got.g == want.g && got.b == want.b);
    }
}

TEST_CASE("colormap identity level returns the same color") {
    for (int c = 0; c < gv::kPaletteSize; ++c) {
        CHECK(cmap().shade(gv::kLightIdentity, static_cast<std::uint8_t>(c)) == c);
    }
}

TEST_CASE("fullbright colors ignore light") {
    for (int light = 0; light < gv::kLightLevels; ++light) {
        for (int c = gv::kFullbrightStart; c < gv::kPaletteSize; ++c) {
            CHECK(cmap().shade(light, static_cast<std::uint8_t>(c)) == c);
        }
    }
}

TEST_CASE("darker light never maps to a brighter color") {
    for (int c = 0; c < gv::kFullbrightStart; ++c) {
        const auto cc = static_cast<std::uint8_t>(c);
        const int base = luma(pal().colors[cc]);
        CHECK(luma(pal().colors[cmap().shade(0, cc)]) <= base);
        CHECK(luma(pal().colors[cmap().shade(16, cc)]) <= base);
        CHECK(luma(pal().colors[cmap().shade(63, cc)]) >= base);
    }
}

TEST_CASE("light 0 maps everything lit to near black") {
    for (int c = 0; c < gv::kFullbrightStart; ++c) {
        const gv::Rgb out = pal().colors[cmap().shade(0, static_cast<std::uint8_t>(c))];
        CHECK(out.r < 24 && out.g < 24 && out.b < 24);
    }
}
