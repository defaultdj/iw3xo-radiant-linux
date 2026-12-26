#include "iw3xo/brushes.hpp"

#include "iw3xo/text.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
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
    const char* limit = line.data() + line.size();
    // iwmap always uses a decimal point, even after Qt adopts LC_NUMERIC.
    // from_chars accepts a leading minus but requires us to consume a plus.
    if (*begin == '+') {
        ++begin;
        if (begin == limit || *begin == '-') return false;
    }
    const auto [end, error] = std::from_chars(begin, limit, result);
    if (error != std::errc{} || !std::isfinite(result)) {
        return false;
    }
    if (end != limit && *end != ')' &&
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

PlaneLineResult plane_line(const std::string& line, Plane& plane, std::size_t offset) {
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
            skip_space(view, cursor);
            auto& span = parsed.coordinate_spans[point * 3 + component];
            span.begin = offset + cursor;
            if (!number(view, cursor, parsed.points[point][component])) {
                return PlaneLineResult::Invalid;
            }
            span.end = offset + cursor;
        }
        if (!consume(view, cursor, ')')) {
            return PlaneLineResult::Invalid;
        }
    }

    skip_space(view, cursor);
    parsed.material_span.begin = offset + cursor;
    if (!material(view, cursor, parsed.material)) {
        return PlaneLineResult::Invalid;
    }
    parsed.material_span.end = offset + cursor;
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
            if ((tokens[token].text == "mesh" || tokens[token].text == "curve") &&
                tokens[token + 1].kind == text::TokenKind::LeftBrace) {
                brush.kind = tokens[token].text;
                break;
            }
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

    if (brush.kind == "mesh" || brush.kind == "curve") {
        std::istringstream lines(raw);
        std::string line;
        std::size_t line_number = opening.line;
        while (std::getline(lines, line)) {
            const auto row = trim(line);
            if (row == "(") {
                brush.mesh_rows.emplace_back();
                brush.mesh_uv.emplace_back();
            } else if (row.starts_with("v ") || row.starts_with("v\t")) {
                std::size_t cursor = 1;
                math::Vec3 point{};
                for (float& component : point) {
                    if (brush.mesh_rows.empty() || !number(row, cursor, component) ||
                        !std::isfinite(component)) {
                        throw text::ParseError(source_name, line_number, 1, "invalid mesh vertex");
                    }
                }
                brush.mesh_rows.back().push_back(point);
                math::Vec2 uv{};
                const auto tag = row.find(" t ", cursor);
                if (tag != std::string::npos) {
                    cursor = tag + 3;
                    for (float& n : uv) {
                        if (!number(row, cursor, n)) break;
                    }
                }
                brush.mesh_uv.back().push_back(uv);
            } else if (brush.mesh_rows.empty() && !row.empty() && row != "{" &&
                       row != brush.kind && !row.starts_with("layer ") &&
                       !row.starts_with("contents ") && !row.starts_with("smoothing ") &&
                       !row.starts_with("//")) {
                if (brush.mesh_material.empty()) brush.mesh_material = row;

            }
            ++line_number;
        }
        return brush;
    }

    // patchDef2/terrainDef use different nested data layouts. Their raw source
    // is retained, while plane parsing is intended for legacy/brushDef2 brushes.
    if (brush.kind != "patchDef2" && brush.kind != "terrainDef") {
        std::istringstream lines(raw);
        std::string line;
        std::size_t line_index = 0, offset = 0;
        while (std::getline(lines, line)) {
            const auto length = line.size() + 1;
            if (!line.empty() && line.back() == '\r') {
                line.pop_back();
            }
            Plane plane;
            const auto result = plane_line(line, plane, offset);
            offset += length;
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

using DVec3 = std::array<double, 3>;
using DMat3 = std::array<std::array<double, 3>, 3>;

struct PlaneGeometry {
    DVec3 normal{};
    double distance = 0.0;
};

struct ClosedGeometry {
    bool bounded = false;
    bool has_vertices = false;
    bool full_dimensional = false;
    Bounds bounds;
};

DVec3 to_double(const math::Vec3& value) {
    return DVec3{value[0], value[1], value[2]};
}

DVec3 subtract(const DVec3& left, const DVec3& right) {
    return DVec3{left[0] - right[0], left[1] - right[1], left[2] - right[2]};
}

DVec3 cross_product(const DVec3& left, const DVec3& right) {
    return DVec3{left[1] * right[2] - left[2] * right[1],
                 left[2] * right[0] - left[0] * right[2],
                 left[0] * right[1] - left[1] * right[0]};
}

double dot_product(const DVec3& left, const DVec3& right) {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
}

double length_of(const DVec3& value) {
    return std::sqrt(dot_product(value, value));
}

bool finite_vector(const DVec3& value) {
    return std::isfinite(value[0]) && std::isfinite(value[1]) &&
           std::isfinite(value[2]);
}

double determinant(const DMat3& matrix) {
    return matrix[0][0] *
               (matrix[1][1] * matrix[2][2] - matrix[1][2] * matrix[2][1]) -
           matrix[0][1] *
               (matrix[1][0] * matrix[2][2] - matrix[1][2] * matrix[2][0]) +
           matrix[0][2] *
               (matrix[1][0] * matrix[2][1] - matrix[1][1] * matrix[2][0]);
}

bool make_plane_geometry(const Plane& plane, PlaneGeometry& result) {
    const DVec3 p0 = to_double(plane.points[0]);
    const DVec3 p1 = to_double(plane.points[1]);
    const DVec3 p2 = to_double(plane.points[2]);
    if (!finite_vector(p0) || !finite_vector(p1) || !finite_vector(p2)) {
        return false;
    }

    const DVec3 first = subtract(p1, p0);
    const DVec3 second = subtract(p2, p0);
    const DVec3 normal = cross_product(second, first);
    const double normal_length = length_of(normal);
    const double scale = length_of(first) * length_of(second);
    if (!std::isfinite(normal_length) || !std::isfinite(scale) ||
        !(scale > 0.0) || normal_length <= 1.0e-12 * scale) {
        return false;
    }

    result.normal = DVec3{normal[0] / normal_length, normal[1] / normal_length,
                          normal[2] / normal_length};
    result.distance = dot_product(result.normal, p0);
    return finite_vector(result.normal) && std::isfinite(result.distance);
}

bool intersect_planes(const PlaneGeometry& first, const PlaneGeometry& second,
                      const PlaneGeometry& third, DVec3& point) {
    const std::array<DVec3, 3> normals{first.normal, second.normal, third.normal};
    const DVec3 distances{first.distance, second.distance, third.distance};
    DMat3 matrix{};
    for (std::size_t row = 0; row < 3; ++row) {
        for (std::size_t column = 0; column < 3; ++column) {
            matrix[row][column] = normals[row][column];
        }
    }

    const double det = determinant(matrix);
    if (!std::isfinite(det) || std::abs(det) <= 1.0e-12) {
        return false;
    }
    for (std::size_t column = 0; column < 3; ++column) {
        DMat3 replaced = matrix;
        for (std::size_t row = 0; row < 3; ++row) {
            replaced[row][column] = distances[row];
        }
        point[column] = determinant(replaced) / det;
    }
    return finite_vector(point);
}

bool inside_all_planes(const DVec3& point,
                       const std::vector<PlaneGeometry>& planes) {
    for (const auto& plane : planes) {
        const double value = dot_product(plane.normal, point);
        if (!std::isfinite(value)) {
            return false;
        }
        const double scale =
            std::max(1.0, std::max(std::abs(value), std::abs(plane.distance)));
        const double tolerance = 1.0e-5 + 1.0e-10 * scale;
        if (value > plane.distance + tolerance) {
            return false;
        }
    }
    return true;
}

// A nonempty intersection of half-spaces is bounded exactly when its
// recession cone contains only zero. In 3D, if the normals span R^3, every
// nonzero extreme ray has two independent active constraints, so it is enough
// to test the directions given by pairs of normal cross products.
bool bounded_normals(const std::vector<PlaneGeometry>& planes) {
    bool full_rank = false;
    for (std::size_t first = 0; first < planes.size() && !full_rank; ++first) {
        for (std::size_t second = first + 1;
             second < planes.size() && !full_rank; ++second) {
            for (std::size_t third = second + 1; third < planes.size(); ++third) {
                const DMat3 matrix{{planes[first].normal, planes[second].normal,
                                    planes[third].normal}};
                if (std::abs(determinant(matrix)) > 1.0e-10) {
                    full_rank = true;
                    break;
                }
            }
        }
    }
    if (!full_rank) {
        return false;
    }

    for (std::size_t first = 0; first < planes.size(); ++first) {
        for (std::size_t second = first + 1; second < planes.size(); ++second) {
            DVec3 direction = cross_product(planes[first].normal, planes[second].normal);
            const double direction_length = length_of(direction);
            if (!std::isfinite(direction_length) || direction_length <= 1.0e-10) {
                continue;
            }
            for (std::size_t axis = 0; axis < 3; ++axis) {
                direction[axis] /= direction_length;
            }
            for (int sign = -1; sign <= 1; sign += 2) {
                DVec3 candidate{};
                for (std::size_t axis = 0; axis < 3; ++axis) {
                    candidate[axis] = static_cast<double>(sign) * direction[axis];
                }
                bool recession = true;
                for (const auto& plane : planes) {
                    if (dot_product(plane.normal, candidate) > 1.0e-9) {
                        recession = false;
                        break;
                    }
                }
                if (recession) {
                    return false;
                }
            }
        }
    }
    return true;
}

bool full_dimensional_vertices(const std::vector<DVec3>& vertices) {
    if (vertices.size() < 4) {
        return false;
    }

    const DVec3& origin = vertices.front();
    DVec3 first{};
    double first_length_squared = 0.0;
    double largest_difference_squared = 0.0;
    for (std::size_t index = 1; index < vertices.size(); ++index) {
        const DVec3 difference = subtract(vertices[index], origin);
        const double length_squared = dot_product(difference, difference);
        if (!std::isfinite(length_squared)) {
            return false;
        }
        largest_difference_squared =
            std::max(largest_difference_squared, length_squared);
        if (length_squared > first_length_squared) {
            first = difference;
            first_length_squared = length_squared;
        }
    }
    if (!(first_length_squared > 0.0)) {
        return false;
    }

    DVec3 normal{};
    double normal_length_squared = 0.0;
    for (std::size_t index = 1; index < vertices.size(); ++index) {
        const DVec3 difference = subtract(vertices[index], origin);
        const DVec3 candidate = cross_product(first, difference);
        const double length_squared = dot_product(candidate, candidate);
        if (length_squared > normal_length_squared) {
            normal = candidate;
            normal_length_squared = length_squared;
        }
    }
    const double plane_tolerance =
        1.0e-24 * first_length_squared * largest_difference_squared;
    if (!(normal_length_squared > plane_tolerance) ||
        !std::isfinite(normal_length_squared)) {
        return false;
    }

    double largest_projection = 0.0;
    for (std::size_t index = 1; index < vertices.size(); ++index) {
        const DVec3 difference = subtract(vertices[index], origin);
        largest_projection =
            std::max(largest_projection, std::abs(dot_product(normal, difference)));
    }
    const double volume_tolerance =
        1.0e-12 * std::sqrt(normal_length_squared * largest_difference_squared);
    return largest_projection > volume_tolerance;
}

bool set_bounds(const std::vector<DVec3>& vertices, Bounds& result) {
    DVec3 minimum = vertices.front();
    DVec3 maximum = vertices.front();
    for (const auto& vertex : vertices) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
            minimum[axis] = std::min(minimum[axis], vertex[axis]);
            maximum[axis] = std::max(maximum[axis], vertex[axis]);
        }
    }
    for (std::size_t axis = 0; axis < 3; ++axis) {
        if (std::abs(minimum[axis]) > std::numeric_limits<float>::max() ||
            std::abs(maximum[axis]) > std::numeric_limits<float>::max()) {
            return false;
        }
        result.minimum[axis] = static_cast<float>(minimum[axis]);
        result.maximum[axis] = static_cast<float>(maximum[axis]);
    }
    result.valid = true;
    return true;
}

