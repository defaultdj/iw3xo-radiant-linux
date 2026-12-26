#include "iw3xo/brushes.hpp"

#include "iw3xo/text.hpp"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <sstream>
#include <string_view>

namespace iw3xo::brushes {
namespace {

std::string trim(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() &&
           std::isspace(static_cast<unsigned char>(value[begin]))) {
        ++begin;
    }
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
        --end;
    }
    return std::string(value.substr(begin, end - begin));
}

void skip_space(std::string_view line, std::size_t& cursor) {
    while (cursor < line.size() &&
           std::isspace(static_cast<unsigned char>(line[cursor]))) {
        ++cursor;
    }
}

bool consume(std::string_view line, std::size_t& cursor, char expected) {
    skip_space(line, cursor);
    if (cursor >= line.size() || line[cursor] != expected) {
        return false;
    }
    ++cursor;
    return true;
}

bool number(std::string_view line, std::size_t& cursor, float& result) {
    skip_space(line, cursor);
    if (cursor >= line.size()) {
        return false;
    }
    const char* begin = line.data() + cursor;
    char* end = nullptr;
    errno = 0;
    result = std::strtof(begin, &end);
    if (end == begin || !std::isfinite(result)) {
        return false;
    }
    if (*end != '\0' && *end != ')' &&
        !std::isspace(static_cast<unsigned char>(*end))) {
        return false;
    }
    cursor = static_cast<std::size_t>(end - line.data());
    return true;
}

bool material(std::string_view line, std::size_t& cursor, std::string& result) {
    skip_space(line, cursor);
    if (cursor >= line.size()) {
        return false;
    }

    if (line[cursor] == '"') {
        ++cursor;
        result.clear();
        while (cursor < line.size()) {
            const char current = line[cursor++];
            if (current == '"') {
                return true;
            }
            if (current == '\\' && cursor < line.size()) {
                const char escaped = line[cursor++];
                switch (escaped) {
                case '\\':
                case '"':
                    result.push_back(escaped);
                    break;
                case 'n':
                    result.push_back('\n');
                    break;
                case 'r':
                    result.push_back('\r');
                    break;
                case 't':
                    result.push_back('\t');
                    break;
                default:
                    result.push_back('\\');
                    result.push_back(escaped);
                    break;
                }
            } else {
                result.push_back(current);
            }
        }
        return false;
    }

    const std::size_t begin = cursor;
    while (cursor < line.size() &&
           !std::isspace(static_cast<unsigned char>(line[cursor]))) {
        ++cursor;
    }
    result = std::string(line.substr(begin, cursor - begin));
    return !result.empty();
}

enum class PlaneLineResult { NotPlane, Valid, Invalid };

PlaneLineResult plane_line(const std::string& line, Plane& plane) {
    std::string_view view(line);
    std::size_t cursor = 0;
    skip_space(view, cursor);
    // Be tolerant of a brush opening brace on the same line as its first plane.
    if (cursor < view.size() && view[cursor] == '{') {
        ++cursor;
        skip_space(view, cursor);
    }
    if (view.substr(cursor, 5) == "plane" && cursor + 5 < view.size() &&
        std::isspace(static_cast<unsigned char>(view[cursor + 5]))) {
        cursor += 5;
        skip_space(view, cursor);
    }
    if (cursor >= view.size() || view[cursor] != '(') {
        return PlaneLineResult::NotPlane;
    }

    Plane parsed;
    for (std::size_t point = 0; point < 3; ++point) {
        if (!consume(view, cursor, '(')) {
            return PlaneLineResult::Invalid;
        }
        for (std::size_t component = 0; component < 3; ++component) {
            if (!number(view, cursor, parsed.points[point][component])) {
                return PlaneLineResult::Invalid;
            }
        }
        if (!consume(view, cursor, ')')) {
            return PlaneLineResult::Invalid;
        }
    }

    if (!material(view, cursor, parsed.material)) {
        return PlaneLineResult::Invalid;
    }
    parsed.arguments = trim(view.substr(cursor));
    plane = std::move(parsed);
    return PlaneLineResult::Valid;
}

bool known_kind(const std::string& value, std::string& kind) {
    if (value == "brushDef2" || value == "patchDef2" || value == "terrainDef") {
        kind = value;
        return true;
    }
    return false;
}

