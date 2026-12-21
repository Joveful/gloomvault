#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace gv {

namespace {

constexpr float kNearZ = 1.0f;
constexpr int kSubdiv = 16;  // perspective divide every 16 pixels, affine in between

// A quantity that varies linearly in screen space: c + dx * sx + dy * sy.
struct Gradient {
    float dx = 0, dy = 0, c = 0;
    float at(float x, float y) const { return c + dx * x + dy * y; }
    Gradient operator*(float s) const { return {dx * s, dy * s, c * s}; }
    Gradient operator+(const Gradient& o) const { return {dx + o.dx, dy + o.dy, c + o.c}; }
};

// v . dir(sx, sy), where dir is the view-space ray through pixel (sx, sy) with z = 1.
Gradient ray_dot(const Camera& cam, Vec3 v) {
    return {v.x / cam.proj, -v.y / cam.proj, v.z - v.x * cam.cx / cam.proj + v.y * cam.cy / cam.proj};
}

int to_fixed_clamped(float v, int max_fixed) {
    const float f = std::clamp(v * 65536.0f, 0.0f, static_cast<float>(max_fixed));
    return static_cast<int>(f);
}

}  // namespace

void clip_polygon(const std::vector<Vec3>& in, float a, float b, float c, float d,
                  std::vector<Vec3>& out) {
    out.clear();
    const std::size_t n = in.size();
    for (std::size_t i = 0; i < n; ++i) {
        const Vec3 cur = in[i], nxt = in[(i + 1) % n];
        const float dc = a * cur.x + b * cur.y + c * cur.z + d;
        const float dn = a * nxt.x + b * nxt.y + c * nxt.z + d;
        if (dc >= 0.0f) out.push_back(cur);
        if ((dc > 0.0f && dn < 0.0f) || (dc < 0.0f && dn > 0.0f)) {
            out.push_back(cur + (nxt - cur) * (dc / (dc - dn)));
        }
    }
}

void Renderer::set_world(const World* world) {
    world_ = world;
    invalidate_surfaces();
    sky_texture_ = -1;
    liquid_texture_.clear();
    if (!world) return;
    for (std::size_t i = 0; i < world->texture_names.size(); ++i) {
        if (is_sky_texture(world->texture_names[i])) sky_texture_ = static_cast<int>(i);
        liquid_texture_.push_back(is_liquid_texture(world->texture_names[i]));
    }
}

void Renderer::invalidate_surfaces() {
    surfaces_.clear();
    if (world_) surfaces_.resize(world_->faces.size());
}

