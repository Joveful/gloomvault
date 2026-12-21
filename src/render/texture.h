#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/palette.h"

namespace gv {

constexpr int kMipLevels = 4;

// Palettized texture with 4 mip levels. Width and height are powers of two.
struct Texture {
    std::string name;
    int width = 0, height = 0;
    std::array<std::vector<std::uint8_t>, kMipLevels> mips;

    int mip_width(int m) const { return width >> m; }
    int mip_height(int m) const { return height >> m; }
    // Wraps coordinates (negative included).
    std::uint8_t texel(int m, int s, int t) const {
        const int w = mip_width(m), h = mip_height(m);
        return mips[static_cast<std::size_t>(m)]
                   [static_cast<std::size_t>((t & (h - 1)) * w + (s & (w - 1)))];
    }
};

// Fills mips[1..3] from mips[0] by averaging 2x2 blocks in RGB. Blocks that are mostly
// fullbright stay fullbright so glowing details survive at distance.
void build_mips(Texture& tex, const Palette& pal);

// Liquids are named with a leading '*' (like the era's tools); "sky" faces show the sky.
inline bool is_liquid_texture(const std::string& name) {
    const std::size_t slash = name.find_last_of('/');
    return name.size() > (slash == std::string::npos ? 0 : slash + 1) &&
           name[slash == std::string::npos ? 0 : slash + 1] == '*';
}
inline bool is_sky_texture(const std::string& name) {
    const std::size_t slash = name.find_last_of('/');
    return name.substr(slash == std::string::npos ? 0 : slash + 1) == "sky";
}

// The built-in procedural texture set used until real art exists.
std::vector<Texture> make_procedural_textures(const Palette& pal);

enum ProcTexture : int {
    kTexBrick,
    kTexFloorTiles,
    kTexMetalPanel,
    kTexCrate,
    kTexLamp,
    kTexRustFloor,
    kTexStone,
    kTexMissing,  // checkerboard for unknown texture names
    kTexSky,      // 256x128: left half front clouds (0 = see through), right half far sky
    kTexSlime,    // "*slime": liquids start with '*' and draw with a turbulent warp
    kProcTextureCount,
};

}  // namespace gv