ClosedGeometry analyse_closed(const std::vector<PlaneGeometry>& planes,
                              std::vector<Edge>* edges = nullptr) {
    // Each pair of intersecting planes defines a line. Its extreme surviving
    // intersections with other planes delimit one edge of the solid.
    std::map<std::pair<std::size_t, std::size_t>, std::vector<DVec3>> lines;
    ClosedGeometry result;
    if (!bounded_normals(planes)) {
        return result;
    }
    result.bounded = true;

    std::vector<DVec3> vertices;
    for (std::size_t first = 0; first < planes.size(); ++first) {
        for (std::size_t second = first + 1; second < planes.size(); ++second) {
            for (std::size_t third = second + 1; third < planes.size(); ++third) {
                DVec3 candidate{};
                if (!intersect_planes(planes[first], planes[second], planes[third],
                                      candidate) ||
                    !inside_all_planes(candidate, planes)) {
                    continue;
                }
                vertices.push_back(candidate);
                if (edges) {
                    lines[{first, second}].push_back(candidate);
                    lines[{first, third}].push_back(candidate);
                    lines[{second, third}].push_back(candidate);
                }
            }
        }
    }

    result.has_vertices = !vertices.empty();
    if (!result.has_vertices) {
        return result;
    }
    result.full_dimensional = full_dimensional_vertices(vertices);
    if (result.full_dimensional) {
        if (set_bounds(vertices, result.bounds) && edges) {
            for (const auto& [pair, points] : lines) {
                const auto axis = cross_product(planes[pair.first].normal, planes[pair.second].normal);
                const auto [lo, hi] = std::minmax_element(points.begin(), points.end(),
                    [&](const auto& a, const auto& b) { return dot_product(axis, a) < dot_product(axis, b); });
                Edge edge{};
                for (int i = 0; i < 3; ++i) {
                    edge[0][i] = static_cast<float>((*lo)[i]);
                    edge[1][i] = static_cast<float>((*hi)[i]);
                }
                if (edge[0] != edge[1]) edges->push_back(edge);
            }
        }
    }
    return result;
}