Brush parse_brush_block(const std::vector<text::Token>& tokens, std::size_t& index,
                        const std::string& source, const std::string& source_name,
                        std::size_t entity_index, std::size_t brush_index) {
    const std::size_t opening_index = index;
    const text::Token opening = tokens[index];
    std::size_t cursor = index + 1;
    std::size_t depth = 1;
    std::size_t closing_index = std::string::npos;

    while (cursor < tokens.size()) {
        const text::Token& token = tokens[cursor];
        if (token.kind == text::TokenKind::End) {
            break;
        }
        if (token.kind == text::TokenKind::LeftBrace) {
            ++depth;
        } else if (token.kind == text::TokenKind::RightBrace) {
            --depth;
            if (depth == 0) {
                closing_index = cursor;
                ++cursor;
                break;
            }
        }
        ++cursor;
    }

    if (closing_index == std::string::npos) {
        throw text::ParseError(source_name, opening.line, opening.column,
                               "unterminated brush block");
    }
    index = cursor;

    Brush brush;
    brush.entity_index = entity_index;
    brush.index = brush_index;
    brush.source_begin = opening.begin;
    brush.source_end = tokens[closing_index].end;
    brush.line = opening.line;
    brush.column = opening.column;

    if (opening_index > 0 && tokens[opening_index - 1].kind == text::TokenKind::Word) {
        static_cast<void>(known_kind(tokens[opening_index - 1].text, brush.kind));
    }
    for (std::size_t token = opening_index + 1; token < closing_index; ++token) {
        if (tokens[token].kind == text::TokenKind::Word) {
            static_cast<void>(known_kind(tokens[token].text, brush.kind));
        }
    }

    const std::string raw = source.substr(opening.begin,
                                          tokens[closing_index].end - opening.begin);
    for (std::size_t token = opening_index + 1; token < closing_index; ++token) {
        if (tokens[token].kind != text::TokenKind::Word) {
            continue;
        }
        if (tokens[token].text == "layer" && token + 1 < closing_index &&
            (tokens[token + 1].kind == text::TokenKind::String ||
             tokens[token + 1].kind == text::TokenKind::Word)) {
            brush.layer = tokens[token + 1].text;
        }
        if (tokens[token].text == "contents") {
            std::string value;
            for (std::size_t part = token + 1; part < closing_index; ++part) {
                if (tokens[part].kind == text::TokenKind::Semicolon) {
                    break;
                }
                if (!value.empty()) {
                    value.push_back(' ');
                }
                value += tokens[part].text;
            }
            brush.contents = trim(value);
        }
    }

    // patchDef2/terrainDef use different nested data layouts. Their raw source
    // is retained, while plane parsing is intended for legacy/brushDef2 brushes.
    if (brush.kind != "patchDef2" && brush.kind != "terrainDef") {
        std::istringstream lines(raw);
        std::string line;
        std::size_t line_index = 0;
        while (std::getline(lines, line)) {
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            Plane plane;
            const auto result = plane_line(line, plane);
            if (result == PlaneLineResult::Valid) {
                plane.line = opening.line + line_index;
                brush.planes.push_back(std::move(plane));
            } else if (result == PlaneLineResult::Invalid) {
                throw text::ParseError(source_name, opening.line + line_index, 1,
                                       "invalid brush plane definition");
            }
            ++line_index;
        }
    }

    return brush;
}

} // namespace

math::Vec3 Plane::normal() const {
    // Map format convention: the normal is (p3 - p1) x (p2 - p1), matching the
    // Quake/CoD .map specification and id Software's PlaneFromPoints() in
    // common/mathlib.c (CrossProduct(d2, d1) with d1 = p2 - p1, d2 = p3 - p1).
    // This points away from the brush interior, so the inside half-space is
    // dot(normal, x) <= distance. Swapping these two vectors yields inverted
    // (inward) normals and flipped winding for every face.
    const math::Vec3 third{points[2][0] - points[0][0],
                           points[2][1] - points[0][1],
                           points[2][2] - points[0][2]};
    const math::Vec3 second{points[1][0] - points[0][0],
                            points[1][1] - points[0][1],
                            points[1][2] - points[0][2]};
    math::Vec3 result = math::cross(third, second);
    static_cast<void>(math::normalize(result));
    return result;
}

float Plane::distance() const {
    const math::Vec3 normal = this->normal();
    if (math::length_squared(normal) == 0.0F) {
        return 0.0F;
    }
    return math::dot(normal, points[0]);
}

std::vector<Brush> parse(const std::string& source, const std::string& source_name) {
    const auto tokens = text::Lexer(source, source_name).tokenize();
    std::vector<Brush> result;
    std::size_t index = 0;
    std::size_t entity_index = 0;

    while (tokens[index].kind != text::TokenKind::End) {
        if (tokens[index].kind == text::TokenKind::RightBrace) {
            throw text::ParseError(source_name, tokens[index].line, tokens[index].column,
                                   "unexpected '}' outside an entity");
        }
        if (tokens[index].kind != text::TokenKind::LeftBrace) {
            ++index;
            continue;
        }

        // A top-level block is an entity. Direct nested blocks are brushes;
        // parse_brush_block consumes each complete nested block.
        ++index;
        std::size_t depth = 1;
        std::size_t brush_index = 0;
        while (depth != 0) {
            const text::Token& token = tokens[index];
            if (token.kind == text::TokenKind::End) {
                throw text::ParseError(source_name, token.line, token.column,
                                       "unterminated entity block");
            }
            if (token.kind == text::TokenKind::LeftBrace && depth == 1) {
                result.push_back(parse_brush_block(tokens, index, source, source_name,
                                                   entity_index, brush_index));
                ++brush_index;
                continue;
            }
            if (token.kind == text::TokenKind::LeftBrace) {
                ++depth;
            } else if (token.kind == text::TokenKind::RightBrace) {
                --depth;
            }
            ++index;
        }
        ++entity_index;
    }

    return result;
}

} // namespace iw3xo::brushes
