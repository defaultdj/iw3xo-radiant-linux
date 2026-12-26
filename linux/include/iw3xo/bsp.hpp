#pragma once

#include "iw3xo/brushes.hpp"
#include "iw3xo/entities.hpp"
#include "iw3xo/math.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace iw3xo::bsp {

enum class Lump : std::uint32_t {
    materials = 0x00,
    lightbytes = 0x01,
    lightgrid_entries = 0x02,
    lightgrid_colors = 0x03,
    planes = 0x04,
    brush_sides = 0x05,
    brushes = 0x08,
    triangles = 0x09, // layered triangle soups
    draw_vertices = 0x0a,
    draw_indices = 0x0b,
    portal_vertices = 0x13,
    aabb_trees = 0x18, // layered AABB trees
    cells = 0x19,
    portals = 0x1a,
    nodes = 0x1b,
    leafs = 0x1c,
    leaf_brushes = 0x1d,
    leaf_surfaces = 0x1e,
    collision_vertices = 0x1f,
    collision_triangles = 0x20,
    collision_edge_walkable = 0x21,
    collision_borders = 0x22,
    collision_partitions = 0x23,
    collision_aabbs = 0x24,
    models = 0x25,
    entities = 0x27,
    path_connections = 0x28,
    reflection_probes = 0x29,
    vertex_layer_data = 0x2a,
    primary_lights = 0x2b,
    lightgrid_header = 0x2c,
    lightgrid_rows = 0x2d,
    unlayered_triangles = 0x2f, // simple/non-layered triangle soups
    unlayered_draw_vertices = 0x30,
    unlayered_draw_indices = 0x31,
    unlayered_aabb_trees = 0x33,
    light_regions = 0x34,
    light_region_hulls = 0x35,
    light_region_axes = 0x36,
};

struct Chunk {
    std::uint32_t type = 0;
    std::uint32_t length = 0;
    std::size_t offset = 0;
};

struct Material {
    std::string name;
    std::uint32_t surface_flags = 0;
    std::uint32_t contents_flags = 0;
};

struct Plane {
    math::Vec3 normal{};
    float distance = 0.0F;
};

// The first six sides contain signed distances on the positive X/Y/Z axes,
// ordered as negative/positive pairs. Later sides contain an index into
// Document::planes. value is the raw union member (float bits or plane index).
struct BrushSide {
    std::uint32_t value = 0;
    std::uint32_t material = 0;
};

struct Brush {
    std::size_t first_side = 0;
    std::uint16_t side_count = 0;
    std::uint16_t material = 0;
    // Reconstructed outward-facing .map-style planes, ready for brushes::bounds
    // and brushes::validate.
    std::vector<brushes::Plane> planes;
};

struct Model {
    math::Vec3 minimum{};
    math::Vec3 maximum{};
    std::array<std::uint16_t, 2> first_triangle_soup{};
    std::array<std::uint16_t, 2> triangle_soup_count{};
    std::array<std::uint32_t, 2> unknown{};
    std::uint32_t first_brush = 0;
    std::uint32_t brush_count = 0;
};

struct TriangleSoup {
    // The first 12 bytes are not fully understood by the format references.
    // Preserve them verbatim instead of assigning unsupported semantics.
    std::array<std::uint8_t, 12> opaque{};
    std::uint32_t first_vertex = 0;
    std::uint16_t vertex_count = 0;
    std::uint16_t index_count = 0; // number of uint16 indices, not triangles
    std::uint32_t first_index = 0;
};

struct Vertex {
    math::Vec3 position{};
    math::Vec3 normal{};
    std::array<std::uint8_t, 4> color{};
    math::Vec2 uv{};
    math::Vec2 lightmap_uv{};
    std::array<float, 6> unknown{};
};

struct Document {
    std::uint32_t version = 0;
    std::vector<Chunk> chunks;
    std::vector<Material> materials;
    std::vector<Plane> planes;
    std::vector<BrushSide> brush_sides;
    std::vector<Brush> brushes;
    std::vector<Model> models;

    std::vector<TriangleSoup> layered_triangle_soups;
    std::vector<Vertex> layered_vertices;
    std::vector<std::uint16_t> layered_indices;
    std::vector<TriangleSoup> simple_triangle_soups;
    std::vector<Vertex> simple_vertices;
    std::vector<std::uint16_t> simple_indices;

    std::string entity_string;
    entities::Document entity_document;
};

// Parses the CoD4/IW3 IBSP version-22 container and all currently understood
// lumps. Unknown lumps are retained in chunks but their payloads are ignored.
// Malformed directories, element sizes, references and entity strings throw.
[[nodiscard]] Document parse(const std::string& source,
                             const std::string& source_name = "<memory>");
[[nodiscard]] Document read(const std::string& path);

[[nodiscard]] const Chunk* find_chunk(const Document& document, Lump type);
[[nodiscard]] const char* lump_name(Lump type);

[[nodiscard]] std::vector<brushes::Brush> geometry_brushes(const Document& document);
[[nodiscard]] brushes::Bounds brush_bounds(const Document& document, std::size_t index);
[[nodiscard]] std::vector<brushes::Diagnostic> validate_brushes(const Document& document);

// Exports triangle soups as OBJ. Indices in the BSP are local to each soup's
// vertex range; the exporter converts them to OBJ's file-wide indices.
[[nodiscard]] std::string export_obj(const Document& document, bool simple = true);

} // namespace iw3xo::bsp