const Surface& Renderer::surface_for(int face_index, int mip) {
    Surface& surf = surfaces_[static_cast<std::size_t>(face_index)][static_cast<std::size_t>(mip)];
    const Face& f = world_->faces[static_cast<std::size_t>(face_index)];
    // A cached surface stays valid until one of the face's light styles changes brightness.
    std::array<int, kMaxFaceStyles> values{};
    for (int s = 0; s < f.num_styles; ++s)
        values[static_cast<std::size_t>(s)] = style_values_[f.styles[static_cast<std::size_t>(s)]];
    const Texture& tex = world_->textures[static_cast<std::size_t>(f.tex.texture)];
    const bool liquid = static_cast<std::size_t>(f.tex.texture) < liquid_texture_.size() &&
                        liquid_texture_[static_cast<std::size_t>(f.tex.texture)];
    const int warp_key = liquid ? static_cast<int>(time_ * 20.0f) : -1;
    if (surf.valid && surf.style_values == values && surf.warp_key == warp_key) return surf;
    surf.style_values = values;
    surf.warp_key = warp_key;
    surf.width = std::max(1, f.extents[0] >> mip);
    surf.height = std::max(1, f.extents[1] >> mip);
    surf.pixels.resize(static_cast<std::size_t>(surf.width * surf.height));

    const int s0 = f.tex_min[0] >> mip, t0 = f.tex_min[1] >> mip;
    const bool fullbright = settings_.fullbright || f.num_styles == 0;
    const float inv_luxel = 1.0f / static_cast<float>(kLuxelSize);

    // Sum the face's style lightmaps, each scaled by its style's current brightness.
    const std::size_t lm_size = f.lightmap_size();
    combined_.assign(lm_size, 0.0f);
    if (!fullbright) {
        for (int s = 0; s < f.num_styles; ++s) {
            const float scale = static_cast<float>(values[static_cast<std::size_t>(s)]) / kLightStyleUnit;
            const std::uint8_t* lm = f.lightmap.data() + static_cast<std::size_t>(s) * lm_size;
            for (std::size_t i = 0; i < lm_size; ++i) combined_[i] += static_cast<float>(lm[i]) * scale;
        }
    }

    if (liquid) {
        // Turbulence: each row and column slides along a sine of the other, over time.
        const float tt = static_cast<float>(warp_key) / 20.0f;
        const float amp = 4.0f / static_cast<float>(1 << mip);
        const float freq = 0.1f * static_cast<float>(1 << mip);
        for (int v = 0; v < surf.height; ++v) {
            std::uint8_t* dst = surf.pixels.data() + static_cast<std::size_t>(v * surf.width);
            for (int u = 0; u < surf.width; ++u) {
                const int du = static_cast<int>(amp * std::sin(static_cast<float>(t0 + v) * freq + tt * 2.2f));
                const int dv = static_cast<int>(amp * std::sin(static_cast<float>(s0 + u) * freq + tt * 1.7f));
                dst[u] = tex.texel(mip, s0 + u + du, t0 + v + dv);
            }
        }
        surf.valid = true;
        ++stats_.surfaces_built;
        return surf;
    }

    for (int v = 0; v < surf.height; ++v) {
        // Light is sampled per texel (snapped), as the original surface caches did:
        // up close, lighting steps line up with the texture's pixels.
        const float ly = static_cast<float>(v << mip) * inv_luxel;
        const int ly0 = std::min(static_cast<int>(ly), f.lm_height - 1);
        const int ly1 = std::min(ly0 + 1, f.lm_height - 1);
        const float fy = ly - static_cast<float>(ly0);
        std::uint8_t* dst = surf.pixels.data() + static_cast<std::size_t>(v * surf.width);
        for (int u = 0; u < surf.width; ++u) {
            int level = kLightIdentity;
            if (!fullbright) {
                const float lx = static_cast<float>(u << mip) * inv_luxel;
                const int lx0 = std::min(static_cast<int>(lx), f.lm_width - 1);
                const int lx1 = std::min(lx0 + 1, f.lm_width - 1);
                const float fx = lx - static_cast<float>(lx0);
                const auto at = [&](int x, int y) {
                    return combined_[static_cast<std::size_t>(y * f.lm_width + x)];
                };
                const float top = at(lx0, ly0) + (at(lx1, ly0) - at(lx0, ly0)) * fx;
                const float bot = at(lx0, ly1) + (at(lx1, ly1) - at(lx0, ly1)) * fx;
                level = std::clamp(static_cast<int>(top + (bot - top) * fy) >> 2, 0, kLightLevels - 1);
            }
            dst[u] = colormap_.shade(level, tex.texel(mip, s0 + u, t0 + v));
        }
    }
    surf.valid = true;
    ++stats_.surfaces_built;
    return surf;
}

void Renderer::set_light_styles(float time) {
    time_ = time;
    for (int i = 0; i < kNumLightStyles; ++i) {
        const int o = overrides_[static_cast<std::size_t>(i)];
        style_values_[static_cast<std::size_t>(i)] = o >= 0 ? o : light_style_value(i, time);
    }
}

void Renderer::set_style_override(int style, int value) {
    if (style < 0 || style >= kNumLightStyles) return;
    overrides_[static_cast<std::size_t>(style)] = value;
    if (value >= 0) style_values_[static_cast<std::size_t>(style)] = value;
}

