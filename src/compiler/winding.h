#pragma once

// Double-precision geometry for the level compiler.

#include <cmath>
#include <vector>

namespace gv::compiler {

struct DVec3 {
    double x = 0, y = 0, z = 0;
    DVec3 operator+(DVec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    DVec3 operator-(DVec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    DVec3 operator-() const { return {-x, -y, -z}; }
    DVec3 operator*(double s) const { return {x * s, y * s, z * s}; }
    double operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
    double& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
};

inline double dot(DVec3 a, DVec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline DVec3 cross(DVec3 a, DVec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline double length(DVec3 v) { return std::sqrt(dot(v, v)); }
inline DVec3 normalize(DVec3 v) {
    const double l = length(v);
    return l > 0 ? v * (1.0 / l) : DVec3{};
}

// dot(normal, p) = dist; front side is where dot(normal, p) > dist.
struct DPlane {
    DVec3 normal;
    double dist = 0;
    double distance_to(DVec3 p) const { return dot(normal, p) - dist; }
    DPlane flipped() const { return {-normal, -dist}; }
};

constexpr double kOnEpsilon = 0.05;

using Winding = std::vector<DVec3>;

enum class Side { Front, Back, On, Cross };

// A huge square lying on the plane.
Winding base_winding(const DPlane& p);
Side classify(const Winding& w, const DPlane& p, double eps = kOnEpsilon);
// Splits w by p. Points on the plane go to both sides. Either output may be empty.
void split(const Winding& w, const DPlane& p, Winding& front, Winding& back, double eps = kOnEpsilon);
// Keeps the part of w behind p (dot(n, x) <= dist).
Winding clip_keep_back(const Winding& w, const DPlane& p, double eps = kOnEpsilon);
double area(const Winding& w);
DVec3 center(const Winding& w);
// Plane through three map points, normal = (p2-p0) x (p1-p0) normalized (Quake/TrenchBroom).
bool plane_from_points(DVec3 p0, DVec3 p1, DVec3 p2, DPlane& out);

}  // namespace gv::compiler
