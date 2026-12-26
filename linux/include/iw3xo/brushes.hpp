#pragma once

#include "iw3xo/math.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <vector>

namespace iw3xo::brushes {

struct Plane {
    std::array<math::Vec3, 3> points{};
    std::string material;
    std::string arguments;
    std::size_t line = 1;

    // Normal follows the .map format convention (p2 - p0) x (p1 - p0), as in id
    // Software's PlaneFromPoints(): it points away from the brush interior and
    // the inside half-space satisfies dot(normal, x) <= distance.
    // A degenerate plane produces a zero normal and distance zero.
    [[nodiscard]] math::Vec3 normal() const;
    [[nodiscard]] float distance() const;
};

struct Brush {
    std::size_t entity_index = 0; // zero-based, matching entities::Document
    std::size_t index = 0;        // zero-based within its entity
    std::string kind = "legacy";  // legacy, brushDef2, patchDef2, terrainDef
    std::string contents;
    std::string layer;
    std::vector<Plane> planes;
    std::size_t source_begin = 0;
    std::size_t source_end = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

// Parses brush blocks without changing the source. Entity and brush indexes
// are zero-based in the API and are made 1-based by the CLI.
[[nodiscard]] std::vector<Brush> parse(const std::string& source,
                                       const std::string& source_name = "<memory>");

} // namespace iw3xo::brushes
