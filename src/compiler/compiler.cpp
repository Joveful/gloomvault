#include "compiler/compiler.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>

#include "compiler/winding.h"
#include "render/light_styles.h"
#include "render/texture.h"

namespace gv::compiler {

namespace {

// ---------------------------------------------------------------------------------------
// Brushes

struct BrushSide {
    DPlane plane;
    TexInfo tex;
    bool visible = true;  // false for "skip" faces
    Winding w;            // empty if the side contributes no area
};

struct Brush {
    std::vector<BrushSide> sides;
    DVec3 mins, maxs;
    bool clip = false;  // invisible, blocks only the player
};

struct CFace {
    Winding w;
    DPlane plane;
    TexInfo tex;
};

constexpr int kOutsideContents = 2;

struct CNode {
    bool leaf = false;
    int contents = kContentsEmpty;
    DPlane plane;
    int children[2] = {-1, -1};
    std::vector<int> faces;
    std::vector<int> portals;
    bool reached = false;
};

struct CPortal {
    DPlane plane;
    Winding w;
    int nodes[2] = {-1, -1};  // [0] is on the plane's front side
};

std::string base_name(const std::string& tex) {
    const std::size_t slash = tex.find_last_of('/');
    std::string s = slash == std::string::npos ? tex : tex.substr(slash + 1);
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::tolower(c); });
    return s;
}

DVec3 to_d(const std::array<double, 3>& a) { return {a[0], a[1], a[2]}; }
Vec3 to_f(DVec3 v) { return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)}; }

double snap(double v) {
    const double r = std::round(v);
    return std::abs(v - r) < 0.01 ? r : v;
}

TexInfo make_texinfo(const MapBrushFace& f, const DPlane& plane, int texture) {
    TexInfo ti;
    ti.texture = texture;
    ti.s_offset = static_cast<float>(f.offset[0]);
    ti.t_offset = static_cast<float>(f.offset[1]);
    if (f.valve) {
        ti.s_axis = to_f(to_d(f.u_axis) * (1.0 / f.scale[0]));
        ti.t_axis = to_f(to_d(f.v_axis) * (1.0 / f.scale[1]));
        return ti;
    }
    // Standard format: the era's axial projection, rotated and scaled.
    static const DVec3 kBase[6][3] = {
        {{0, 0, 1}, {1, 0, 0}, {0, -1, 0}},  {{0, 0, -1}, {1, 0, 0}, {0, -1, 0}},
        {{1, 0, 0}, {0, 1, 0}, {0, 0, -1}},  {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}},  {{0, -1, 0}, {1, 0, 0}, {0, 0, -1}},
    };
    int best = 0;
    double best_dot = -2;
    for (int i = 0; i < 6; ++i) {
        const double d = dot(plane.normal, kBase[i][0]);
        if (d > best_dot + 1e-9) {
            best_dot = d;
            best = i;
        }
    }
    DVec3 vecs[2] = {kBase[best][1], kBase[best][2]};
    const double ang = f.rotation * 3.14159265358979323846 / 180.0;
    const double s = std::sin(ang), c = std::cos(ang);
    const int sv = vecs[0].x != 0 ? 0 : vecs[0].y != 0 ? 1 : 2;
    const int tv = vecs[1].x != 0 ? 0 : vecs[1].y != 0 ? 1 : 2;
    for (DVec3& v : vecs) {
        const double ns = c * v[sv] - s * v[tv];
        const double nt = s * v[sv] + c * v[tv];
        v[sv] = ns;
        v[tv] = nt;
    }
    ti.s_axis = to_f(vecs[0] * (1.0 / f.scale[0]));
    ti.t_axis = to_f(vecs[1] * (1.0 / f.scale[1]));
    return ti;
}

bool boxes_overlap(const Brush& a, const Brush& b) {
    constexpr double kPad = 0.1;
    for (int i = 0; i < 3; ++i)
        if (a.mins[i] > b.maxs[i] + kPad || b.mins[i] > a.maxs[i] + kPad) return false;
    return true;
}

class Compiler {
public:
    Compiler(const MapParseResult& map, const CompileOptions& options, CompileResult& out)
        : map_(map), options_(options), out_(out) {}

