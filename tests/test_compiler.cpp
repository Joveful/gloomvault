#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "check.h"
#include "compiler/compiler.h"
#include "compiler/winding.h"
#include "core/map_parser.h"
#include "render/level.h"

namespace c = gv::compiler;

namespace {

std::string read_file(const std::string& path) {
    std::ifstream f(path);
    std::stringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

c::CompileResult compile_file(const std::string& name) {
    return c::compile_map(gv::parse_map(read_file(std::string(GV_TEST_MAPS) + "/" + name)));
}

// One axis-aligned brush in Valve 220 syntax (outward plane points, as TrenchBroom writes).
std::string box_brush(int x0, int y0, int z0, int x1, int y1, int z1) {
    std::ostringstream o;
    const auto face = [&](int ax, int ay, int az, int bx, int by, int bz, int cx, int cy, int cz) {
        o << "( " << ax << ' ' << ay << ' ' << az << " ) ( " << bx << ' ' << by << ' ' << bz << " ) ( "
          << cx << ' ' << cy << ' ' << cz << " ) stone [ 1 0 0 0 ] [ 0 -1 0 0 ] 0 1 1\n";
    };
    o << "{\n";
    face(x1, y1, z1, x1 + 64, y1, z1, x1, y1 - 64, z1);  // +z
    face(x0, y0, z0, x0 + 64, y0, z0, x0, y0 + 64, z0);  // -z
    face(x1, y1, z1, x1, y1 + 64, z1, x1, y1, z1 - 64);  // +x
    face(x0, y0, z0, x0, y0 + 64, z0, x0, y0, z0 + 64);  // -x
    face(x1, y1, z1, x1 + 64, y1, z1, x1, y1, z1 + 64);  // +y
    face(x0, y0, z0, x0 + 64, y0, z0, x0, y0, z0 - 64);  // -y
    o << "}\n";
    return o.str();
}

double total_area(const gv::World& w) {
    double a = 0;
    for (const auto& f : w.faces) {
        c::Winding cw;
        for (const auto& v : f.verts) cw.push_back({v.x, v.y, v.z});
        a += c::area(cw);
    }
    return a;
}

c::CompileResult compile_brushes(const std::string& brushes) {
    // No point entities: the outside fill is skipped, so outward faces stay (area tests).
    return c::compile_map(gv::parse_map("{\n\"classname\" \"worldspawn\"\n" + brushes + "}\n"));
}

}  // namespace

TEST_CASE("parse_map reads entities, keys and both face formats") {
    const auto r = gv::parse_map(R"(// comment
{
"classname" "worldspawn"
"message" "hello world"
{
( 0 0 64 ) ( 64 0 64 ) ( 0 -64 64 ) gv/stone [ 1 0 0 8 ] [ 0 -1 0 16 ] 0 1 1
( 0 0 0 ) ( 0 64 0 ) ( 64 0 0 ) brick 4 8 90 0.5 2
}
}
{
"classname" "light"
"origin" "1 2 3"
}
)");
    CHECK(r.ok());
    CHECK(r.entities.size() == 2);
    CHECK(r.entities[0].get("message") == "hello world");
    CHECK(r.entities[0].brushes.size() == 1);
    const auto& f0 = r.entities[0].brushes[0].faces[0];
    CHECK(f0.valve && f0.texture == "gv/stone" && f0.offset[1] == 16);
    const auto& f1 = r.entities[0].brushes[0].faces[1];
    CHECK(!f1.valve && f1.rotation == 90 && f1.scale[0] == 0.5);
    std::array<double, 3> o{};
    CHECK(r.entities[1].get_vec3("origin", o) && o[2] == 3);
}

TEST_CASE("parse_map reports errors with a line number") {
    const auto r = gv::parse_map("{\n\"classname\" \"worldspawn\"\n{\n( 0 0 ) bad\n}\n}\n");
    CHECK(!r.ok());
    CHECK(r.error.find("line 4") != std::string::npos);
}

TEST_CASE("winding split conserves area") {
    const c::DPlane floor{{0, 0, 1}, 0};
    c::Winding w = c::base_winding(floor);
    w = c::clip_keep_back(w, {{1, 0, 0}, 64});
    w = c::clip_keep_back(w, {{-1, 0, 0}, 0});
    w = c::clip_keep_back(w, {{0, 1, 0}, 64});
    w = c::clip_keep_back(w, {{0, -1, 0}, 0});
    CHECK(std::abs(c::area(w) - 4096.0) < 1e-6);
    c::Winding f, b;
    c::split(w, {{1, 0, 0}, 16}, f, b);
    CHECK(std::abs(c::area(f) - 3072.0) < 1e-6);
    CHECK(std::abs(c::area(b) - 1024.0) < 1e-6);
    CHECK(c::classify(w, {{0, 0, 1}, 0}) == c::Side::On);
}

TEST_CASE("a single brush gives six outward faces") {
    const auto r = compile_brushes(box_brush(0, 0, 0, 64, 64, 64));
    CHECK(r.ok());
    CHECK(r.world.faces.size() == 6);
    CHECK(std::abs(total_area(r.world) - 6 * 4096.0) < 0.01);
    for (const auto& f : r.world.faces) {
        // Every face's plane points away from the box center.
        CHECK(f.plane.distance_to({32, 32, 32}) < 0);
    }
}

TEST_CASE("CSG: overlapping brushes keep only the union's surface") {
    const auto r = compile_brushes(box_brush(0, 0, 0, 64, 64, 64) + box_brush(32, 0, 0, 96, 64, 64));
    CHECK(r.ok());
    // Union is a 96x64x64 box.
    CHECK(std::abs(total_area(r.world) - 2 * (96 * 64 + 96 * 64 + 64 * 64)) < 0.5);
}

TEST_CASE("CSG: touching brushes drop the shared faces") {
    const auto r = compile_brushes(box_brush(0, 0, 0, 64, 64, 64) + box_brush(0, 0, 64, 64, 64, 128));
    CHECK(std::abs(total_area(r.world) - 2 * (64 * 64 + 2 * 64 * 128)) < 0.5);
}

TEST_CASE("CSG: identical brushes keep one copy of each face") {
    const auto r = compile_brushes(box_brush(0, 0, 0, 64, 64, 64) + box_brush(0, 0, 0, 64, 64, 64));
    CHECK(std::abs(total_area(r.world) - 6 * 4096.0) < 0.5);
}

TEST_CASE("sealed room: no leak, outside faces removed, BSP point contents") {
    const auto r = compile_file("box.map");
    CHECK(r.ok());
    CHECK(!r.stats.leaked);
    CHECK(r.stats.outside_faces_removed > 0);
    // Only the 6 inner faces of the room remain: 256x256 floor/ceiling, 256x128 walls.
    CHECK(r.world.faces.size() == 6);
    CHECK(std::abs(total_area(r.world) - (2 * 256 * 256 + 4 * 256 * 128)) < 0.5);
    const auto& w = r.world;
    CHECK(w.leaves[static_cast<std::size_t>(w.leaf_at({0, 0, 64}))].contents == gv::kContentsEmpty);
    CHECK(w.leaves[static_cast<std::size_t>(w.leaf_at({0, 0, -8}))].contents == gv::kContentsSolid);
    CHECK(w.leaves[static_cast<std::size_t>(w.leaf_at({136, 0, 64}))].contents == gv::kContentsSolid);
    CHECK(w.spawn_origin.z == 24.0f);
    CHECK(w.lights.size() == 1);
}

TEST_CASE("missing wall is reported as a leak") {
    const auto r = compile_file("leak.map");
    CHECK(r.ok());
    CHECK(r.stats.leaked);
    bool warned = false;
    for (const auto& msg : r.warnings) warned |= msg.find("LEAK") != std::string::npos;
    CHECK(warned);
}

TEST_CASE("faces face open space: camera inside sees every face front-on") {
    const auto r = compile_file("box.map");
    for (const auto& f : r.world.faces) CHECK(f.plane.distance_to({0, 0, 64}) > 0);
}

TEST_CASE(".lvl save/load round trip") {
    auto r = compile_file("box.map");
    const auto path = std::filesystem::temp_directory_path() / "gv_roundtrip.lvl";
    std::string err;
    CHECK(gv::save_level(r.world, path, &err));
    gv::World loaded;
    CHECK(gv::load_level(path, loaded, &err));
    CHECK(loaded.faces.size() == r.world.faces.size());
    CHECK(loaded.nodes.size() == r.world.nodes.size());
    CHECK(loaded.leaves.size() == r.world.leaves.size());
    CHECK(loaded.texture_names == r.world.texture_names);
    CHECK(loaded.entities == r.world.entities);
    CHECK(loaded.faces[0].lightmap == r.world.faces[0].lightmap);
    std::filesystem::remove(path);
}

TEST_CASE("load_level rejects garbage") {
    const auto path = std::filesystem::temp_directory_path() / "gv_garbage.lvl";
    {
        std::ofstream f(path, std::ios::binary);
        f << "GVLV\x01\0\0\0\xff\xff\xff\xff";
    }
    gv::World w;
    std::string err;
    CHECK(!gv::load_level(path, w, &err));
    CHECK(!err.empty());
    std::filesystem::remove(path);
}

namespace {

// Light (style slot `slot`) of the floor (z = 0, facing up) at world (x, y).
int floor_light(const gv::World& w, float x, float y, int slot = 0) {
    for (const auto& f : w.faces) {
        if (f.plane.normal.z < 0.99f || std::abs(f.plane.dist) > 0.01f) continue;
        float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
        for (const auto& v : f.verts) {
            x0 = std::min(x0, v.x), x1 = std::max(x1, v.x);
            y0 = std::min(y0, v.y), y1 = std::max(y1, v.y);
        }
        if (x < x0 || x > x1 || y < y0 || y > y1 || slot >= f.num_styles) continue;
        const gv::Vec3 p{x, y, 0};
        const int lx = static_cast<int>(std::lround((f.s_at(p) - static_cast<float>(f.tex_min[0])) / gv::kLuxelSize));
        const int ly = static_cast<int>(std::lround((f.t_at(p) - static_cast<float>(f.tex_min[1])) / gv::kLuxelSize));
        return f.lightmap[static_cast<std::size_t>(slot) * f.lightmap_size() +
                          static_cast<std::size_t>(ly * f.lm_width + lx)];
    }
    return -1;
}

}  // namespace

TEST_CASE("trace_blocked: open room vs through a wall") {
    const auto r = compile_file("box.map");
    CHECK(!c::trace_blocked(r.world, {-100, -100, 10}, {100, 100, 110}));
    CHECK(c::trace_blocked(r.world, {0, 0, 64}, {300, 0, 64}));
    CHECK(c::trace_blocked(r.world, {0, 0, 64}, {0, 0, -40}));
}

TEST_CASE("lighting: a pillar casts a shadow on the floor") {
    const auto r = compile_file("shadow.map");
    CHECK(r.ok());
    const int lit = floor_light(r.world, 100, 100);
    const int shadowed = floor_light(r.world, 100, 0);
    const int near_light = floor_light(r.world, -192, 0);
    CHECK(lit > 0 && shadowed > 0 && near_light > 0);
    CHECK(shadowed <= 8);          // only ambient (4) reaches behind the pillar
    CHECK(lit > shadowed + 100);   // the unblocked spot at a similar distance is bright
    CHECK(near_light > lit);
}

TEST_CASE("lighting: styled lights get their own lightmap") {
    const auto r = compile_file("shadow.map");
    bool found = false;
    for (const auto& f : r.world.faces) {
        if (f.num_styles == 2) {
            found = true;
            CHECK(f.styles[0] == 0);
            CHECK(f.styles[1] == 2);
            CHECK(f.lightmap.size() == 2 * f.lightmap_size());
        }
    }
    CHECK(found);
    // The styled light lights the floor near it in slot 1, not slot 0.
    CHECK(floor_light(r.world, 200, 96, 1) > 50);
}

TEST_CASE("lighting: every face gets a steady style and valid lightmaps") {
    const auto r = compile_file("box.map");
    for (const auto& f : r.world.faces) {
        CHECK(f.num_styles >= 1);
        CHECK(f.styles[0] == 0);
        CHECK(f.lightmap.size() == f.lightmap_size() * static_cast<std::size_t>(f.num_styles));
    }
}