void Renderer::render(Framebuffer& fb, const Camera& cam, const RenderSettings& settings, const Scene& scene) {
    const auto& models = scene.models;
    const auto& sprites = scene.sprites;
    if (settings.fullbright != cached_fullbright_) {
        cached_fullbright_ = settings.fullbright;
        invalidate_surfaces();
    }
    settings_ = settings;
    stats_ = {};
    fb.clear(settings.clear_color);
    depth_.assign(fb.pixels.size(), 0.0f);
    if (!world_) return;
    if (surfaces_.size() != world_->faces.size()) invalidate_surfaces();

    if (world_->nodes.empty()) {
        for (int i = 0; i < static_cast<int>(world_->faces.size()); ++i) draw_face(fb, cam, i);
        return;
    }
    // Painter's order from the BSP: exact for world faces, so no depth test is needed
    // (depth is still written for models and particles later).
    const float W = static_cast<float>(fb.width), H = static_cast<float>(fb.height);
    const auto world_normal = [&](float a, float b, float c) {
        return cam.right * a + cam.up * b + cam.forward * c;
    };
    frustum_[0] = world_normal(cam.proj, 0, cam.cx);
    frustum_[1] = world_normal(-cam.proj, 0, W - cam.cx);
    frustum_[2] = world_normal(0, -cam.proj, cam.cy);
    frustum_[3] = world_normal(0, cam.proj, H - cam.cy);
    settings_.depth_test = false;
    draw_node(fb, cam, 0);

    // Brush entities and sprites go on top with a depth test. A moved submodel is drawn by
    // moving the camera the opposite way: same picture, no vertex transforms.
    settings_.depth_test = true;
    for (const ModelInstance& mi : models) {
        if (mi.model < 0 || mi.model >= static_cast<int>(world_->models.size())) continue;
        const Submodel& m = world_->models[static_cast<std::size_t>(mi.model)];
        if (!box_visible(cam, m.mins + mi.offset, m.maxs + mi.offset)) continue;
        Camera shifted = cam;
        shifted.origin = cam.origin - mi.offset;
        for (int i = 0; i < m.num_faces; ++i) draw_face(fb, shifted, m.first_face + i);
    }
    for (const Sprite& sp : sprites) draw_sprite(fb, cam, sp);
    for (const Mesh& m : scene.meshes)
        if (!m.view_model) draw_mesh(fb, cam, m);
    for (const Particle& p : scene.particles) draw_particle(fb, cam, p);
    // The held weapon: never poked into walls, so it gets a fresh depth buffer.
    bool cleared = false;
    for (const Mesh& m : scene.meshes) {
        if (!m.view_model) continue;
        if (!cleared) std::fill(depth_.begin(), depth_.end(), 0.0f);
        cleared = true;
        draw_mesh(fb, cam, m);
    }
}

void Renderer::draw_sky(Framebuffer& fb, const Camera& cam, const std::vector<float>& sx,
                        const std::vector<float>& sy) {
    // Two cloud layers on a squashed dome around the eye: the direction through each pixel
    // picks the texel, so the sky stays put as you walk and only turns with the view.
    static thread_local std::vector<float> left, right;
    left.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::max());
    right.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::lowest());
    int ymin = fb.height, ymax = -1;
    const std::size_t n = sx.size();
    for (std::size_t i = 0; i < n; ++i) {
        float x0 = sx[i], y0 = sy[i], x1 = sx[(i + 1) % n], y1 = sy[(i + 1) % n];
        if (y0 == y1) continue;
        if (y0 > y1) {
            std::swap(x0, x1);
            std::swap(y0, y1);
        }
        const int ya = std::max(0, static_cast<int>(std::ceil(y0 - 0.5f)));
        const int yb = std::min(fb.height, static_cast<int>(std::ceil(y1 - 0.5f)));
        const float slope = (x1 - x0) / (y1 - y0);
        for (int y = ya; y < yb; ++y) {
            const float x = x0 + (static_cast<float>(y) + 0.5f - y0) * slope;
            left[static_cast<std::size_t>(y)] = std::min(left[static_cast<std::size_t>(y)], x);
            right[static_cast<std::size_t>(y)] = std::max(right[static_cast<std::size_t>(y)], x);
        }
        ymin = std::min(ymin, ya);
        ymax = std::max(ymax, yb - 1);
    }
    const Texture& sky = world_->textures[static_cast<std::size_t>(sky_texture_)];
    const auto& px = sky.mips[0];
    const float front_scroll = time_ * 12.0f, back_scroll = time_ * 5.0f;
    for (int y = ymin; y <= ymax; ++y) {
        const auto row = static_cast<std::size_t>(y);
        if (left[row] > right[row]) continue;
        const int xl = std::max(0, static_cast<int>(std::ceil(left[row] - 0.5f)));
        const int xr = std::min(fb.width, static_cast<int>(std::ceil(right[row] - 0.5f)));
        std::uint8_t* dst = fb.row(y);
        float* zb = depth_.data() + row * static_cast<std::size_t>(fb.width);
        const Vec3 base = cam.forward + cam.up * (-(static_cast<float>(y) + 0.5f - cam.cy) / cam.proj);
        for (int x = xl; x < xr; ++x) {
            Vec3 d = base + cam.right * ((static_cast<float>(x) + 0.5f - cam.cx) / cam.proj);
            d.z *= 3.0f;  // flatten the dome
            const float inv = 189.0f / length(d);
            const float s = d.x * inv, t = d.y * inv;
            const int fs = static_cast<int>(s + front_scroll) & 127, ft = static_cast<int>(t + front_scroll) & 127;
            std::uint8_t c = px[static_cast<std::size_t>(ft * 256 + fs)];
            if (c == 0) {
                const int bs = static_cast<int>(s + back_scroll) & 127, bt = static_cast<int>(t + back_scroll) & 127;
                c = px[static_cast<std::size_t>(bt * 256 + 128 + bs)];
            }
            dst[x] = c;
            zb[x] = 1e-6f;  // infinitely far: anything in front draws over it
        }
    }
    ++stats_.faces_drawn;
}

