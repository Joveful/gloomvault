#include "render/test_room.h"

namespace gv {

namespace {

struct BoxTextures {
    int side, top, bottom;
};

// Adds the 6 faces of an axis-aligned box. `inward` faces point into the box (room shells).
void add_box(World& w, Vec3 mn, Vec3 mx, BoxTextures tex, bool inward) {
    struct Side {
        Vec3 normal;
        Vec3 v[4];
    };
    const Side sides[6] = {
        {{1, 0, 0}, {{mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z}, {mx.x, mn.y, mx.z}}},
        {{-1, 0, 0}, {{mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z}, {mn.x, mx.y, mn.z}}},
        {{0, 1, 0}, {{mn.x, mx.y, mn.z}, {mn.x, mx.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}}},
        {{0, -1, 0}, {{mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mn.x, mn.y, mx.z}}},
        {{0, 0, 1}, {{mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}}},
        {{0, 0, -1}, {{mn.x, mn.y, mn.z}, {mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mn.y, mn.z}}},
    };
    for (const Side& s : sides) {
        Face f;
        f.verts.assign(std::begin(s.v), std::end(s.v));
        const Vec3 n = inward ? -s.normal : s.normal;
        f.plane = {n, dot(n, s.v[0])};
        // For inward shells the face pointing down is the ceiling, the one pointing up the floor.
        int texture = tex.side;
        if (n.z > 0.5f) texture = inward ? tex.bottom : tex.top;
        if (n.z < -0.5f) texture = inward ? tex.top : tex.bottom;
        f.tex = axial_texinfo(n, texture);
        w.faces.push_back(std::move(f));
    }
}

void add_lamp(World& w, Vec3 mn, Vec3 mx, Vec3 light_at, float intensity) {
    add_box(w, mn, mx, {kTexLamp, kTexMetalPanel, kTexMetalPanel}, false);
    w.lights.push_back({light_at, intensity});
}

}  // namespace

World make_test_room(const Palette& pal) {
    World w;
    w.textures = make_procedural_textures(pal);
    w.ambient = 6.0f;

    // Hall shell: floor tiles, brick walls, metal ceiling (top = ceiling for inward boxes).
    add_box(w, {-320, -256, 0}, {320, 256, 224}, {kTexBrick, kTexMetalPanel, kTexFloorTiles}, true);

    // Stone pillars.
    add_box(w, {-152, 72, 0}, {-104, 120, 224}, {kTexStone, kTexStone, kTexStone}, false);
    add_box(w, {-152, -120, 0}, {-104, -72, 224}, {kTexStone, kTexStone, kTexStone}, false);

    // Raised platform with a step.
    add_box(w, {160, -256, 0}, {320, -64, 48}, {kTexStone, kTexRustFloor, kTexStone}, false);
    add_box(w, {128, -256, 0}, {160, -64, 24}, {kTexStone, kTexRustFloor, kTexStone}, false);

    // Crates.
    add_box(w, {-288, 160, 0}, {-224, 224, 64}, {kTexCrate, kTexCrate, kTexCrate}, false);
    add_box(w, {-280, 172, 64}, {-232, 220, 112}, {kTexCrate, kTexCrate, kTexCrate}, false);
    add_box(w, {200, 120, 0}, {264, 184, 64}, {kTexCrate, kTexCrate, kTexCrate}, false);

    // Lamps (fullbright panels) with the point lights that make them "glow".
    add_lamp(w, {-32, 248, 128}, {32, 256, 168}, {0, 208, 148}, 300);
    add_lamp(w, {-320, -32, 128}, {-312, 32, 168}, {-272, 0, 148}, 280);
    add_lamp(w, {312, -192, 128}, {320, -128, 168}, {272, -160, 148}, 260);
    // Ceiling lamp: the glowing panel faces down.
    add_box(w, {-24, -24, 216}, {24, 24, 224}, {kTexMetalPanel, kTexMetalPanel, kTexLamp}, false);
    w.lights.push_back({{0, 0, 196}, 220});

    for (Face& f : w.faces) {
        compute_face_extents(f);
        compute_lightmap(f, w.lights, w.ambient);
    }
    return w;
}

}  // namespace gv