    void run() {
        if (map_.entities.empty() || map_.entities[0].classname() != "worldspawn") {
            out_.error = "first entity must be worldspawn";
            return;
        }
        build_brushes();
        if (brushes_.empty()) {
            out_.error = "map has no world brushes";
            return;
        }
        csg();
        if (faces_.empty()) {
            out_.error = "no visible faces after CSG";
            return;
        }
        std::vector<int> all(faces_.size());
        for (std::size_t i = 0; i < all.size(); ++i) all[i] = static_cast<int>(i);
        root_ = build_bsp(std::move(all));
        out_.stats.bsp_faces = count_tree_faces();
        make_portals();
        flood_fill();
        emit();
    }

private:
    int texture_index(const std::string& name) {
        auto it = texture_lookup_.find(name);
        if (it != texture_lookup_.end()) return it->second;
        const int idx = static_cast<int>(out_.world.texture_names.size());
        out_.world.texture_names.push_back(name);
        texture_lookup_[name] = idx;
        return idx;
    }

    void warn(std::string msg) { out_.warnings.push_back(std::move(msg)); }

    void add_entity_brushes(const MapEntity& e, std::vector<Brush>& out) {
        for (const MapBrush& mb : e.brushes) {
            Brush b;
            bool is_clip = false;
            for (const MapBrushFace& mf : mb.faces) {
                DPlane pl;
                if (!plane_from_points(to_d(mf.points[0]), to_d(mf.points[1]), to_d(mf.points[2]), pl)) {
                    warn("brush at line " + std::to_string(mb.line) + ": degenerate plane skipped");
                    continue;
                }
                bool duplicate = false;
                for (const BrushSide& s : b.sides)
                    if (dot(s.plane.normal, pl.normal) > 0.9999 && std::abs(s.plane.dist - pl.dist) < 0.01)
                        duplicate = true;
                if (duplicate) continue;
                const std::string name = base_name(mf.texture);
                if (name == "clip") is_clip = true;
                BrushSide side;
                side.plane = pl;
                side.visible = name != "skip";
                side.tex = make_texinfo(mf, pl, side.visible ? texture_index(mf.texture) : 0);
                b.sides.push_back(side);
            }
            b.clip = is_clip;
            int with_area = 0;
            b.mins = {1e30, 1e30, 1e30};
            b.maxs = {-1e30, -1e30, -1e30};
            for (std::size_t i = 0; i < b.sides.size(); ++i) {
                Winding w = base_winding(b.sides[i].plane);
                for (std::size_t j = 0; j < b.sides.size() && !w.empty(); ++j)
                    if (j != i) w = clip_keep_back(w, b.sides[j].plane);
                if (w.size() < 3 || area(w) < 0.01) continue;
                for (DVec3& v : w) {
                    v = {snap(v.x), snap(v.y), snap(v.z)};
                    for (int a = 0; a < 3; ++a) {
                        b.mins[a] = std::min(b.mins[a], v[a]);
                        b.maxs[a] = std::max(b.maxs[a], v[a]);
                    }
                }
                b.sides[i].w = std::move(w);
                ++with_area;
            }
            if (with_area < 4) {
                warn("brush at line " + std::to_string(mb.line) + " is degenerate, skipped");
                continue;
            }
            out.push_back(std::move(b));
        }
    }

    void build_brushes() {
        for (const MapEntity& e : map_.entities) {
            const std::string cls = e.classname();
            if (cls == "worldspawn" || cls == "func_group" || cls == "func_detail") {
                add_entity_brushes(e, brushes_);
            }
        }
        out_.stats.brushes = static_cast<int>(brushes_.size());
    }

    void csg() {
        csg_brushes(brushes_, faces_, true);
        out_.stats.csg_faces = static_cast<int>(faces_.size());
    }

