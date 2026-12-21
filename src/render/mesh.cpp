#include "render/mesh.h"

#include <cmath>

namespace gv {

Xform Xform::rot_z(float deg) {
    const float r = deg_to_rad(deg), c = std::cos(r), s = std::sin(r);
    Xform x;
    x.x = {c, s, 0};
    x.y = {-s, c, 0};
    return x;
}

Xform Xform::rot_y(float deg) {
    const float r = deg_to_rad(deg), c = std::cos(r), s = std::sin(r);
    Xform x;
    x.x = {c, 0, -s};
    x.z = {s, 0, c};
    return x;
}

Xform Xform::rot_x(float deg) {
    const float r = deg_to_rad(deg), c = std::cos(r), s = std::sin(r);
    Xform x;
    x.y = {0, c, s};
    x.z = {0, -s, c};
    return x;
}

void add_box(Mesh& m, const Xform& xf, Vec3 a, Vec3 b, std::uint8_t color, std::uint8_t top) {
    const auto P = [&](float x, float y, float z) { return xf.apply({x, y, z}); };
    const auto face = [&](Vec3 n, Vec3 p0, Vec3 p1, Vec3 p2, Vec3 p3, std::uint8_t c) {
        MeshFace f;
        f.v = {p0, p1, p2, p3};
        f.normal = normalize(xf.dir(n));  // transforms may scale
        f.color = c;
        m.faces.push_back(f);
    };
    // Counter-clockwise seen from outside each face.
    face({0, 0, 1}, P(a.x, a.y, b.z), P(b.x, a.y, b.z), P(b.x, b.y, b.z), P(a.x, b.y, b.z), top ? top : color);
    face({0, 0, -1}, P(a.x, a.y, a.z), P(a.x, b.y, a.z), P(b.x, b.y, a.z), P(b.x, a.y, a.z), color);
    face({1, 0, 0}, P(b.x, a.y, a.z), P(b.x, b.y, a.z), P(b.x, b.y, b.z), P(b.x, a.y, b.z), color);
    face({-1, 0, 0}, P(a.x, a.y, a.z), P(a.x, a.y, b.z), P(a.x, b.y, b.z), P(a.x, b.y, a.z), color);
    face({0, 1, 0}, P(a.x, b.y, a.z), P(a.x, b.y, b.z), P(b.x, b.y, b.z), P(b.x, b.y, a.z), color);
    face({0, -1, 0}, P(a.x, a.y, a.z), P(b.x, a.y, a.z), P(b.x, a.y, b.z), P(a.x, a.y, b.z), color);
}

}  // namespace gv
