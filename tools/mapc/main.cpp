// mapc: compiles a TrenchBroom .map into a Gloomvault .lvl.
//
//   mapc [-fast] [-nolight] input.map [output.lvl]   (default output: input with .lvl)
//       -fast     one light sample per luxel instead of 2x2 (harder shadow edges)
//       -nolight  skip lighting: everything fullbright
//   mapc --export-textures <dir>      writes the built-in textures as PNGs for TrenchBroom

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include "compiler/compiler.h"
#include "core/map_parser.h"
#include "core/palette.h"
#include "core/png.h"
#include "render/level.h"
#include "render/texture.h"

namespace fs = std::filesystem;

static int export_textures(const fs::path& dir) {
    const gv::Palette pal = gv::make_default_palette();
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (const gv::Texture& t : gv::make_procedural_textures(pal)) {
        std::vector<std::uint8_t> rgb;
        rgb.reserve(t.mips[0].size() * 3);
        for (std::uint8_t c : t.mips[0]) {
            rgb.push_back(pal.colors[c].r);
            rgb.push_back(pal.colors[c].g);
            rgb.push_back(pal.colors[c].b);
        }
        const fs::path out = dir / (t.name + ".png");
        if (!gv::write_png_rgb(out, t.width, t.height, rgb)) {
            std::fprintf(stderr, "failed to write %s\n", out.string().c_str());
            return 1;
        }
        std::printf("wrote %s\n", out.string().c_str());
    }
    return 0;
}

int main(int argc, char** argv) {
    if (argc >= 3 && std::strcmp(argv[1], "--export-textures") == 0) return export_textures(argv[2]);
    gv::compiler::CompileOptions options;
    std::vector<std::string> files;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        if (a == "-fast") options.light.extra_samples = false;
        else if (a == "-nolight") options.lighting = false;
        else if (!a.empty() && a[0] == '-') files.clear(), files.push_back("?");
        else files.push_back(a);
    }
    if (files.empty() || files.size() > 2 || files[0] == "?") {
        std::fprintf(stderr, "usage: mapc [-fast] [-nolight] input.map [output.lvl]\n"
                             "       mapc --export-textures <dir>\n");
        return 2;
    }
    const fs::path in = files[0];
    fs::path out = files.size() == 2 ? fs::path(files[1]) : fs::path(in).replace_extension(".lvl");

    std::ifstream f(in);
    if (!f) {
        std::fprintf(stderr, "mapc: cannot open %s\n", in.string().c_str());
        return 1;
    }
    std::stringstream ss;
    ss << f.rdbuf();

    const auto t0 = std::chrono::steady_clock::now();
    const gv::MapParseResult map = gv::parse_map(ss.str());
    const gv::compiler::CompileResult r = gv::compiler::compile_map(map, options);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();

    for (const auto& w : r.warnings) std::fprintf(stderr, "%s: warning: %s\n", in.string().c_str(), w.c_str());
    if (!r.ok()) {
        std::fprintf(stderr, "%s: error: %s\n", in.string().c_str(), r.error.c_str());
        return 1;
    }
    const auto& s = r.stats;
    std::printf("%s: %d brushes, %d sides -> %d after CSG -> %d after BSP, %d outside removed -> %d faces\n",
                in.filename().string().c_str(), s.brushes, s.brush_faces, s.csg_faces, s.bsp_faces,
                s.outside_faces_removed, s.final_faces);
    std::printf("  %d nodes, %d leaves, %d portals, %d brush entities%s\n", s.nodes, s.leaves, s.portals,
                s.models, s.leaked ? ", LEAKED" : "");
    std::printf("  %d lights: %lld luxels, %lld shadow rays, %d samples nudged out of walls\n", s.lights,
                s.light.luxels, s.light.rays, s.light.nudged_samples);
    std::printf("  %.2fs\n", secs);

    std::string err;
    if (!gv::save_level(r.world, out, &err)) {
        std::fprintf(stderr, "mapc: %s\n", err.c_str());
        return 1;
    }
    std::printf("  wrote %s\n", out.string().c_str());
    return 0;
}