void Renderer::draw_mesh(Framebuffer& fb, const Camera& cam, const Mesh& mesh) {
    // Fixed light direction (from above, front-left) on top of the ambient level.
    static const Vec3 kLightDir = normalize(Vec3{0.4f, 0.3f, 1.0f});
    for (const MeshFace& f : mesh.faces) {
        if (dot(f.normal, f.v[0] - cam.origin) >= 0.0f) continue;  // back face
        const float lambert = std::max(0.0f, dot(f.normal, kLightDir));
        const int level = std::clamp(
            static_cast<int>(static_cast<float>(mesh.light) * (0.62f + 0.5f * lambert)), 0, kLightLevels - 1);
        draw_flat_poly(fb, cam, f, colormap_.shade(settings_.fullbright ? kLightIdentity : level, f.color));
    }
}

void Renderer::draw_flat_poly(Framebuffer& fb, const Camera& cam, const MeshFace& f, std::uint8_t color) {
    static thread_local std::vector<Vec3> poly, tmp;
    poly.clear();
    for (int i = 0; i < f.count; ++i) poly.push_back(cam.to_view(f.v[static_cast<std::size_t>(i)]));
    const float W = static_cast<float>(fb.width), H = static_cast<float>(fb.height);
    const float planes[5][4] = {
        {0, 0, 1, -kNearZ}, {cam.proj, 0, cam.cx, 0}, {-cam.proj, 0, W - cam.cx, 0},
        {0, -cam.proj, cam.cy, 0}, {0, cam.proj, H - cam.cy, 0},
    };
    for (const auto& p : planes) {
        clip_polygon(poly, p[0], p[1], p[2], p[3], tmp);
        poly.swap(tmp);
        if (poly.size() < 3) return;
    }
    // 1/z across the polygon's plane: n.p = d in view space.
    const Vec3 nv = cam.rotate(f.normal);
    const float d = dot(nv, poly[0]);
    if (std::abs(d) < 1e-6f) return;
    const Gradient izg = ray_dot(cam, nv) * (1.0f / d);

    static thread_local std::vector<float> sx, sy, left, right;
    sx.clear();
    sy.clear();
    for (const Vec3& v : poly) {
        sx.push_back(cam.cx + v.x / v.z * cam.proj);
        sy.push_back(cam.cy - v.y / v.z * cam.proj);
    }
    left.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::max());
    right.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::lowest());
    int ymin = fb.height, ymax = -1;
    const std::size_t n = poly.size();
    for (std::size_t i = 0; i < n; ++i) {
        float x0 = sx[i], y0 = sy[i], x1 = sx[(i + 1) % n], y1 = sy[(i + 1) % n];
        if (y0 == y1) continue;
        if (y0 > y1) {
            std::swap(x0, x1);
            std::swap(y0, y1);
        }
        const int ya = std::max(0, static_cast<int>(std::ceil(y0 - 0.5f)));
        const int yb = std::min(fb.height, static_cast<int>(std::ceil(y1 - 0.5f)));
        const float slope = (x1 - x0) / (y1 - y0);
        for (int y = ya; y < yb; ++y) {
            const float x = x0 + (static_cast<float>(y) + 0.5f - y0) * slope;
            left[static_cast<std::size_t>(y)] = std::min(left[static_cast<std::size_t>(y)], x);
            right[static_cast<std::size_t>(y)] = std::max(right[static_cast<std::size_t>(y)], x);
        }
        ymin = std::min(ymin, ya);
        ymax = std::max(ymax, yb - 1);
    }
    for (int y = ymin; y <= ymax; ++y) {
        const auto row = static_cast<std::size_t>(y);
        if (left[row] > right[row]) continue;
        const int xl = std::max(0, static_cast<int>(std::ceil(left[row] - 0.5f)));
        const int xr = std::min(fb.width, static_cast<int>(std::ceil(right[row] - 0.5f)));
        float iz = izg.at(static_cast<float>(xl) + 0.5f, static_cast<float>(y) + 0.5f);
        std::uint8_t* dst = fb.row(y);
        float* zb = depth_.data() + row * static_cast<std::size_t>(fb.width);
        for (int x = xl; x < xr; ++x, iz += izg.dx) {
            if (iz > zb[x]) {
                zb[x] = iz;
                dst[x] = color;
                ++stats_.pixels;
            }
        }
    }
}

