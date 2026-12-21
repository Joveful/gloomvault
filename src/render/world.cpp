#include "render/world.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gv {

void compute_face_extents(Face& f) {
    float mins[2] = {std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
    float maxs[2] = {std::numeric_limits<float>::lowest(), std::numeric_limits<float>::lowest()};
    for (const Vec3& v : f.verts) {
        const float st[2] = {f.s_at(v), f.t_at(v)};
        for (int i = 0; i < 2; ++i) {
            mins[i] = std::min(mins[i], st[i]);
            maxs[i] = std::max(maxs[i], st[i]);
        }
    }
    for (int i = 0; i < 2; ++i) {
        // Small epsilon so faces lying exactly on a grid line don't grow an extra luxel.
        const int lo = static_cast<int>(std::floor((mins[i] + 0.01f) / kLuxelSize)) * kLuxelSize;
        const int hi = static_cast<int>(std::ceil((maxs[i] - 0.01f) / kLuxelSize)) * kLuxelSize;
        f.tex_min[i] = lo;
        f.extents[i] = std::max(kLuxelSize, hi - lo);
    }
    f.lm_width = f.extents[0] / kLuxelSize + 1;
    f.lm_height = f.extents[1] / kLuxelSize + 1;
}

Vec3 face_point_at(const Face& f, float s, float t) {
    // Solve dot(P,S) = s - so, dot(P,T) = t - to, dot(P,N) = dist (Cramer's rule).
    const Vec3 S = f.tex.s_axis, T = f.tex.t_axis, N = f.plane.normal;
    const Vec3 tn = cross(T, N), ns = cross(N, S), st = cross(S, T);
    const float det = dot(S, tn);
    const float b0 = s - f.tex.s_offset, b1 = t - f.tex.t_offset, b2 = f.plane.dist;
    return (tn * b0 + ns * b1 + st * b2) / det;
}

void compute_lightmap(Face& f, const std::vector<PointLight>& lights, float ambient) {
    f.num_styles = 1;
    f.styles = {0, 0, 0, 0};
    f.lightmap.assign(f.lightmap_size(), 0);
    for (int y = 0; y < f.lm_height; ++y) {
        for (int x = 0; x < f.lm_width; ++x) {
            const Vec3 p = face_point_at(f, static_cast<float>(f.tex_min[0] + x * kLuxelSize),
                                         static_cast<float>(f.tex_min[1] + y * kLuxelSize));
            float total = ambient;
            for (const PointLight& l : lights) {
                const Vec3 to_light = l.origin - p;
                const float d = length(to_light);
                if (d * l.falloff >= l.intensity) continue;
                const float cosang = d > 0.0f ? dot(to_light, f.plane.normal) / d : 1.0f;
                if (cosang <= 0.0f) continue;
                // Half Lambert, like the period light tools: grazing light isn't too dark.
                total += (l.intensity - d * l.falloff) * (0.5f + 0.5f * cosang);
            }
            f.lightmap[static_cast<std::size_t>(y * f.lm_width + x)] =
                static_cast<std::uint8_t>(std::clamp(total, 0.0f, 255.0f));
        }
    }
}

int World::leaf_at(Vec3 p) const {
    if (nodes.empty()) return 0;
    int n = 0;
    while (n >= 0) {
        const BspNode& node = nodes[static_cast<std::size_t>(n)];
        n = node.children[node.plane.distance_to(p) >= 0.0f ? 0 : 1];
    }
    return -1 - n;
}

namespace {

int light_below_r(const World& w, int node, Vec3 a, Vec3 b) {
    if (node < 0) return -1;
    const BspNode& n = w.nodes[static_cast<std::size_t>(node)];
    const float da = n.plane.distance_to(a), db = n.plane.distance_to(b);
    const int side = da < 0 ? 1 : 0;
    if ((db < 0) == (da < 0)) return light_below_r(w, n.children[side], a, b);
    const Vec3 mid = a + (b - a) * (da / (da - db));
    const int r = light_below_r(w, n.children[side], a, mid);
    if (r >= 0) return r;
    // The segment crosses this node's plane at mid: is it inside one of the node's faces?
    for (int i = 0; i < n.num_faces; ++i) {
        const Face& f = w.faces[static_cast<std::size_t>(n.first_face + i)];
        if (f.num_styles == 0) continue;
        const float ds = f.s_at(mid) - static_cast<float>(f.tex_min[0]);
        const float dt = f.t_at(mid) - static_cast<float>(f.tex_min[1]);
        if (ds < 0 || dt < 0 || ds > static_cast<float>(f.extents[0]) || dt > static_cast<float>(f.extents[1])) continue;
        const int lx = std::min(static_cast<int>(ds / kLuxelSize + 0.5f), f.lm_width - 1);
        const int ly = std::min(static_cast<int>(dt / kLuxelSize + 0.5f), f.lm_height - 1);
        // Every style at its normal brightness: lamps and flickers light things too.
        int sum = 0;
        const std::size_t plane = static_cast<std::size_t>(f.lm_width * f.lm_height);
        for (int st = 0; st < f.num_styles; ++st)
            sum += f.lightmap[static_cast<std::size_t>(st) * plane + static_cast<std::size_t>(ly * f.lm_width + lx)];
        return std::min(sum, 255);
    }
    return light_below_r(w, n.children[1 - side], mid, b);
}

}  // namespace

int World::light_below(Vec3 p) const {
    if (nodes.empty()) return -1;
    return light_below_r(*this, 0, p, p - Vec3{0, 0, 2048});
}

void attach_textures(World& w, const std::vector<Texture>& available) {
    const Texture* missing = nullptr;
    for (const Texture& t : available)
        if (t.name == "missing") missing = &t;
    w.textures.clear();
    for (const std::string& full : w.texture_names) {
        const std::size_t slash = full.find_last_of('/');
        const std::string name = slash == std::string::npos ? full : full.substr(slash + 1);
        const Texture* found = missing;
        for (const Texture& t : available)
            if (t.name == name) found = &t;
        w.textures.push_back(found ? *found : available.front());
    }
}

TexInfo axial_texinfo(Vec3 n, int texture, float s_offset, float t_offset) {
    const float ax = std::abs(n.x), ay = std::abs(n.y), az = std::abs(n.z);
    TexInfo ti;
    ti.texture = texture;
    ti.s_offset = s_offset;
    ti.t_offset = t_offset;
    if (az >= ax && az >= ay) {  // floor / ceiling
        ti.s_axis = {1, 0, 0};
        ti.t_axis = {0, -1, 0};
    } else if (ax >= ay) {  // wall facing +-X
        ti.s_axis = {0, 1, 0};
        ti.t_axis = {0, 0, -1};
    } else {  // wall facing +-Y
        ti.s_axis = {1, 0, 0};
        ti.t_axis = {0, 0, -1};
    }
    return ti;
}

}  // namespace gv
