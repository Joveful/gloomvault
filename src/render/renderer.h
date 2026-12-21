#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "core/framebuffer.h"
#include "core/palette.h"
#include "render/camera.h"
#include "render/icons.h"
#include "render/light_styles.h"
#include "render/mesh.h"
#include "render/world.h"

namespace gv {

struct RenderSettings {
    bool fullbright = false;  // ignore lightmaps
    float mip_scale = 1.0f;   // >1 picks smaller mips sooner
    int force_mip = -1;       // >=0 forces one mip level (debugging)
    bool depth_test = true;   // used when the world has no BSP; BSP worlds draw back to front
    std::uint8_t clear_color = 0;
};

// A brush entity's submodel drawn at an offset from where the map placed it.
struct ModelInstance {
    int model = 0;
    Vec3 offset;
};

// A camera-facing picture standing in the world (items, until models exist).
struct Sprite {
    Vec3 origin;          // bottom center
    float height = 16.0f; // world units
    const Icon* icon = nullptr;
    int light = kLightIdentity;  // colormap level
};

// Everything drawn on top of the world, with a depth test.
struct Scene {
    std::vector<ModelInstance> models;
    std::vector<Sprite> sprites;
    std::vector<Mesh> meshes;  // a view_model mesh is drawn last, after clearing depth
    std::vector<Particle> particles;
};

struct RenderStats {
    int faces_drawn = 0;
    int faces_culled = 0;
    int nodes_visited = 0;
    int surfaces_built = 0;
    int pixels = 0;
};

// Surface cache entry: a face's texture pre-multiplied by its lightmap at one mip level,
// exactly covering the face's luxel-snapped extents. Spans then need no lighting math.
struct Surface {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels;
    std::array<int, kMaxFaceStyles> style_values{};  // style brightnesses it was built with
    bool valid = false;
    int warp_key = -1;  // liquids: the animation step it was built for
};

class Renderer {
public:
    explicit Renderer(const Colormap& cm) : colormap_(cm) {}

    void set_world(const World* world);
    void invalidate_surfaces();
    // Advances animated light styles to time t (seconds); changed faces rebuild lazily.
    void set_light_styles(float time);

    void render(Framebuffer& fb, const Camera& cam, const RenderSettings& settings, const Scene& scene = {});
    // Forces a light style to a brightness (switchable lights); value < 0 clears it.
    void set_style_override(int style, int value);

    const RenderStats& stats() const { return stats_; }
    // 1/z per pixel from the last frame (0 where nothing was drawn).
    const std::vector<float>& depth() const { return depth_; }

private:
    void draw_face(Framebuffer& fb, const Camera& cam, int face_index);
    void draw_node(Framebuffer& fb, const Camera& cam, int node_index);
    void draw_sprite(Framebuffer& fb, const Camera& cam, const Sprite& sp);
    void draw_mesh(Framebuffer& fb, const Camera& cam, const Mesh& mesh);
    void draw_flat_poly(Framebuffer& fb, const Camera& cam, const MeshFace& f, std::uint8_t color);
    void draw_particle(Framebuffer& fb, const Camera& cam, const Particle& p);
    void draw_sky(Framebuffer& fb, const Camera& cam, const std::vector<float>& sx, const std::vector<float>& sy);
    bool box_visible(const Camera& cam, Vec3 mins, Vec3 maxs) const;
    const Surface& surface_for(int face_index, int mip);

    const Colormap& colormap_;
    const World* world_ = nullptr;
    RenderSettings settings_;
    RenderStats stats_;
    bool cached_fullbright_ = false;
    std::vector<std::array<Surface, kMipLevels>> surfaces_;
    std::vector<float> depth_;
    std::array<int, kNumLightStyles> overrides_ = [] {
        std::array<int, kNumLightStyles> a{};
        a.fill(-1);
        return a;
    }();
    std::vector<float> combined_;  // scratch: style-blended lightmap of the surface being built
    std::array<int, kNumLightStyles> style_values_ = [] {
        std::array<int, kNumLightStyles> a{};
        a.fill(kLightStyleUnit);
        return a;
    }();
    Vec3 frustum_[4];  // world-space side plane normals through the eye
    float time_ = 0.0f;
    int sky_texture_ = -1;
    std::vector<bool> liquid_texture_;
};

// Clips a convex polygon to a half-space a*x + b*y + c*z + d >= 0.
// Exposed for tests; used for frustum clipping in view space.
void clip_polygon(const std::vector<Vec3>& in, float a, float b, float c, float d,
                  std::vector<Vec3>& out);

}  // namespace gv
