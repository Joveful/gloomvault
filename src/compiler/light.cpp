#include "compiler/light.h"

#include "render/texture.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <thread>

namespace gv::compiler {

namespace {

bool blocked_r(const World& w, int node, Vec3 a, Vec3 b) {
    while (node >= 0) {
        const BspNode& n = w.nodes[static_cast<std::size_t>(node)];
        const float da = n.plane.distance_to(a);
        const float db = n.plane.distance_to(b);
        if (da >= 0.0f && db >= 0.0f) {
            node = n.children[0];
        } else if (da < 0.0f && db < 0.0f) {
            node = n.children[1];
        } else {
            // Crosses the plane: test the half nearer to `a` first, then the rest.
            const Vec3 mid = a + (b - a) * (da / (da - db));
            const int near_side = da >= 0.0f ? 0 : 1;
            if (blocked_r(w, n.children[near_side], a, mid)) return true;
            node = n.children[1 - near_side];
            a = mid;
        }
    }
    return w.leaves[static_cast<std::size_t>(-1 - node)].contents == kContentsSolid;
}

bool in_solid(const World& w, Vec3 p) {
    return w.leaves[static_cast<std::size_t>(w.leaf_at(p))].contents == kContentsSolid;
}

constexpr float kSampleOffset = 1.0f;  // samples sit just in front of the surface

struct FaceLighter {
    const World& w;
    const LightOptions& opt;