    // Removes the parts of each brush side that lie inside other brushes of the same set.
    void csg_brushes(const std::vector<Brush>& brushes, std::vector<CFace>& out, bool count) {
        for (std::size_t a = 0; a < brushes.size(); ++a) {
            if (brushes[a].clip) continue;
            for (const BrushSide& side : brushes[a].sides) {
                if (side.w.empty() || !side.visible) continue;
                if (count) ++out_.stats.brush_faces;
                std::vector<Winding> frags = {side.w};
                for (std::size_t b = 0; b < brushes.size() && !frags.empty(); ++b) {
                    if (b == a || brushes[b].clip || !boxes_overlap(brushes[a], brushes[b])) continue;
                    std::vector<Winding> kept;
                    for (Winding& frag : frags) carve(brushes, frag, side.plane, a, b, kept);
                    frags = std::move(kept);
                }
                for (Winding& w : frags) {
                    if (area(w) < 0.1) continue;
                    out.push_back({std::move(w), side.plane, side.tex});
                }
            }
        }
    }

    // Splits `frag` (a side of brush a) by brush b: pieces outside b go to `kept`.
    static void carve(const std::vector<Brush>& brushes, const Winding& frag, const DPlane& face_plane,
                      std::size_t a, std::size_t b, std::vector<Winding>& kept) {
        Winding inside = frag;
        for (const BrushSide& bs : brushes[b].sides) {
            switch (classify(inside, bs.plane)) {
            case Side::Back:
                break;
            case Side::Front:
                kept.push_back(std::move(inside));
                return;
            case Side::On: {
                // Coplanar with one of b's sides. Facing opposite: b's solid covers the face.
                // Facing the same way: both brushes have this face, keep the later brush's.
                const bool same = dot(bs.plane.normal, face_plane.normal) > 0;
                if (same && a > b) {
                    kept.push_back(std::move(inside));
                    return;
                }
                break;
            }
            case Side::Cross: {
                Winding f, bk;
                split(inside, bs.plane, f, bk);
                if (!f.empty()) kept.push_back(std::move(f));
                inside = std::move(bk);
                if (inside.empty()) return;
                break;
            }
            }
        }
        // Everything left is inside brush b: hidden.
    }

    // ------------------------------------------------------------------------------------
    // BSP

    int new_leaf(int contents) {
        CNode n;
        n.leaf = true;
        n.contents = contents;
        nodes_.push_back(std::move(n));
        return static_cast<int>(nodes_.size()) - 1;
    }

    int choose_splitter(const std::vector<int>& list) {
        int best = list.front();
        long best_score = std::numeric_limits<long>::max();
        const std::size_t step = std::max<std::size_t>(1, list.size() / 128);
        std::vector<DPlane> tried;
        for (std::size_t ci = 0; ci < list.size(); ci += step) {
            const DPlane& pl = faces_[static_cast<std::size_t>(list[ci])].plane;
            bool seen = false;
            for (const DPlane& t : tried)
                if (std::abs(std::abs(dot(t.normal, pl.normal)) - 1.0) < 1e-6 &&
                    std::abs(t.distance_to(pl.normal * pl.dist)) < 0.01)
                    seen = true;
            if (seen) continue;
            tried.push_back(pl);
            long front = 0, back = 0, splits = 0;
            for (int fi : list) {
                switch (classify(faces_[static_cast<std::size_t>(fi)].w, pl)) {
                case Side::Front: ++front; break;
                case Side::Back: ++back; break;
                case Side::Cross: ++splits; break;
                case Side::On: break;
                }
            }
            const bool axial = std::abs(pl.normal.x) == 1 || std::abs(pl.normal.y) == 1 ||
                               std::abs(pl.normal.z) == 1;
            const long score = splits * 8 + std::abs(front - back) + (axial ? 0 : 4);
            if (score < best_score) {
                best_score = score;
                best = list[ci];
            }
        }
        return best;
    }

