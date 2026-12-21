#pragma once

#include <filesystem>
#include <string>

#include "render/world.h"

namespace gv {

// Binary compiled level (.lvl). Textures are stored by name and attached at load time.
bool save_level(const World& w, const std::filesystem::path& path, std::string* error = nullptr);
bool load_level(const std::filesystem::path& path, World& out, std::string* error = nullptr);

}  // namespace gv
