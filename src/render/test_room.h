#pragma once

#include "core/palette.h"
#include "render/world.h"

namespace gv {

// Hardcoded milestone-2 level: a hall with pillars, a raised platform, crates and lamps.
// Replaced by compiled .lvl files in milestone 3.
World make_test_room(const Palette& pal);

}  // namespace gv
