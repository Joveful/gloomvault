#include <cmath>

#include "check.h"
#include "core/framebuffer.h"
#include "core/palette.h"
#include "render/renderer.h"
#include "render/test_room.h"
#include "render/world.h"

namespace {

bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) < eps; }

const gv::Palette& pal() {
    static const gv::Palette p = gv::make_default_palette();
    return p;
}
const gv::Colormap& cmap() {
    static const gv::Colormap c = gv::build_colormap(pal());
    return c;
}

// A single wall facing -X at x = dist, big enough to fill the view.
gv::World wall_world(float dist, bool lit) {
    gv::World w;
    w.textures = gv::make_procedural_textures(pal());
    gv::Face f;
    f.verts = {{dist, 4000, -4000}, {dist, 4000, 4000}, {dist, -4000, 4000}, {dist, -4000, -4000}};
    f.plane = {{-1, 0, 0}, -dist};
    f.tex = gv::axial_texinfo(f.plane.normal, gv::kTexStone);
    gv::compute_face_extents(f);
    if (lit) gv::compute_lightmap(f, {}, 128.0f);  // uniform level 32 = unlit texture color
    w.faces.push_back(f);
    return w;
}

}  // namespace

TEST_CASE("clip_polygon keeps inside, cuts crossing edges") {
    std::vector<gv::Vec3> sq = {{-1, -1, 0}, {1, -1, 0}, {1, 1, 0}, {-1, 1, 0}}, out;
    gv::clip_polygon(sq, 1, 0, 0, 0, out);  // keep x >= 0
    CHECK(out.size() == 4);
    for (const auto& v : out) CHECK(v.x >= -1e-6f);
    gv::clip_polygon(sq, 1, 0, 0, 5, out);  // all inside
    CHECK(out.size() == 4);
    gv::clip_polygon(sq, 1, 0, 0, -5, out);  // all outside
    CHECK(out.empty());
}

TEST_CASE("face extents snap to the 16-texel luxel grid") {
    gv::Face f;
    f.verts = {{0, 0, 0}, {0, 40, 0}, {0, 40, 70}, {0, 0, 70}};
    f.plane = {{1, 0, 0}, 0};
    f.tex = gv::axial_texinfo(f.plane.normal, 0);  // s = y, t = -z
    gv::compute_face_extents(f);
    CHECK(f.tex_min[0] == 0);
    CHECK(f.extents[0] == 48);
    CHECK(f.tex_min[1] == -80);
    CHECK(f.extents[1] == 80);
    CHECK(f.lm_width == 4);
    CHECK(f.lm_height == 6);
}

TEST_CASE("face_point_at inverts the texture projection") {
    gv::Face f;
    f.plane = {{0, 0, 1}, 32};
    f.tex = gv::axial_texinfo(f.plane.normal, 0, 8.0f, -4.0f);
    const gv::Vec3 p = gv::face_point_at(f, 100.0f, 50.0f);
    CHECK(near(p.z, 32.0f));
    CHECK(near(f.s_at(p), 100.0f));
    CHECK(near(f.t_at(p), 50.0f));
}

TEST_CASE("lights brighten the lightmap near them") {
    gv::Face f;
    f.verts = {{0, -128, 0}, {0, 128, 0}, {0, 128, 128}, {0, -128, 128}};
    f.plane = {{1, 0, 0}, 0};
    f.tex = gv::axial_texinfo(f.plane.normal, 0);
    gv::compute_face_extents(f);
    gv::compute_lightmap(f, {{{32, 0, 64}, 200}}, 4.0f);
    // Sample nearest the light vs a corner.
    const gv::Vec3 near_p = {0, 0, 64};
    const int nx = (static_cast<int>(f.s_at(near_p)) - f.tex_min[0]) / gv::kLuxelSize;
    const int ny = (static_cast<int>(f.t_at(near_p)) - f.tex_min[1]) / gv::kLuxelSize;
    const int bright = f.lightmap[static_cast<std::size_t>(ny * f.lm_width + nx)];
    const int corner = f.lightmap[0];
    CHECK(bright > 150);
    CHECK(corner < bright);
    CHECK(corner >= 4);
}

