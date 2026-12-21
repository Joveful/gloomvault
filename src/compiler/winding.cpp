#include "compiler/winding.h"

#include <cmath>

namespace gv::compiler {

Winding base_winding(const DPlane& p) {
    constexpr double kSize = 65536.0;
    const DVec3 n = p.normal;
    // Pick an up vector not parallel to the normal.
    DVec3 up = std::abs(n.z) > 0.7 ? DVec3{1, 0, 0} : DVec3{0, 0, 1};
    up = normalize(up - n * dot(up, n));
    const DVec3 right = cross(up, n);
    const DVec3 org = n * p.dist;
    return {org - right * kSize + up * kSize, org + right * kSize + up * kSize,
            org + right * kSize - up * kSize, org - right * kSize - up * kSize};
}

Side classify(const Winding& w, const DPlane& p, double eps) {
    bool front = false, back = false;
    for (const DVec3& v : w) {
        const double d = p.distance_to(v);
        if (d > eps) front = true;
        if (d < -eps) back = true;
    }
    if (front && back) return Side::Cross;
    if (front) return Side::Front;
    if (back) return Side::Back;
    return Side::On;
}

void split(const Winding& w, const DPlane& p, Winding& front, Winding& back, double eps) {
    front.clear();
    back.clear();
    const std::size_t n = w.size();
    std::vector<double> dists(n);
    std::vector<int> sides(n);  // 1 front, -1 back, 0 on
    bool any_front = false, any_back = false;
    for (std::size_t i = 0; i < n; ++i) {
        dists[i] = p.distance_to(w[i]);
        sides[i] = dists[i] > eps ? 1 : dists[i] < -eps ? -1 : 0;
        any_front |= sides[i] == 1;
        any_back |= sides[i] == -1;
    }
    if (!any_back) {
        if (any_front) front = w;
        return;
    }
    if (!any_front) {
        back = w;
        return;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const std::size_t j = (i + 1) % n;
        const DVec3 p1 = w[i];
        if (sides[i] == 0) {
            front.push_back(p1);
            back.push_back(p1);
            continue;
        }
        (sides[i] == 1 ? front : back).push_back(p1);
        if (sides[j] == 0 || sides[j] == sides[i]) continue;
        const DVec3 p2 = w[j];
        const double t = dists[i] / (dists[i] - dists[j]);
        DVec3 mid = p1 + (p2 - p1) * t;
        // Exact on axial planes avoids drift.
        for (int a = 0; a < 3; ++a) {
            if (p.normal[a] == 1.0) mid[a] = p.dist;
            else if (p.normal[a] == -1.0) mid[a] = -p.dist;
        }
        front.push_back(mid);
        back.push_back(mid);
    }
    if (front.size() < 3) front.clear();
    if (back.size() < 3) back.clear();
}

Winding clip_keep_back(const Winding& w, const DPlane& p, double eps) {
    Winding f, b;
    split(w, p, f, b, eps);
    if (b.empty() && f.empty()) return w;  // entirely on the plane: keep
    return b;
}

double area(const Winding& w) {
    DVec3 total;
    for (std::size_t i = 2; i < w.size(); ++i) total = total + cross(w[i - 1] - w[0], w[i] - w[0]);
    return length(total) * 0.5;
}

DVec3 center(const Winding& w) {
    DVec3 c;
    for (const DVec3& v : w) c = c + v;
    return w.empty() ? c : c * (1.0 / static_cast<double>(w.size()));
}

bool plane_from_points(DVec3 p0, DVec3 p1, DVec3 p2, DPlane& out) {
    const DVec3 n = cross(p2 - p0, p1 - p0);
    const double len = length(n);
    if (len < 1e-9) return false;
    out.normal = n * (1.0 / len);
    // Snap nearly axial normals: keeps axial planes exact.
    for (int a = 0; a < 3; ++a) {
        if (std::abs(out.normal[a] - 1.0) < 1e-9) out.normal = {}, out.normal[a] = 1.0;
        else if (std::abs(out.normal[a] + 1.0) < 1e-9) out.normal = {}, out.normal[a] = -1.0;
    }
    out.dist = dot(out.normal, p0);
    return true;
}

}  // namespace gv::compiler
