#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

namespace gv {

// Writes an 8-bit RGB PNG (uncompressed deflate blocks: no zlib dependency).
bool write_png_rgb(const std::filesystem::path& path, int width, int height,
                   const std::vector<std::uint8_t>& rgb);

}  // namespace gv