    int build_bsp(std::vector<int> list) {
        const int splitter = choose_splitter(list);
        const DPlane plane = faces_[static_cast<std::size_t>(splitter)].plane;
        std::vector<int> front, back, on;
        for (int fi : list) {
            const Winding& w = faces_[static_cast<std::size_t>(fi)].w;
            switch (classify(w, plane)) {
            case Side::Front: front.push_back(fi); break;
            case Side::Back: back.push_back(fi); break;
            case Side::On: on.push_back(fi); break;
            case Side::Cross: {
                Winding f, b;
                split(w, plane, f, b);
                CFace src = faces_[static_cast<std::size_t>(fi)];
                if (!f.empty()) {
                    faces_.push_back({std::move(f), src.plane, src.tex});
                    front.push_back(static_cast<int>(faces_.size()) - 1);
                }
                if (!b.empty()) {
                    faces_.push_back({std::move(b), src.plane, src.tex});
                    back.push_back(static_cast<int>(faces_.size()) - 1);
                }
                break;
            }
            }
        }
        const int idx = static_cast<int>(nodes_.size());
        nodes_.push_back({});
        nodes_[static_cast<std::size_t>(idx)].plane = plane;
        nodes_[static_cast<std::size_t>(idx)].faces = std::move(on);
        // A side with no faces left is a uniform region; the splitting face tells which:
        // its front is open space, its back is inside a brush.
        const int f = front.empty() ? new_leaf(kContentsEmpty) : build_bsp(std::move(front));
        const int b = back.empty() ? new_leaf(kContentsSolid) : build_bsp(std::move(back));
        nodes_[static_cast<std::size_t>(idx)].children[0] = f;
        nodes_[static_cast<std::size_t>(idx)].children[1] = b;
        return idx;
    }

    int count_tree_faces() const {
        int n = 0;
        for (const CNode& node : nodes_) n += static_cast<int>(node.faces.size());
        return n;
    }

    int leaf_for_point(DVec3 p) const {
        int n = root_;
        while (!nodes_[static_cast<std::size_t>(n)].leaf) {
            const CNode& node = nodes_[static_cast<std::size_t>(n)];
            n = node.children[node.plane.distance_to(p) >= 0 ? 0 : 1];
        }
        return n;
    }

    // ------------------------------------------------------------------------------------
    // Portals: the openings between leaves, used to flood-fill from the entities.

    void add_portal(int pi, int front, int back) {
        portals_[static_cast<std::size_t>(pi)].nodes[0] = front;
        portals_[static_cast<std::size_t>(pi)].nodes[1] = back;
        nodes_[static_cast<std::size_t>(front)].portals.push_back(pi);
        nodes_[static_cast<std::size_t>(back)].portals.push_back(pi);
    }

    void remove_portal(int pi, int node) {
        auto& v = nodes_[static_cast<std::size_t>(node)].portals;
        v.erase(std::remove(v.begin(), v.end(), pi), v.end());
    }

    void make_portals() {
        DVec3 mins{1e30, 1e30, 1e30}, maxs{-1e30, -1e30, -1e30};
        for (const Brush& b : brushes_)
            for (int a = 0; a < 3; ++a) {
                mins[a] = std::min(mins[a], b.mins[a]);
                maxs[a] = std::max(maxs[a], b.maxs[a]);
            }
        outside_ = new_leaf(kOutsideContents);
        // Six portals around the whole map between the outside and the root.
        std::vector<DPlane> box;
        for (int a = 0; a < 3; ++a) {
            DVec3 n;
            n[a] = 1;
            box.push_back({n, maxs[a] + 64});
            box.push_back({-n, -(mins[a] - 64)});
        }
        for (std::size_t i = 0; i < box.size(); ++i) {
            Winding w = base_winding(box[i]);
            for (std::size_t j = 0; j < box.size(); ++j)
                if (j != i) w = clip_keep_back(w, box[j]);
            portals_.push_back({box[i], std::move(w), {}});
            add_portal(static_cast<int>(portals_.size()) - 1, outside_, root_);
        }
        make_tree_portals(root_);
        int live = 0;
        for (const CPortal& p : portals_) live += p.w.empty() ? 0 : 1;
        out_.stats.portals = live;
    }

    void make_tree_portals(int node) {
        if (nodes_[static_cast<std::size_t>(node)].leaf) return;
        make_node_portal(node);
        split_node_portals(node);
        const int c0 = nodes_[static_cast<std::size_t>(node)].children[0];
        const int c1 = nodes_[static_cast<std::size_t>(node)].children[1];
        make_tree_portals(c0);
        make_tree_portals(c1);
    }

    void make_node_portal(int node) {
        const CNode& n = nodes_[static_cast<std::size_t>(node)];
        Winding w = base_winding(n.plane);
        for (int pi : n.portals) {
            const CPortal& p = portals_[static_cast<std::size_t>(pi)];
            // Keep the side of each bounding portal the node lies on.
            w = clip_keep_back(w, p.nodes[0] == node ? p.plane.flipped() : p.plane);
            if (w.empty()) return;
        }
        if (w.size() < 3) return;
        portals_.push_back({n.plane, std::move(w), {}});
        add_portal(static_cast<int>(portals_.size()) - 1, n.children[0], n.children[1]);
    }