    void light(Face& f) {
        const std::string& name = w.texture_names[static_cast<std::size_t>(f.tex.texture)];
        if (is_sky_texture(name) || is_liquid_texture(name)) {
            f.num_styles = 0;  // drawn unlit: sky, glowing liquids
            f.lightmap.clear();
            return;
        }
        Vec3 centroid;
        for (const Vec3& v : f.verts) centroid += v;
        centroid = centroid / static_cast<float>(f.verts.size());
        const Vec3 normal = f.plane.normal;
        const Vec3 inside = centroid + normal * kSampleOffset;

        // Which lights can reach this face at all, and which styles they use.
        std::vector<int> styles = {0};
        std::vector<const PointLight*> lights;
        for (const PointLight& l : w.lights) {
            if (f.plane.distance_to(l.origin) <= 0.0f) continue;  // behind the face
            // Anything within range of the face's bounding sphere counts.
            float radius = 0.0f;
            for (const Vec3& v : f.verts) radius = std::max(radius, length(v - centroid));
            const float dist_center = length(l.origin - centroid);
            if ((dist_center - radius) * l.falloff >= l.intensity) continue;
            const int style = std::clamp(l.style, 0, 255);
            if (std::find(styles.begin(), styles.end(), style) == styles.end()) styles.push_back(style);
            lights.push_back(&l);
        }

        const std::size_t plane_size = f.lightmap_size();
        std::vector<float> accum(plane_size * styles.size(), 0.0f);
        const int sub = opt.extra_samples ? 2 : 1;
        const float sub_step = static_cast<float>(kLuxelSize) / static_cast<float>(sub);
        const float sub_start = -0.5f * sub_step * static_cast<float>(sub - 1);
        long long rays = 0;

        for (int y = 0; y < f.lm_height; ++y) {
            for (int x = 0; x < f.lm_width; ++x) {
                const std::size_t idx = static_cast<std::size_t>(y * f.lm_width + x);
                for (int sy = 0; sy < sub; ++sy) {
                    for (int sx = 0; sx < sub; ++sx) {
                        const float s = static_cast<float>(f.tex_min[0] + x * kLuxelSize) + sub_start +
                                        sub_step * static_cast<float>(sx);
                        const float t = static_cast<float>(f.tex_min[1] + y * kLuxelSize) + sub_start +
                                        sub_step * static_cast<float>(sy);
                        Vec3 p = face_point_at(f, s, t) + normal * kSampleOffset;
                        // Luxels past the face's edge can land inside a neighboring wall:
                        // pull them toward the face center until they're in open space.
                        if (in_solid(w, p) || trace_blocked(w, inside, p)) {
                            ++nudged_;
                            for (int i = 0; i < 8 && (in_solid(w, p) || trace_blocked(w, inside, p)); ++i)
                                p = lerp(p, inside, 0.4f);
                            if (in_solid(w, p)) p = inside;
                        }
                        for (const PointLight* l : lights) {
                            const Vec3 to_light = l->origin - p;
                            const float d = length(to_light);
                            const float add_base = l->intensity - d * l->falloff;
                            if (add_base <= 0.0f) continue;
                            const float cosang = d > 0.0f ? dot(to_light, normal) / d : 1.0f;
                            if (cosang <= 0.0f) continue;
                            ++rays;
                            if (trace_blocked(w, p, l->origin)) continue;
                            const auto style_slot = static_cast<std::size_t>(
                                std::find(styles.begin(), styles.end(), std::clamp(l->style, 0, 255)) -
                                styles.begin());
                            accum[style_slot * plane_size + idx] += add_base * (0.5f + 0.5f * cosang);
                        }
                    }
                }
            }
        }

        // Average the sub-samples; ambient only goes into the steady style.
        const float inv = 1.0f / static_cast<float>(sub * sub);
        f.num_styles = 0;
        f.styles = {0, 0, 0, 0};
        std::vector<std::uint8_t> out;
        // A face stores at most kMaxFaceStyles styles: steady light plus the strongest others.
        std::vector<std::pair<float, std::size_t>> ranked;
        for (std::size_t si = 1; si < styles.size(); ++si) {
            float total = 0.0f;
            for (std::size_t i = 0; i < plane_size; ++i) total += accum[si * plane_size + i];
            if (total * inv >= 1.0f) ranked.emplace_back(total, si);
        }
        std::sort(ranked.begin(), ranked.end(), [](const auto& x, const auto& y) { return x.first > y.first; });
        std::vector<bool> keep(styles.size(), false);
        keep[0] = true;
        for (std::size_t r = 0; r < ranked.size(); ++r) {
            if (static_cast<int>(r) + 1 < kMaxFaceStyles) {
                keep[ranked[r].second] = true;
            } else {
                ++overflows_;
            }
        }
        for (std::size_t si = 0; si < styles.size(); ++si) {
            if (!keep[si]) continue;
            std::vector<std::uint8_t> plane(plane_size);
            bool any = si == 0;
            for (std::size_t i = 0; i < plane_size; ++i) {
                float v = accum[si * plane_size + i] * inv;
                if (si == 0) v += w.ambient;
                const auto b = static_cast<std::uint8_t>(std::clamp(v, 0.0f, 255.0f));
                plane[i] = b;
                any |= b > 0;
            }
            if (!any) continue;  // style reached the face's bounds but no luxel
            f.styles[static_cast<std::size_t>(f.num_styles++)] = static_cast<std::uint8_t>(styles[si]);
            out.insert(out.end(), plane.begin(), plane.end());
        }
        f.lightmap = std::move(out);
        luxels_ += static_cast<long long>(plane_size);
        rays_ += rays;
    }

    long long luxels_ = 0, rays_ = 0;
    int nudged_ = 0, overflows_ = 0;
};

}  // namespace

bool trace_blocked(const World& w, Vec3 a, Vec3 b) {
    if (w.nodes.empty()) return false;
    return blocked_r(w, 0, a, b);
}

LightStats light_world(World& w, const LightOptions& options) {
    LightStats stats;
    int threads = options.threads > 0 ? options.threads
                                      : static_cast<int>(std::max(1u, std::thread::hardware_concurrency()));
    threads = std::max(1, std::min(threads, static_cast<int>(w.faces.size())));

    std::atomic<std::size_t> next{0};
    std::mutex merge;
    const auto worker = [&] {
        FaceLighter lighter{w, options};
        for (std::size_t i = next++; i < w.faces.size(); i = next++) lighter.light(w.faces[i]);
        std::lock_guard<std::mutex> lock(merge);
        stats.luxels += lighter.luxels_;
        stats.rays += lighter.rays_;
        stats.nudged_samples += lighter.nudged_;
        stats.style_overflows += lighter.overflows_;
    };
    std::vector<std::thread> pool;
    for (int i = 1; i < threads; ++i) pool.emplace_back(worker);
    worker();
    for (auto& t : pool) t.join();
    return stats;
}

}  // namespace gv::compiler
