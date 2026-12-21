#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

namespace gv {

constexpr int kScreenWidth = 320;
constexpr int kScreenHeight = 240;

// 8-bit palettized frame. Converted to RGB only at present time.
struct Framebuffer {
    int width = kScreenWidth;
    int height = kScreenHeight;
    std::vector<std::uint8_t> pixels =
        std::vector<std::uint8_t>(static_cast<std::size_t>(kScreenWidth * kScreenHeight));

    std::uint8_t* row(int y) { return pixels.data() + static_cast<std::size_t>(y) * width; }
    void clear(std::uint8_t color) { std::fill(pixels.begin(), pixels.end(), color); }
};

}  // namespace gv