std::string brush_label(const Brush& brush) {
    return "brush '" + std::to_string(brush.entity_index + 1) + ":" +
           std::to_string(brush.index + 1) + "'";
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

std::vector<Edge> edges(const Brush& brush) {
    std::vector<Edge> result;
    if (brush.kind == "mesh" || brush.kind == "curve") {
        for (std::size_t i = 0; i < brush.mesh_rows.size(); ++i) {
            const auto& row = brush.mesh_rows[i];
            for (std::size_t j = 0; j < row.size(); ++j) {
                if (j) result.push_back({row[j - 1], row[j]});
                if (i && j < brush.mesh_rows[i - 1].size())
                    result.push_back({brush.mesh_rows[i - 1][j], row[j]});
            }
        }
    } else if (brush.planes.size() >= 4) {
        std::vector<PlaneGeometry> planes(brush.planes.size());
        for (std::size_t i = 0; i < planes.size(); ++i) {
            if (!make_plane_geometry(brush.planes[i], planes[i])) return {};
        }
        analyse_closed(planes, &result);
    }
    return result;
}

Bounds bounds(const Brush& brush) {
    if (brush.kind == "patchDef2" || brush.kind == "terrainDef" ||
        brush.planes.size() < 4) {
        return Bounds{};
    }

    std::vector<PlaneGeometry> planes;
    planes.reserve(brush.planes.size());
    for (const auto& plane : brush.planes) {
        PlaneGeometry geometry;
        if (!make_plane_geometry(plane, geometry)) {
            return Bounds{};
        }
        planes.push_back(geometry);
    }

    const ClosedGeometry geometry = analyse_closed(planes);
    return geometry.full_dimensional ? geometry.bounds : Bounds{};
}

std::vector<Diagnostic> validate(const std::vector<Brush>& brushes) {
    std::vector<Diagnostic> result;
    const auto add = [&](std::size_t line, std::size_t column,
                         const std::string& message) {
        result.push_back(Diagnostic{line, column, message});
    };

    for (const Brush& brush : brushes) {
        // patchDef2 and terrainDef use nested data layouts rather than the
        // plane list parsed for legacy and brushDef2 brushes.
        if (brush.kind == "patchDef2" || brush.kind == "terrainDef" || brush.kind == "mesh" || brush.kind == "curve") {
            continue;
        }

        const std::string label = brush_label(brush);
        if (brush.planes.size() < 4) {
            add(brush.line, brush.column, label + " has fewer than four planes");
        }

        std::vector<PlaneGeometry> planes;
        planes.reserve(brush.planes.size());
        bool planes_valid = true;
        for (const auto& plane : brush.planes) {
            PlaneGeometry geometry;
            if (!make_plane_geometry(plane, geometry)) {
                add(plane.line, 1,
                    label + " has a degenerate or non-finite plane");
                planes_valid = false;
                continue;
            }
            planes.push_back(geometry);
        }
        if (!planes_valid || brush.planes.size() < 4) {
            continue;
        }

        const ClosedGeometry geometry = analyse_closed(planes);
        if (!geometry.bounded) {
            add(brush.line, brush.column,
                label + " planes do not form a bounded volume; check plane winding");
        } else if (!geometry.has_vertices) {
            add(brush.line, brush.column,
                label + " has no enclosed interior; check plane winding");
        } else if (!geometry.full_dimensional) {
            add(brush.line, brush.column, label + " has zero volume");
        }
    }
    return result;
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