    void split_node_portals(int node) {
        const std::vector<int> list = nodes_[static_cast<std::size_t>(node)].portals;
        const DPlane plane = nodes_[static_cast<std::size_t>(node)].plane;
        const int front_child = nodes_[static_cast<std::size_t>(node)].children[0];
        const int back_child = nodes_[static_cast<std::size_t>(node)].children[1];
        for (int pi : list) {
            CPortal& p = portals_[static_cast<std::size_t>(pi)];
            const int side = p.nodes[0] == node ? 0 : 1;
            const int other = p.nodes[1 - side];
            remove_portal(pi, p.nodes[0]);
            remove_portal(pi, p.nodes[1]);
            Winding fw, bw;
            split(p.w, plane, fw, bw);
            if (fw.empty() && bw.empty()) fw = p.w;  // lies on the plane: rare, pick front
            const auto attach = [&](int portal, int child) {
                if (side == 0) add_portal(portal, child, other);
                else add_portal(portal, other, child);
            };
            if (bw.empty()) {
                attach(pi, front_child);
            } else if (fw.empty()) {
                attach(pi, back_child);
            } else {
                CPortal back_part = p;
                back_part.w = std::move(bw);
                p.w = std::move(fw);
                attach(pi, front_child);
                portals_.push_back(std::move(back_part));
                attach(static_cast<int>(portals_.size()) - 1, back_child);
            }
        }
        nodes_[static_cast<std::size_t>(node)].portals.clear();
    }

    // Fills open space reachable from point entities. Reaching the outside is a leak.
    void flood_fill() {
        std::deque<int> queue;
        for (const MapEntity& e : map_.entities) {
            std::array<double, 3> o{};
            if (!e.brushes.empty() || !e.get_vec3("origin", o)) continue;
            const int leaf = leaf_for_point(to_d(o));
            if (nodes_[static_cast<std::size_t>(leaf)].contents == kContentsSolid) {
                warn(e.classname() + " at (" + e.get("origin") + ") is inside a brush");
                continue;
            }
            if (!nodes_[static_cast<std::size_t>(leaf)].reached) {
                nodes_[static_cast<std::size_t>(leaf)].reached = true;
                queue.push_back(leaf);
                fill_source_[leaf] = e.classname() + " at (" + e.get("origin") + ")";
            }
        }
        if (queue.empty()) {
            warn("no point entities in open space: outside faces not removed");
            return;
        }
        std::map<int, int> came_from;
        while (!queue.empty()) {
            const int n = queue.front();
            queue.pop_front();
            for (int pi : nodes_[static_cast<std::size_t>(n)].portals) {
                const CPortal& p = portals_[static_cast<std::size_t>(pi)];
                if (p.w.empty()) continue;
                const int other = p.nodes[0] == n ? p.nodes[1] : p.nodes[0];
                CNode& o = nodes_[static_cast<std::size_t>(other)];
                if (o.reached || o.contents == kContentsSolid) continue;
                o.reached = true;
                came_from[other] = n;
                if (other == outside_) {
                    out_.stats.leaked = true;
                    int src = n;
                    while (came_from.count(src)) src = came_from[src];
                    warn("LEAK: the outside of the map is reachable from " + fill_source_[src] +
                         ". Outside faces kept; check for gaps in the walls.");
                    return;
                }
                queue.push_back(other);
            }
        }
        // Sealed: drop faces whose front side looks into unreached (outside) space.
        for (CNode& node : nodes_) {
            if (node.leaf) continue;
            std::vector<int> kept;
            for (int fi : node.faces) {
                const CFace& f = faces_[static_cast<std::size_t>(fi)];
                const DVec3 probe = center(f.w) + f.plane.normal * 0.5;
                if (nodes_[static_cast<std::size_t>(leaf_for_point(probe))].reached) {
                    kept.push_back(fi);
                } else {
                    ++out_.stats.outside_faces_removed;
                }
            }
            node.faces = std::move(kept);
        }
    }

