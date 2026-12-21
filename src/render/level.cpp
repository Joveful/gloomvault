#include "render/level.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <type_traits>
#include <vector>

namespace gv {

namespace {

constexpr char kMagic[4] = {'G', 'V', 'L', 'V'};
constexpr std::uint32_t kVersion = 4;

class Writer {
public:
    template <typename T>
    void pod(const T& v) {
        static_assert(std::is_trivially_copyable_v<T>);
        const auto* p = reinterpret_cast<const char*>(&v);
        buf.insert(buf.end(), p, p + sizeof(T));
    }
    void u32(std::uint32_t v) { pod(v); }
    void i32(std::int32_t v) { pod(v); }
    void f32(float v) { pod(v); }
    void vec(Vec3 v) { f32(v.x); f32(v.y); f32(v.z); }
    void str(const std::string& s) {
        u32(static_cast<std::uint32_t>(s.size()));
        buf.insert(buf.end(), s.begin(), s.end());
    }
    void bytes(const std::vector<std::uint8_t>& b) {
        u32(static_cast<std::uint32_t>(b.size()));
        buf.insert(buf.end(), b.begin(), b.end());
    }
    std::vector<char> buf;
};

class Reader {
public:
    explicit Reader(std::vector<char> data) : buf_(std::move(data)) {}
    template <typename T>
    T pod() {
        T v{};
        if (pos_ + sizeof(T) > buf_.size()) {
            ok = false;
            return v;
        }
        std::memcpy(&v, buf_.data() + pos_, sizeof(T));
        pos_ += sizeof(T);
        return v;
    }
    std::uint32_t u32() { return pod<std::uint32_t>(); }
    std::int32_t i32() { return pod<std::int32_t>(); }
    float f32() { return pod<float>(); }
    Vec3 vec() {
        const float x = f32(), y = f32(), z = f32();
        return {x, y, z};
    }
    // Sanity bound on counts so a corrupt file can't trigger huge allocations.
    std::uint32_t count() {
        const std::uint32_t n = u32();
        if (n > buf_.size()) ok = false;
        return ok ? n : 0;
    }
    std::string str() {
        const std::uint32_t n = count();
        if (!ok || pos_ + n > buf_.size()) {
            ok = false;
            return {};
        }
        std::string s(buf_.data() + pos_, n);
        pos_ += n;
        return s;
    }
    std::vector<std::uint8_t> bytes() {
        const std::string s = str();
        return {s.begin(), s.end()};
    }
    bool ok = true;

private:
    std::vector<char> buf_;
    std::size_t pos_ = 0;
};

void write_plane(Writer& w, const Plane& p) {
    w.vec(p.normal);
    w.f32(p.dist);
}
Plane read_plane(Reader& r) {
    Plane p;
    p.normal = r.vec();
    p.dist = r.f32();
    return p;
}

}  // namespace

bool save_level(const World& world, const std::filesystem::path& path, std::string* error) {
    Writer w;
    w.buf.insert(w.buf.end(), std::begin(kMagic), std::end(kMagic));
    w.u32(kVersion);

    w.u32(static_cast<std::uint32_t>(world.texture_names.size()));
    for (const auto& n : world.texture_names) w.str(n);

    w.u32(static_cast<std::uint32_t>(world.faces.size()));
    for (const Face& f : world.faces) {
        write_plane(w, f.plane);
        w.vec(f.tex.s_axis);
        w.f32(f.tex.s_offset);
        w.vec(f.tex.t_axis);
        w.f32(f.tex.t_offset);
        w.i32(f.tex.texture);
        w.i32(f.tex_min[0]);
        w.i32(f.tex_min[1]);
        w.i32(f.extents[0]);
        w.i32(f.extents[1]);
        w.i32(f.lm_width);
        w.i32(f.lm_height);
        w.i32(f.num_styles);
        for (std::uint8_t st : f.styles) w.pod(st);
        w.bytes(f.lightmap);
        w.u32(static_cast<std::uint32_t>(f.verts.size()));
        for (const Vec3& v : f.verts) w.vec(v);
    }

    w.u32(static_cast<std::uint32_t>(world.nodes.size()));
    for (const BspNode& n : world.nodes) {
        write_plane(w, n.plane);
        w.i32(n.children[0]);
        w.i32(n.children[1]);
        w.i32(n.first_face);
        w.i32(n.num_faces);
        w.vec(n.mins);
        w.vec(n.maxs);
    }

    w.u32(static_cast<std::uint32_t>(world.leaves.size()));
    for (const BspLeaf& l : world.leaves) w.i32(l.contents);

    w.u32(static_cast<std::uint32_t>(world.lights.size()));
    for (const PointLight& l : world.lights) {
        w.vec(l.origin);
        w.f32(l.intensity);
        w.f32(l.falloff);
        w.i32(l.style);
    }
    w.u32(static_cast<std::uint32_t>(world.brushes.size()));
    for (const CollisionBrush& b : world.brushes) {
        w.i32(b.contents);
        w.vec(b.mins);
        w.vec(b.maxs);
        w.u32(static_cast<std::uint32_t>(b.planes.size()));
        for (const Plane& p : b.planes) write_plane(w, p);
    }
    w.u32(static_cast<std::uint32_t>(world.models.size()));
    for (const Submodel& m : world.models) {
        w.i32(m.first_face);
        w.i32(m.num_faces);
        w.vec(m.mins);
        w.vec(m.maxs);
        w.u32(static_cast<std::uint32_t>(m.brushes.size()));
        for (const CollisionBrush& b : m.brushes) {
            w.i32(b.contents);
            w.vec(b.mins);
            w.vec(b.maxs);
            w.u32(static_cast<std::uint32_t>(b.planes.size()));
            for (const Plane& p : b.planes) write_plane(w, p);
        }
    }
    w.f32(world.ambient);
    w.vec(world.spawn_origin);
    w.f32(world.spawn_yaw);
    w.str(world.entities);

    std::ofstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot open " + path.string() + " for writing";
        return false;
    }
    f.write(w.buf.data(), static_cast<std::streamsize>(w.buf.size()));
    if (!f && error) *error = "write failed: " + path.string();
    return static_cast<bool>(f);
}

