#pragma once

// Low-poly flat-shaded models built from boxes in code: monsters, projectiles and the
// view weapon. Each face has one palette color, lit through the colormap by the light
// under the model plus a fixed directional term, like the era's Gouraud-lit models
// (flat here: one shade per face).

#include <array>
#include <cstdint>
#include <vector>

#include "core/math.h"
#include "core/palette.h"

namespace gv {

struct MeshFace {
    std::array<Vec3, 4> v;  // convex, counter-clockwise seen from outside
    int count = 4;
    Vec3 normal;
    std::uint8_t color = 0;
};

struct Mesh {
    std::vector<MeshFace> faces;
    int light = kLightIdentity;  // colormap level of the light around it
    bool view_model = false;     // drawn last, over everything
};

// Rigid transform: columns x, y, z and origin o.
struct Xform {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
    Vec3 o;

    Vec3 dir(Vec3 v) const { return x * v.x + y * v.y + z * v.z; }
    Vec3 apply(Vec3 v) const { return o + dir(v); }
    Xform operator*(const Xform& c) const { return {dir(c.x), dir(c.y), dir(c.z), apply(c.o)}; }

    static Xform translate(Vec3 t) {
        Xform r;
        r.o = t;
        return r;
    }
    static Xform rot_z(float deg);  // yaw
    static Xform rot_y(float deg);  // pitch (positive tips +x down)
    static Xform rot_x(float deg);  // roll
};

// Adds an axis-aligned (in the transform's frame) box. `top` colors the +z face if non-zero.
void add_box(Mesh& m, const Xform& xf, Vec3 mins, Vec3 maxs, std::uint8_t color, std::uint8_t top = 0);

// Glowing point or spark: drawn as a small square, depth tested.
struct Particle {
    Vec3 origin;
    std::uint8_t color = 0;
    float size = 1.0f;  // world units
};

}  // namespace gv
