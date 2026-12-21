#pragma once

#include <array>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace gv {

// One brush side as written in a .map file. Supports the Valve 220 format that
// TrenchBroom writes, and the older "standard" axial format.
struct MapBrushFace {
    std::array<std::array<double, 3>, 3> points{};  // plane through 3 points, normal outward
    std::string texture;
    bool valve = false;
    std::array<double, 3> u_axis{}, v_axis{};  // valve only
    double offset[2] = {0, 0};
    double rotation = 0;
    double scale[2] = {1, 1};
};

struct MapBrush {
    std::vector<MapBrushFace> faces;
    int line = 0;  // source line, for error messages
};

struct MapEntity {
    std::vector<std::pair<std::string, std::string>> keys;
    std::vector<MapBrush> brushes;

    const std::string* find(std::string_view key) const;
    std::string get(std::string_view key, std::string_view fallback = {}) const;
    double get_number(std::string_view key, double fallback) const;
    // "x y z" -> values; returns false if missing or malformed.
    bool get_vec3(std::string_view key, std::array<double, 3>& out) const;
    std::string classname() const { return get("classname"); }
};

struct MapParseResult {
    std::vector<MapEntity> entities;
    std::string error;  // empty on success
    bool ok() const { return error.empty(); }
};

MapParseResult parse_map(std::string_view text);

// Writes only the key/value pairs (no brushes): the entity lump stored in .lvl files.
std::string serialize_entity_keys(const std::vector<MapEntity>& entities);

}  // namespace gv