bool load_level(const std::filesystem::path& path, World& out, std::string* error) {
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        if (error) *error = "cannot open " + path.string();
        return false;
    }
    std::vector<char> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.size() < 8 || std::memcmp(data.data(), kMagic, 4) != 0) {
        if (error) *error = path.string() + " is not a .lvl file";
        return false;
    }
    Reader r(std::vector<char>(data.begin() + 4, data.end()));
    const std::uint32_t version = r.u32();
    if (version != kVersion) {
        if (error) *error = "unsupported .lvl version " + std::to_string(version) + " (recompile the map)";
        return false;
    }

    World w;
    const std::uint32_t num_tex = r.count();
    for (std::uint32_t i = 0; i < num_tex && r.ok; ++i) w.texture_names.push_back(r.str());

    const std::uint32_t num_faces = r.count();
    w.faces.resize(num_faces);
    for (Face& fc : w.faces) {
        fc.plane = read_plane(r);
        fc.tex.s_axis = r.vec();
        fc.tex.s_offset = r.f32();
        fc.tex.t_axis = r.vec();
        fc.tex.t_offset = r.f32();
        fc.tex.texture = r.i32();
        fc.tex_min[0] = r.i32();
        fc.tex_min[1] = r.i32();
        fc.extents[0] = r.i32();
        fc.extents[1] = r.i32();
        fc.lm_width = r.i32();
        fc.lm_height = r.i32();
        fc.num_styles = r.i32();
        for (std::uint8_t& st : fc.styles) st = r.pod<std::uint8_t>();
        fc.lightmap = r.bytes();
        const std::uint32_t nv = r.count();
        for (std::uint32_t i = 0; i < nv && r.ok; ++i) fc.verts.push_back(r.vec());
        if (!r.ok) break;
    }

    const std::uint32_t num_nodes = r.count();
    w.nodes.resize(num_nodes);
    for (BspNode& n : w.nodes) {
        n.plane = read_plane(r);
        n.children[0] = r.i32();
        n.children[1] = r.i32();
        n.first_face = r.i32();
        n.num_faces = r.i32();
        n.mins = r.vec();
        n.maxs = r.vec();
    }

    const std::uint32_t num_leaves = r.count();
    w.leaves.resize(num_leaves);
    for (BspLeaf& l : w.leaves) l.contents = r.i32();

    const std::uint32_t num_lights = r.count();
    w.lights.resize(num_lights);
    for (PointLight& l : w.lights) {
        l.origin = r.vec();
        l.intensity = r.f32();
        l.falloff = r.f32();
        l.style = r.i32();
    }
    const std::uint32_t num_brushes = r.count();
    w.brushes.resize(num_brushes);
    for (CollisionBrush& b : w.brushes) {
        b.contents = r.i32();
        b.mins = r.vec();
        b.maxs = r.vec();
        const std::uint32_t np = r.count();
        for (std::uint32_t i = 0; i < np && r.ok; ++i) b.planes.push_back(read_plane(r));
        if (!r.ok) break;
    }
    const std::uint32_t num_models = r.count();
    w.models.resize(num_models);
    for (Submodel& m : w.models) {
        m.first_face = r.i32();
        m.num_faces = r.i32();
        m.mins = r.vec();
        m.maxs = r.vec();
        const std::uint32_t nb = r.count();
        m.brushes.resize(nb);
        for (CollisionBrush& b : m.brushes) {
            b.contents = r.i32();
            b.mins = r.vec();
            b.maxs = r.vec();
            const std::uint32_t np = r.count();
            for (std::uint32_t i = 0; i < np && r.ok; ++i) b.planes.push_back(read_plane(r));
            if (!r.ok) break;
        }
        if (!r.ok) break;
    }
    w.ambient = r.f32();
    w.spawn_origin = r.vec();
    w.spawn_yaw = r.f32();
    w.entities = r.str();

    if (!r.ok) {
        if (error) *error = path.string() + " is truncated or corrupt";
        return false;
    }
    // Validate indices so a bad file can't make the renderer read out of bounds.
    const auto valid_child = [&](int c) {
        return c >= 0 ? c < static_cast<int>(w.nodes.size()) : (-1 - c) < static_cast<int>(w.leaves.size());
    };
    for (const BspNode& n : w.nodes) {
        if (!valid_child(n.children[0]) || !valid_child(n.children[1]) || n.first_face < 0 ||
            n.num_faces < 0 || n.first_face + n.num_faces > static_cast<int>(w.faces.size())) {
            if (error) *error = path.string() + " has invalid BSP data";
            return false;
        }
    }
    for (const Submodel& m : w.models) {
        if (m.first_face < 0 || m.num_faces < 0 || m.first_face + m.num_faces > static_cast<int>(w.faces.size())) {
            if (error) *error = path.string() + " has invalid model data";
            return false;
        }
    }
    for (const Face& fc : w.faces) {
        if (fc.tex.texture < 0 || fc.tex.texture >= static_cast<int>(w.texture_names.size()) ||
            fc.num_styles < 0 || fc.num_styles > kMaxFaceStyles || fc.lm_width < 0 || fc.lm_height < 0 ||
            fc.lightmap.size() != fc.lightmap_size() * static_cast<std::size_t>(fc.num_styles) ||
            fc.verts.size() < 3) {
            if (error) *error = path.string() + " has invalid face data";
            return false;
        }
    }
    out = std::move(w);
    return true;
}

}  // namespace gv
