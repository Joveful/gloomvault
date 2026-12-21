#pragma once

#include <string>
#include <vector>

#include "compiler/light.h"
#include "core/map_parser.h"
#include "render/world.h"

namespace gv::compiler {

struct CompileOptions {
    bool lighting = true;  // false: faces are fullbright (fast iteration on geometry)
    LightOptions light;
};

struct CompileStats {
    int brushes = 0;
    int brush_faces = 0;  // visible brush sides before CSG
    int csg_faces = 0;    // after removing hidden parts
    int bsp_faces = 0;    // after BSP splits
    int nodes = 0;
    int leaves = 0;
    int portals = 0;
    int outside_faces_removed = 0;
    int final_faces = 0;
    int lights = 0;
    int models = 0;  // brush entities
    bool leaked = false;
    LightStats light;
};

struct CompileResult {
    World world;  // textures not attached: call attach_textures() before rendering
    CompileStats stats;
    std::vector<std::string> warnings;
    std::string error;  // non-empty: compile failed
    bool ok() const { return error.empty(); }
};

CompileResult compile_map(const MapParseResult& map, const CompileOptions& options = {});

}  // namespace gv::compiler
