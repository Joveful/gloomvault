#pragma once

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "core/math.h"
#include "render/texture.h"

namespace gv {

constexpr int kLuxelSize = 16;  // world texels per lightmap sample
constexpr int kMaxFaceStyles = 4;  // light styles (animated light patterns) per face

// Texture projection: s = dot(p, s_axis) + s_offset (in mip-0 texels), same for t.
struct TexInfo {
    Vec3 s_axis;
    float s_offset = 0.0f;
    Vec3 t_axis;
    float t_offset = 0.0f;
    int texture = 0;
};

struct Face {
    std::vector<Vec3> verts;  // convex, coplanar
    Plane plane;
    TexInfo tex;

    // Texture-space bounds, snapped to the luxel grid (filled by compute_face_extents).
    int tex_min[2] = {0, 0};
    int extents[2] = {0, 0};
    // Lightmap samples at luxel-grid corners: (extents/16 + 1) per axis.
    // Values 0..255; >> 2 gives a colormap light level (128 = unlit texture color).
    // One lightmap per light style the face receives, back to back; styles[0] is usually 0
    // (static light). Faces with num_styles == 0 are drawn fullbright.
    int lm_width = 0, lm_height = 0;
    int num_styles = 0;
    std::array<std::uint8_t, kMaxFaceStyles> styles{};
    std::vector<std::uint8_t> lightmap;

    std::size_t lightmap_size() const {
        return static_cast<std::size_t>(lm_width) * static_cast<std::size_t>(lm_height);
    }

    float s_at(Vec3 p) const { return dot(p, tex.s_axis) + tex.s_offset; }
    float t_at(Vec3 p) const { return dot(p, tex.t_axis) + tex.t_offset; }
};

struct PointLight {
    Vec3 origin;
    float intensity = 300.0f;  // light added at distance 0
    float falloff = 1.0f;      // light lost per unit of distance ("wait" in the editor)
    int style = 0;             // 0 = steady; see render/light_styles.h
};

enum LeafContents : int { kContentsEmpty = 0, kContentsSolid = 1 };

// BSP node: children >= 0 are nodes, < 0 are leaves (leaf index = -1 - child).
// Faces lying on the node's plane are world.faces[first_face, first_face + num_faces).
struct BspNode {
    Plane plane;
    int children[2] = {-1, -1};  // [0] front, [1] back
    int first_face = 0, num_faces = 0;
    Vec3 mins, maxs;  // bounds of all faces in this subtree; mins > maxs when it has none
};

struct BspLeaf {
    int contents = kContentsEmpty;
};

// Brush contents bits, also used as trace masks.
enum BrushContents : int {
    kBrushSolid = 1,       // walls, floors: blocks everything
    kBrushPlayerClip = 2,  // invisible "clip" brushes: blocks players only
};
constexpr int kMaskPlayer = kBrushSolid | kBrushPlayerClip;
constexpr int kMaskShot = kBrushSolid;

// Convex brush for collision: the inside is behind every plane.
struct CollisionBrush {
    std::vector<Plane> planes;
    Vec3 mins, maxs;
    int contents = kBrushSolid;
};

// A brush entity's geometry (door, button, trigger...): faces world.faces[first_face, +num_faces)
// and collision brushes, both in the positions the map placed them. The game moves an
// entity by drawing and colliding these at an offset.
struct Submodel {
    int first_face = 0, num_faces = 0;
    std::vector<CollisionBrush> brushes;
    Vec3 mins, maxs;
};

struct World {
    std::vector<std::string> texture_names;  // Face::tex.texture indexes this and `textures`
    std::vector<Texture> textures;
    std::vector<Face> faces;
    std::vector<PointLight> lights;
    float ambient = 8.0f;  // 0..255 light floor

    // Empty for hand-built worlds: the renderer then draws all faces with a depth test.
    std::vector<BspNode> nodes;
    std::vector<BspLeaf> leaves;
    std::vector<CollisionBrush> brushes;  // empty for hand-built worlds (no collision)
    std::vector<Submodel> models;         // entity "model" key "*N" indexes this

    std::string entities;  // entity key/values, .map syntax without brushes
    Vec3 spawn_origin;
    float spawn_yaw = 0.0f;

    // Leaf containing point p (requires nodes).
    int leaf_at(Vec3 p) const;
    // Lightmap value (all styles at normal brightness), 0..255, of the first surface below
    // p; -1 if none.
    // Lights things standing in the world (items, later monsters).
    int light_below(Vec3 p) const;
};

// Looks up each texture name in the procedural set (path prefixes like "gloomvault/" are
// ignored); unknown names get the "missing" checker texture.
void attach_textures(World& w, const std::vector<Texture>& available);

void compute_face_extents(Face& f);

// World position of texture coordinate (s, t) on the face's plane.
Vec3 face_point_at(const Face& f, float s, float t);

// Unshadowed point lighting. The level compiler replaces this with traced shadows.
void compute_lightmap(Face& f, const std::vector<PointLight>& lights, float ambient);

// Picks texture axes from the face normal's dominant direction (as the era's editors did).
TexInfo axial_texinfo(Vec3 normal, int texture, float s_offset = 0.0f, float t_offset = 0.0f);

}  // namespace gv