void Renderer::draw_particle(Framebuffer& fb, const Camera& cam, const Particle& p) {
    const Vec3 v = cam.to_view(p.origin);
    if (v.z < kNearZ) return;
    const float iz = 1.0f / v.z;
    const float sx = cam.cx + v.x * iz * cam.proj, sy = cam.cy - v.y * iz * cam.proj;
    const int size = std::clamp(static_cast<int>(p.size * cam.proj * iz + 0.5f), 1, 4);
    const int x0 = static_cast<int>(sx) - size / 2, y0 = static_cast<int>(sy) - size / 2;
    for (int y = std::max(0, y0); y < std::min(fb.height, y0 + size); ++y) {
        float* zb = depth_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(fb.width);
        std::uint8_t* dst = fb.row(y);
        for (int x = std::max(0, x0); x < std::min(fb.width, x0 + size); ++x) {
            if (iz <= zb[x]) continue;
            zb[x] = iz;
            dst[x] = p.color;
        }
    }
}

void Renderer::draw_sprite(Framebuffer& fb, const Camera& cam, const Sprite& sp) {
    if (!sp.icon || sp.icon->width == 0) return;
    const Vec3 center = sp.origin + Vec3{0, 0, sp.height * 0.5f};
    const Vec3 v = cam.to_view(center);
    if (v.z < kNearZ) return;
    const float iz = 1.0f / v.z;
    const float px_per_unit = cam.proj * iz;
    const float h = sp.height * px_per_unit;
    const float w = h * static_cast<float>(sp.icon->width) / static_cast<float>(sp.icon->height);
    const float sx = cam.cx + v.x * iz * cam.proj, sy = cam.cy - v.y * iz * cam.proj;
    const int x0 = static_cast<int>(std::floor(sx - w * 0.5f)), y0 = static_cast<int>(std::floor(sy - h * 0.5f));
    const int x1 = static_cast<int>(std::ceil(sx + w * 0.5f)), y1 = static_cast<int>(std::ceil(sy + h * 0.5f));
    if (x1 <= 0 || y1 <= 0 || x0 >= fb.width || y0 >= fb.height || w < 1.0f) return;
    const std::uint8_t* shade = colormap_.row(std::clamp(sp.light, 0, kLightLevels - 1));
    for (int y = std::max(0, y0); y < std::min(fb.height, y1); ++y) {
        const int ty = std::clamp(static_cast<int>((static_cast<float>(y - y0) + 0.5f) / h * sp.icon->height), 0,
                                  sp.icon->height - 1);
        std::uint8_t* dst = fb.row(y);
        float* zb = depth_.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(fb.width);
        for (int x = std::max(0, x0); x < std::min(fb.width, x1); ++x) {
            if (zb[x] >= iz) continue;
            const int tx = std::clamp(static_cast<int>((static_cast<float>(x - x0) + 0.5f) / w * sp.icon->width), 0,
                                      sp.icon->width - 1);
            const std::uint8_t c = sp.icon->at(tx, ty);
            if (c == 0) continue;
            dst[x] = shade[c];
            zb[x] = iz;
        }
    }
}