TEST_CASE("a wall filling the view covers every pixel with correct depth") {
    const gv::World w = wall_world(100.0f, true);
    gv::Renderer r(cmap());
    r.set_world(&w);
    gv::Camera cam;  // at origin, looking down +X
    cam.update(gv::kScreenWidth, gv::kScreenHeight);
    gv::Framebuffer fb;
    gv::RenderSettings rs;
    rs.clear_color = 255;  // fullbright index never used by the stone texture
    r.render(fb, cam, rs);
    int uncovered = 0;
    for (auto p : fb.pixels) uncovered += (p == 255);
    CHECK(uncovered == 0);
    // At the center pixel depth is the wall distance.
    const float iz = r.depth()[static_cast<std::size_t>(120 * gv::kScreenWidth + 160)];
    CHECK(near(1.0f / iz, 100.0f, 0.5f));
    CHECK(r.stats().faces_drawn == 1);
}

TEST_CASE("textures map without distortion: lit level 32 equals the raw texel") {
    // Looking straight at a wall at distance == proj, one pixel is one texel, so the
    // rendered pixels must equal the mip-0 texture at the matching texture coordinates.
    gv::Camera cam;
    cam.update(gv::kScreenWidth, gv::kScreenHeight);
    const float dist = cam.proj;  // 160 for fov 90
    const gv::World w = wall_world(dist, true);
    gv::Renderer r(cmap());
    r.set_world(&w);
    gv::Framebuffer fb;
    gv::RenderSettings rs;
    rs.force_mip = 0;
    r.render(fb, cam, rs);
    const gv::Face& f = w.faces[0];
    const gv::Texture& tex = w.textures[gv::kTexStone];
    int mismatches = 0;
    for (int y = 10; y < 230; y += 7) {
        for (int x = 10; x < 310; x += 7) {
            // World point under the pixel center.
            const float vx = (static_cast<float>(x) + 0.5f - cam.cx) / cam.proj * dist;
            const float vy = (cam.cy - static_cast<float>(y) - 0.5f) / cam.proj * dist;
            const gv::Vec3 p = cam.origin + cam.forward * dist + cam.right * vx + cam.up * vy;
            const int s = static_cast<int>(std::floor(f.s_at(p)));
            const int t = static_cast<int>(std::floor(f.t_at(p)));
            if (fb.row(y)[x] != tex.texel(0, s, t)) ++mismatches;
        }
    }
    CHECK(mismatches == 0);
}

TEST_CASE("faces behind the camera are culled") {
    const gv::World w = wall_world(-100.0f, true);  // plane behind, facing away
    gv::Renderer r(cmap());
    r.set_world(&w);
    gv::Camera cam;
    cam.update(gv::kScreenWidth, gv::kScreenHeight);
    gv::Framebuffer fb;
    r.render(fb, cam, {});
    CHECK(r.stats().faces_drawn == 0);
}

TEST_CASE("mipmaps are half size each level") {
    const auto texs = gv::make_procedural_textures(pal());
    for (const auto& t : texs) {
        for (int m = 0; m < gv::kMipLevels; ++m) {
            CHECK(static_cast<int>(t.mips[static_cast<std::size_t>(m)].size()) ==
                  t.mip_width(m) * t.mip_height(m));
        }
        CHECK(t.mip_width(3) == t.width / 8);
    }
}

TEST_CASE("test room builds with lightmaps on every face") {
    const gv::World w = gv::make_test_room(pal());
    CHECK(!w.faces.empty());
    for (const auto& f : w.faces) {
        CHECK(static_cast<int>(f.lightmap.size()) == f.lm_width * f.lm_height);
        CHECK(f.extents[0] > 0 && f.extents[1] > 0);
    }
}

TEST_CASE("light styles change the lit surface") {
    gv::World w = wall_world(100.0f, true);
    // Second lightmap, style 4 (strobe): full brightness in slot 1.
    gv::Face& f = w.faces[0];
    f.num_styles = 2;
    f.styles = {0, 4, 0, 0};
    std::fill(f.lightmap.begin(), f.lightmap.end(), static_cast<std::uint8_t>(16));
    f.lightmap.resize(2 * f.lightmap_size(), 200);
    gv::Renderer r(cmap());
    r.set_world(&w);
    gv::Camera cam;
    cam.update(gv::kScreenWidth, gv::kScreenHeight);
    gv::Framebuffer a, b;
    gv::RenderSettings rs;
    rs.force_mip = 0;
    // "mmaammaa": t=0 is 'm' (on), t=0.25 is 'a' (off).
    r.set_light_styles(0.0f);
    r.render(a, cam, rs);
    r.set_light_styles(0.25f);
    r.render(b, cam, rs);
    CHECK(a.pixels != b.pixels);
    CHECK(gv::light_style_value(4, 0.0f) == gv::kLightStyleUnit);
    CHECK(gv::light_style_value(4, 0.25f) == 0);
    CHECK(gv::light_style_value(0, 123.4f) == gv::kLightStyleUnit);
}
