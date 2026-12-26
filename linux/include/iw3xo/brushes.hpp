#pragma once

#include "iw3xo/math.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace iw3xo::brushes {

struct Span { std::size_t begin = 0, end = 0; };

struct Plane {
    std::array<math::Vec3, 3> points{};
    std::string material;
    std::string arguments;
    std::size_t line = 1;

    // Byte offsets within the source brush block.
    std::array<Span, 9> coordinate_spans{};
    Span material_span{};

    // Normal follows the .map format convention (p2 - p0) x (p1 - p0), as in id
    // Software's PlaneFromPoints(): it points away from the brush interior and
    // the inside half-space satisfies dot(normal, x) <= distance.
    // A degenerate plane produces a zero normal and distance zero.
    [[nodiscard]] math::Vec3 normal() const;
    [[nodiscard]] float distance() const;
};

using Edge = std::array<math::Vec3, 2>;

struct Brush {
    std::size_t entity_index = 0; // zero-based, matching entities::Document
    std::size_t index = 0;        // zero-based within its entity
    std::string kind = "legacy";  // legacy, brushDef2, patchDef2, terrainDef, mesh, curve
    std::string contents;
    std::string layer;
    std::vector<Plane> planes;
    std::vector<std::vector<math::Vec3>> mesh_rows;
    std::vector<std::vector<math::Vec2>> mesh_uv;
    std::string mesh_material;
    std::size_t source_begin = 0;
    std::size_t source_end = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

// Bounds of the closed convex brush, calculated from intersections of its
// planes. Plane definition points are not necessarily brush vertices.
// valid is false for open, degenerate, empty, or nested-layout brushes.
struct Bounds {
    math::Vec3 minimum{};
    math::Vec3 maximum{};
    bool valid = false;
};

struct Diagnostic {
    std::size_t line = 1;
    std::size_t column = 1;
    std::string message;
};

// Geometry checks use the outward half-space convention documented on Plane.
// patchDef2 and terrainDef are skipped because their nested layouts do not
// currently produce a plane list.
[[nodiscard]] std::vector<Edge> edges(const Brush& brush);
[[nodiscard]] Bounds bounds(const Brush& brush);
[[nodiscard]] std::vector<Diagnostic> validate(const std::vector<Brush>& brushes);

// Parses brush blocks without changing the source. Entity and brush indexes
// are zero-based in the API and are made 1-based by the CLI.
[[nodiscard]] std::vector<Brush> parse(const std::string& source,
                                       const std::string& source_name = "<memory>");

} // namespace iw3xo::brushes