    // ------------------------------------------------------------------------------------
    // Output

    static Face to_face(const CFace& cf) {
        Face f;
        for (const DVec3& v : cf.w) f.verts.push_back(to_f({snap(v.x), snap(v.y), snap(v.z)}));
        f.plane = {to_f(cf.plane.normal), static_cast<float>(cf.plane.dist)};
        f.tex = cf.tex;
        compute_face_extents(f);
        return f;
    }

    int emit_node(int cn) {
        World& w = out_.world;
        const CNode& c = nodes_[static_cast<std::size_t>(cn)];
        if (c.leaf) {
            BspLeaf leaf;
            leaf.contents = c.contents == kContentsSolid ? kContentsSolid : kContentsEmpty;
            w.leaves.push_back(leaf);
            return -static_cast<int>(w.leaves.size());
        }
        const int idx = static_cast<int>(w.nodes.size());
        w.nodes.push_back({});
        {
            BspNode& n = w.nodes.back();
            n.plane = {to_f(c.plane.normal), static_cast<float>(c.plane.dist)};
            n.first_face = static_cast<int>(w.faces.size());
        }
        Vec3 mins{1e30f, 1e30f, 1e30f}, maxs{-1e30f, -1e30f, -1e30f};
        const auto grow = [&](Vec3 a, Vec3 b) {
            mins = {std::min(mins.x, a.x), std::min(mins.y, a.y), std::min(mins.z, a.z)};
            maxs = {std::max(maxs.x, b.x), std::max(maxs.y, b.y), std::max(maxs.z, b.z)};
        };
        for (int fi : c.faces) {
            Face f = to_face(faces_[static_cast<std::size_t>(fi)]);
            for (const Vec3& v : f.verts) grow(v, v);
            w.faces.push_back(std::move(f));
        }
        w.nodes[static_cast<std::size_t>(idx)].num_faces =
            static_cast<int>(w.faces.size()) - w.nodes[static_cast<std::size_t>(idx)].first_face;
        const int c0 = emit_node(c.children[0]);
        const int c1 = emit_node(c.children[1]);
        for (int child : {c0, c1}) {
            if (child < 0) continue;
            const BspNode& cnode = w.nodes[static_cast<std::size_t>(child)];
            if (cnode.mins.x <= cnode.maxs.x) grow(cnode.mins, cnode.maxs);
        }
        BspNode& n = w.nodes[static_cast<std::size_t>(idx)];
        n.children[0] = c0;
        n.children[1] = c1;
        n.mins = mins;
        n.maxs = maxs;
        return idx;
    }

    // Collision brushes: the brush's own planes plus bevels. Bevels are extra planes that
    // touch the brush at an edge or corner; without them a box sweeping past an angled edge
    // would be pushed out too far (the box-expanded brush must stay convex and tight).
    static void emit_collision(const std::vector<Brush>& brushes, std::vector<CollisionBrush>& out) {
        for (const Brush& b : brushes) {
            CollisionBrush cb;
            cb.contents = b.clip ? kBrushPlayerClip : kBrushSolid;
            cb.mins = to_f(b.mins);
            cb.maxs = to_f(b.maxs);
            std::vector<DPlane> planes;
            const auto add = [&](DPlane p) {
                for (const DPlane& q : planes)
                    if (dot(q.normal, p.normal) > 0.9999 && std::abs(q.dist - p.dist) < 0.01) return;
                planes.push_back(p);
            };
            for (const BrushSide& s : b.sides)
                if (!s.w.empty()) add(s.plane);
            // Axial bevels: the brush's bounding box faces.
            for (int a = 0; a < 3; ++a) {
                DVec3 n;
                n[a] = 1;
                add({n, b.maxs[a]});
                add({-n, -b.mins[a]});
            }
            // Edge bevels: planes through each edge, perpendicular-ish to an axis, that have
            // the whole brush behind them.
            for (const BrushSide& s : b.sides) {
                for (std::size_t i = 0; i < s.w.size(); ++i) {
                    const DVec3 e = s.w[(i + 1) % s.w.size()] - s.w[i];
                    if (length(e) < 0.5) continue;
                    for (int a = 0; a < 3; ++a) {
                        for (double sign : {-1.0, 1.0}) {
                            DVec3 axis;
                            axis[a] = sign;
                            DVec3 n = cross(e, axis);
                            if (length(n) < 0.5) continue;
                            n = normalize(n);
                            const DPlane p{n, dot(n, s.w[i])};
                            bool behind = true;
                            for (const BrushSide& o : b.sides)
                                for (const DVec3& v : o.w)
                                    if (p.distance_to(v) > 0.1) behind = false;
                            if (behind) add(p);
                        }
                    }
                }
            }
            for (const DPlane& p : planes)
                cb.planes.push_back({to_f(p.normal), static_cast<float>(p.dist)});
            out.push_back(std::move(cb));
        }
    }

