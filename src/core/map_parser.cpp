#include "core/map_parser.h"

#include <cctype>
#include <cstdlib>
#include <sstream>

namespace gv {

const std::string* MapEntity::find(std::string_view key) const {
    for (const auto& [k, v] : keys)
        if (k == key) return &v;
    return nullptr;
}

std::string MapEntity::get(std::string_view key, std::string_view fallback) const {
    const std::string* v = find(key);
    return v ? *v : std::string(fallback);
}

double MapEntity::get_number(std::string_view key, double fallback) const {
    const std::string* v = find(key);
    if (!v || v->empty()) return fallback;
    char* end = nullptr;
    const double d = std::strtod(v->c_str(), &end);
    return end == v->c_str() ? fallback : d;
}

bool MapEntity::get_vec3(std::string_view key, std::array<double, 3>& out) const {
    const std::string* v = find(key);
    if (!v) return false;
    std::istringstream ss(*v);
    return static_cast<bool>(ss >> out[0] >> out[1] >> out[2]);
}

namespace {

class Lexer {
public:
    explicit Lexer(std::string_view text) : text_(text) {}

    // Returns false at end of input. Quoted strings come back without quotes.
    bool next(std::string& tok, bool& quoted) {
        skip_space_and_comments();
        if (pos_ >= text_.size()) return false;
        quoted = false;
        tok.clear();
        const char c = text_[pos_];
        if (c == '"') {
            quoted = true;
            ++pos_;
            while (pos_ < text_.size() && text_[pos_] != '"') {
                if (text_[pos_] == '\n') ++line_;
                tok += text_[pos_++];
            }
            ++pos_;
            return true;
        }
        if (c == '{' || c == '}' || c == '(' || c == ')' || c == '[' || c == ']') {
            tok = c;
            ++pos_;
            return true;
        }
        while (pos_ < text_.size() && !std::isspace(static_cast<unsigned char>(text_[pos_])) &&
               text_[pos_] != '(' && text_[pos_] != ')' && text_[pos_] != '[' &&
               text_[pos_] != ']' && text_[pos_] != '{' && text_[pos_] != '}' && text_[pos_] != '"') {
            tok += text_[pos_++];
        }
        return true;
    }

    bool peek(std::string& tok) {
        const std::size_t save_pos = pos_;
        const int save_line = line_;
        bool q = false;
        const bool ok = next(tok, q);
        pos_ = save_pos;
        line_ = save_line;
        return ok;
    }

    int line() const { return line_; }

private:
    void skip_space_and_comments() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '\n') {
                ++line_;
                ++pos_;
            } else if (std::isspace(static_cast<unsigned char>(c))) {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                while (pos_ < text_.size() && text_[pos_] != '\n') ++pos_;
            } else {
                break;
            }
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0;
    int line_ = 1;
};

struct Parser {
    Lexer lex;
    std::string error;

    bool fail(const std::string& msg) {
        if (error.empty()) error = "line " + std::to_string(lex.line()) + ": " + msg;
        return false;
    }

    bool expect(std::string_view want) {
        std::string tok;
        bool q = false;
        if (!lex.next(tok, q) || q || tok != want)
            return fail("expected '" + std::string(want) + "', got '" + tok + "'");
        return true;
    }

    bool number(double& out) {
        std::string tok;
        bool q = false;
        if (!lex.next(tok, q)) return fail("unexpected end of file");
        char* end = nullptr;
        out = std::strtod(tok.c_str(), &end);
        if (end == tok.c_str() || *end != '\0') return fail("expected number, got '" + tok + "'");
        return true;
    }

    bool face(MapBrushFace& f) {
        for (auto& p : f.points) {
            if (!expect("(")) return false;
            for (double& c : p)
                if (!number(c)) return false;
            if (!expect(")")) return false;
        }
        bool q = false;
        if (!lex.next(f.texture, q)) return fail("expected texture name");
        std::string tok;
        lex.peek(tok);
        if (tok == "[") {
            f.valve = true;
            for (int axis = 0; axis < 2; ++axis) {
                auto& a = axis == 0 ? f.u_axis : f.v_axis;
                if (!expect("[")) return false;
                for (double& c : a)
                    if (!number(c)) return false;
                if (!number(f.offset[axis])) return false;
                if (!expect("]")) return false;
            }
        } else {
            if (!number(f.offset[0]) || !number(f.offset[1])) return false;
        }
        if (!number(f.rotation) || !number(f.scale[0]) || !number(f.scale[1])) return false;
        // Quake 2/3 style trailing content/flags/value numbers: ignore them.
        while (lex.peek(tok) && tok != "(" && tok != "}") {
            double ignored = 0;
            if (!number(ignored)) return false;
        }
        if (f.scale[0] == 0) f.scale[0] = 1;
        if (f.scale[1] == 0) f.scale[1] = 1;
        return true;
    }

    bool brush(MapBrush& b) {
        b.line = lex.line();
        std::string tok;
        while (true) {
            if (!lex.peek(tok)) return fail("unexpected end of file in brush");
            if (tok == "}") {
                bool q = false;
                lex.next(tok, q);
                return true;
            }
            if (tok != "(") return fail("unsupported brush syntax near '" + tok + "' (patches?)");
            MapBrushFace f;
            if (!face(f)) return false;
            b.faces.push_back(std::move(f));
        }
    }

    bool entity(MapEntity& e) {
        std::string tok;
        bool quoted = false;
        while (true) {
            if (!lex.next(tok, quoted)) return fail("unexpected end of file in entity");
            if (quoted) {
                std::string value;
                bool vq = false;
                if (!lex.next(value, vq) || !vq) return fail("expected value for key '" + tok + "'");
                e.keys.emplace_back(tok, value);
            } else if (tok == "{") {
                MapBrush b;
                if (!brush(b)) return false;
                e.brushes.push_back(std::move(b));
            } else if (tok == "}") {
                return true;
            } else {
                return fail("unexpected '" + tok + "' in entity");
            }
        }
    }
};

}  // namespace

MapParseResult parse_map(std::string_view text) {
    MapParseResult result;
    Parser p{Lexer(text), {}};
    std::string tok;
    bool quoted = false;
    while (p.lex.next(tok, quoted)) {
        if (quoted || tok != "{") {
            p.fail("expected '{' to start an entity, got '" + tok + "'");
            break;
        }
        MapEntity e;
        if (!p.entity(e)) break;
        result.entities.push_back(std::move(e));
    }
    result.error = p.error;
    return result;
}

std::string serialize_entity_keys(const std::vector<MapEntity>& entities) {
    std::string out;
    for (const auto& e : entities) {
        out += "{\n";
        for (const auto& [k, v] : e.keys) out += "\"" + k + "\" \"" + v + "\"\n";
        out += "}\n";
    }
    return out;
}

}  // namespace gv
