#pragma once

#include <string>
#include <vector>

#include "render/world.h"

namespace gv::compiler {

struct LightOptions {
    bool extra_samples = true;  // 2x2 samples per luxel: softer shadow edges
    int threads = 0;            // 0 = one per CPU core
};

struct LightStats {
    long long luxels = 0;
    long long rays = 0;
    int nudged_samples = 0;  // samples moved out of solid space
    int style_overflows = 0; // faces hit by more than kMaxFaceStyles styles
};

// True if the segment a-b passes through a solid BSP leaf.
bool trace_blocked(const World& w, Vec3 a, Vec3 b);

// Computes shadowed lightmaps for every face from w.lights and w.ambient.
// Requires the BSP (nodes/leaves) for shadow rays.
LightStats light_world(World& w, const LightOptions& options = {});

}  // namespace gv::compiler