    // Brush entities (doors, buttons, triggers...) become submodels: faces and collision
    // brushes of their own, outside the world BSP, so they can move. Triggers get no faces.
    void emit_models(std::vector<MapEntity>& ents) {
        World& w = out_.world;
        for (MapEntity& e : ents) {
            const std::string cls = e.classname();
            if (e.brushes.empty() || cls == "worldspawn" || cls == "func_group" || cls == "func_detail") continue;
            std::vector<Brush> brushes;
            add_entity_brushes(e, brushes);
            if (brushes.empty()) continue;
            Submodel m;
            m.first_face = static_cast<int>(w.faces.size());
            m.mins = {1e30f, 1e30f, 1e30f};
            m.maxs = {-1e30f, -1e30f, -1e30f};
            for (const Brush& b : brushes) {
                const Vec3 lo = to_f(b.mins), hi = to_f(b.maxs);
                m.mins = {std::min(m.mins.x, lo.x), std::min(m.mins.y, lo.y), std::min(m.mins.z, lo.z)};
                m.maxs = {std::max(m.maxs.x, hi.x), std::max(m.maxs.y, hi.y), std::max(m.maxs.z, hi.z)};
            }
            if (cls.rfind("trigger_", 0) != 0) {
                std::vector<CFace> faces;
                csg_brushes(brushes, faces, false);
                for (const CFace& cf : faces) w.faces.push_back(to_face(cf));
            }
            m.num_faces = static_cast<int>(w.faces.size()) - m.first_face;
            emit_collision(brushes, m.brushes);
            e.keys.emplace_back("model", "*" + std::to_string(w.models.size()));
            w.models.push_back(std::move(m));
        }
        out_.stats.models = static_cast<int>(w.models.size());
    }

    // Brush entities are lit where the map put them, so a door's underside (against the
    // floor) or hidden edges come out black, and show once the door moves. Give each face at
    // least part of its model's average light.
    void lift_model_light() {
        World& w = out_.world;
        for (const Submodel& m : w.models) {
            double sum = 0.0;
            long long n = 0;
            for (int i = 0; i < m.num_faces; ++i) {
                const Face& f = w.faces[static_cast<std::size_t>(m.first_face + i)];
                if (f.num_styles == 0) continue;
                const std::size_t plane = f.lightmap_size();
                for (std::size_t k = 0; k < plane; ++k) sum += f.lightmap[k];
                n += static_cast<long long>(plane);
            }
            if (n == 0) continue;
            const auto floor_v = static_cast<std::uint8_t>(std::clamp(sum / static_cast<double>(n) * 0.6, 0.0, 255.0));
            for (int i = 0; i < m.num_faces; ++i) {
                Face& f = w.faces[static_cast<std::size_t>(m.first_face + i)];
                if (f.num_styles == 0) continue;
                const std::size_t plane = f.lightmap_size();
                for (std::size_t k = 0; k < plane; ++k) f.lightmap[k] = std::max(f.lightmap[k], floor_v);
            }
        }
    }