bool Renderer::box_visible(const Camera& cam, Vec3 mins, Vec3 maxs) const {
    if (mins.x > maxs.x) return false;  // subtree has no faces
    for (const Vec3& n : frustum_) {
        // The box corner farthest along the plane normal.
        const Vec3 p{n.x >= 0 ? maxs.x : mins.x, n.y >= 0 ? maxs.y : mins.y, n.z >= 0 ? maxs.z : mins.z};
        if (dot(n, p - cam.origin) < 0.0f) return false;
    }
    return true;
}

void Renderer::draw_node(Framebuffer& fb, const Camera& cam, int node_index) {
    if (node_index < 0) return;  // leaf: faces live on nodes
    const BspNode& node = world_->nodes[static_cast<std::size_t>(node_index)];
    if (!box_visible(cam, node.mins, node.maxs)) return;
    ++stats_.nodes_visited;
    const int near_side = node.plane.distance_to(cam.origin) >= 0.0f ? 0 : 1;
    draw_node(fb, cam, node.children[1 - near_side]);  // far side first
    for (int i = 0; i < node.num_faces; ++i) draw_face(fb, cam, node.first_face + i);
    draw_node(fb, cam, node.children[near_side]);
}

void Renderer::draw_face(Framebuffer& fb, const Camera& cam, int face_index) {
    const Face& f = world_->faces[static_cast<std::size_t>(face_index)];

    // Back-face cull: the camera must be in front of the face's plane.
    const float cam_dist = f.plane.distance_to(cam.origin);
    if (cam_dist <= 0.0f) {
        ++stats_.faces_culled;
        return;
    }

    // To view space, then clip against the near plane and the four screen edges.
    static thread_local std::vector<Vec3> poly, tmp;
    poly.clear();
    for (const Vec3& v : f.verts) poly.push_back(cam.to_view(v));
    const float W = static_cast<float>(fb.width), H = static_cast<float>(fb.height);
    const float planes[5][4] = {
        {0, 0, 1, -kNearZ},                 // near
        {cam.proj, 0, cam.cx, 0},           // left:   sx >= 0
        {-cam.proj, 0, W - cam.cx, 0},      // right:  sx <= W
        {0, -cam.proj, cam.cy, 0},          // top:    sy >= 0
        {0, cam.proj, H - cam.cy, 0},       // bottom: sy <= H
    };
    for (const auto& p : planes) {
        clip_polygon(poly, p[0], p[1], p[2], p[3], tmp);
        poly.swap(tmp);
        if (poly.size() < 3) {
            ++stats_.faces_culled;
            return;
        }
    }

    // Project, and find the nearest depth for mip selection.
    float zmin = std::numeric_limits<float>::max();
    static thread_local std::vector<float> sx, sy;
    sx.clear();
    sy.clear();
    for (const Vec3& v : poly) {
        const float iz = 1.0f / v.z;
        sx.push_back(cam.cx + v.x * iz * cam.proj);
        sy.push_back(cam.cy - v.y * iz * cam.proj);
        zmin = std::min(zmin, v.z);
    }

    if (f.tex.texture == sky_texture_) {
        draw_sky(fb, cam, sx, sy);
        return;
    }

    int mip = settings_.force_mip;
    if (mip < 0) {
        const float axis_scale = std::max(length(f.tex.s_axis), length(f.tex.t_axis));
        const float texels_per_pixel = zmin / cam.proj * axis_scale * settings_.mip_scale;
        mip = texels_per_pixel < 1.0f ? 0 : texels_per_pixel < 2.0f ? 1 : texels_per_pixel < 4.0f ? 2 : 3;
    }
    mip = std::clamp(mip, 0, kMipLevels - 1);
    const Surface& surf = surface_for(face_index, mip);

    // Screen-space gradients of 1/z, s/z, t/z (s, t in this surface's texels).
    const Vec3 n_view = cam.rotate(f.plane.normal);
    const float dc = f.plane.dist - dot(f.plane.normal, cam.origin);  // < 0: camera in front
    const Gradient izg = ray_dot(cam, n_view) * (1.0f / dc);
    const float mip_div = 1.0f / static_cast<float>(1 << mip);
    const float s_cam = f.s_at(cam.origin) - static_cast<float>(f.tex_min[0]);
    const float t_cam = f.t_at(cam.origin) - static_cast<float>(f.tex_min[1]);
    const Gradient szg = (ray_dot(cam, cam.rotate(f.tex.s_axis)) + izg * s_cam) * mip_div;
    const Gradient tzg = (ray_dot(cam, cam.rotate(f.tex.t_axis)) + izg * t_cam) * mip_div;

    // Scan-convert the convex polygon: per-row left/right edges at pixel centers.
    static thread_local std::vector<float> left, right;
    left.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::max());
    right.assign(static_cast<std::size_t>(fb.height), std::numeric_limits<float>::lowest());
    int ymin = fb.height, ymax = -1;
    const std::size_t n = poly.size();
    for (std::size_t i = 0; i < n; ++i) {
        float x0 = sx[i], y0 = sy[i], x1 = sx[(i + 1) % n], y1 = sy[(i + 1) % n];
        if (y0 == y1) continue;
        if (y0 > y1) {
            std::swap(x0, x1);
            std::swap(y0, y1);
        }
        const int ya = std::max(0, static_cast<int>(std::ceil(y0 - 0.5f)));
        const int yb = std::min(fb.height, static_cast<int>(std::ceil(y1 - 0.5f)));
        const float slope = (x1 - x0) / (y1 - y0);
        for (int y = ya; y < yb; ++y) {
            const float x = x0 + (static_cast<float>(y) + 0.5f - y0) * slope;
            left[static_cast<std::size_t>(y)] = std::min(left[static_cast<std::size_t>(y)], x);
            right[static_cast<std::size_t>(y)] = std::max(right[static_cast<std::size_t>(y)], x);
        }
        ymin = std::min(ymin, ya);
        ymax = std::max(ymax, yb - 1);
    }

    const int max_s = (surf.width << 16) - 1, max_t = (surf.height << 16) - 1;
    const std::uint8_t* src = surf.pixels.data();
    const int sw = surf.width;
    const bool depth_test = settings_.depth_test;
    ++stats_.faces_drawn;

    for (int y = ymin; y <= ymax; ++y) {
        const auto row = static_cast<std::size_t>(y);
        if (left[row] > right[row]) continue;
        const int xl = std::max(0, static_cast<int>(std::ceil(left[row] - 0.5f)));
        const int xr = std::min(fb.width, static_cast<int>(std::ceil(right[row] - 0.5f)));
        if (xl >= xr) continue;

        const float fy = static_cast<float>(y) + 0.5f;
        const float fx = static_cast<float>(xl) + 0.5f;
        float iz = izg.at(fx, fy), sz = szg.at(fx, fy), tz = tzg.at(fx, fy);
        float z = 1.0f / std::max(iz, 1e-7f);
        int s = to_fixed_clamped(sz * z, max_s), t = to_fixed_clamped(tz * z, max_t);

        std::uint8_t* dst = fb.row(y) + xl;
        float* zb = depth_.data() + row * static_cast<std::size_t>(fb.width) + xl;
        int x = xl;
        while (x < xr) {
            const int count = std::min(kSubdiv, xr - x);
            const float fc = static_cast<float>(count);
            const float iz2 = iz + izg.dx * fc, sz2 = sz + szg.dx * fc, tz2 = tz + tzg.dx * fc;
            const float z2 = 1.0f / std::max(iz2, 1e-7f);
            const int s2 = to_fixed_clamped(sz2 * z2, max_s), t2 = to_fixed_clamped(tz2 * z2, max_t);
            const int ds = (s2 - s) / count, dt = (t2 - t) / count;
            float izc = iz;
            for (int i = 0; i < count; ++i) {
                if (!depth_test || izc > *zb) {
                    *zb = izc;
                    *dst = src[(t >> 16) * sw + (s >> 16)];
                    ++stats_.pixels;
                }
                ++dst;
                ++zb;
                s += ds;
                t += dt;
                izc += izg.dx;
            }
            x += count;
            iz = iz2;
            sz = sz2;
            tz = tz2;
            s = s2;
            t = t2;
        }
    }
}

}  // namespace gv
