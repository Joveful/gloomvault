#pragma once

#include <cstdint>
#include <vector>

namespace gv {

// Small palettized picture; index 0 is transparent. Used for HUD icons and, until real
// models exist, the floating item sprites.
struct Icon {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
    std::uint8_t at(int x, int y) const {
        return pixels[static_cast<std::size_t>(y * width + x)];
    }
};

enum IconId : int {
    kIconHealth,
    kIconMegaHealth,
    kIconArmor,
    kIconKeyBronze,
    kIconKeyIron,
    kIconShells,
    kIconRivets,
    kIconPitch,
    kIconCount,
};

const Icon& icon(IconId id);

// Big status-bar digits, 0-9 (index 10 is a minus sign).
const Icon& big_digit(int digit, bool alert);

}  // namespace gv