    void emit() {
        World& w = out_.world;
        std::vector<MapEntity> ents = map_.entities;  // gets "model" and "style" keys added
        const MapEntity& ws = ents[0];
        w.ambient = static_cast<float>(ws.get_number("_ambient", 6.0));
        bool have_spawn = false;
        // Lights with a targetname can be switched by triggers: each name gets its own style
        // (kFirstSwitchStyle and up), stored back into the entity for the game to drive.
        std::map<std::string, int> switch_styles;
        for (MapEntity& e : ents) {
            std::array<double, 3> o{};
            const std::string cls = e.classname();
            if (cls == "light" && e.get_vec3("origin", o)) {
                PointLight l;
                l.origin = to_f(to_d(o));
                l.intensity = static_cast<float>(e.get_number("light", 300.0));
                l.falloff = static_cast<float>(std::max(0.01, e.get_number("wait", 1.0)));
                l.style = static_cast<int>(e.get_number("style", 0.0));
                if (l.style < 0 || l.style >= kFirstSwitchStyle) {
                    warn("light at (" + e.get("origin") + ") has style out of range, using 0");
                    l.style = 0;
                }
                const std::string name = e.get("targetname");
                if (!name.empty()) {
                    auto it = switch_styles.find(name);
                    if (it == switch_styles.end()) {
                        const int st = kFirstSwitchStyle + static_cast<int>(switch_styles.size());
                        if (st >= kNumLightStyles) {
                            warn("too many switchable light names; '" + name + "' stays steady");
                        } else {
                            it = switch_styles.emplace(name, st).first;
                        }
                    }
                    if (it != switch_styles.end()) {
                        l.style = it->second;
                        e.keys.erase(std::remove_if(e.keys.begin(), e.keys.end(),
                                                    [](const auto& kv) { return kv.first == "style"; }),
                                     e.keys.end());
                        e.keys.emplace_back("style", std::to_string(l.style));
                    }
                }
                w.lights.push_back(l);
            } else if (cls == "info_player_start" && e.get_vec3("origin", o) && !have_spawn) {
                w.spawn_origin = to_f(to_d(o));
                w.spawn_yaw = static_cast<float>(e.get_number("angle", 0.0));
                have_spawn = true;
            }
        }
        if (!have_spawn) warn("no info_player_start");
        out_.stats.lights = static_cast<int>(w.lights.size());
        emit_node(root_);
        emit_collision(brushes_, w.brushes);
        emit_models(ents);
        if (options_.lighting) {
            out_.stats.light = light_world(w, options_.light);
            if (out_.stats.light.style_overflows > 0)
                warn(std::to_string(out_.stats.light.style_overflows) + " face/light pairs dropped: more than " +
                     std::to_string(kMaxFaceStyles) + " light styles on one face");
        }
        if (options_.lighting) lift_model_light();
        w.entities = serialize_entity_keys(ents);
        out_.stats.nodes = static_cast<int>(w.nodes.size());
        out_.stats.leaves = static_cast<int>(w.leaves.size());
        out_.stats.final_faces = static_cast<int>(w.faces.size());
    }

    const MapParseResult& map_;
    const CompileOptions& options_;
    CompileResult& out_;
    std::vector<Brush> brushes_;
    std::vector<CFace> faces_;
    std::vector<CNode> nodes_;
    std::vector<CPortal> portals_;
    std::map<std::string, int> texture_lookup_;
    std::map<int, std::string> fill_source_;
    int root_ = -1;
    int outside_ = -1;
};

}  // namespace

CompileResult compile_map(const MapParseResult& map, const CompileOptions& options) {
    CompileResult result;
    if (!map.ok()) {
        result.error = "parse error: " + map.error;
        return result;
    }
    // World brushes textured with a liquid ('*' names) on every side are moved into one
    // func_liquid entity: drawn and warped like a brush entity, never solid, never carving.
    MapParseResult m = map;
    if (!m.entities.empty()) {
        MapEntity liquid;
        liquid.keys = {{"classname", "func_liquid"}};
        auto& world_brushes = m.entities[0].brushes;
        for (auto it = world_brushes.begin(); it != world_brushes.end();) {
            const bool all_liquid = !it->faces.empty() &&
                std::all_of(it->faces.begin(), it->faces.end(),
                            [](const MapBrushFace& f) { return is_liquid_texture(f.texture); });
            if (all_liquid) {
                if (liquid.brushes.empty()) liquid.keys.emplace_back("liquid", base_name(it->faces[0].texture).substr(1));
                liquid.brushes.push_back(*it);
                it = world_brushes.erase(it);
            } else {
                ++it;
            }
        }
        if (!liquid.brushes.empty()) m.entities.push_back(std::move(liquid));
    }
    Compiler(m, options, result).run();
    return result;
}

}  // namespace gv::compiler
