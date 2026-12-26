#include "iw3xo/bsp.hpp"

#include "iw3xo/text.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string_view>

namespace iw3xo::bsp {
namespace {

constexpr std::size_t file_header_size = 12;
constexpr std::size_t chunk_header_size = 8;
constexpr std::size_t material_size = 72;
constexpr std::size_t plane_size = 16;
constexpr std::size_t brush_side_size = 8;
constexpr std::size_t brush_size = 4;
constexpr std::size_t model_size = 48;
constexpr std::size_t triangle_soup_size = 24;
constexpr std::size_t vertex_size = 68;

[[noreturn]] void fail(const std::string& source_name, const std::string& message) {
    throw std::runtime_error(source_name + ": " + message);
}

void require(bool condition, const std::string& source_name, const std::string& message) {
    if (!condition) {
        fail(source_name, message);
    }
}

std::uint16_t read_u16(std::string_view data, std::size_t offset) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.data());
    return static_cast<std::uint16_t>(bytes[offset]) |
           static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8U);
}

std::uint32_t read_u32(std::string_view data, std::size_t offset) {
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(data.data());
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

float read_float(std::string_view data, std::size_t offset) {
    static_assert(sizeof(float) == sizeof(std::uint32_t), "32-bit float required");
    const std::uint32_t bits = read_u32(data, offset);
    float result = 0.0F;
    std::memcpy(&result, &bits, sizeof(result));
    return result;
}

math::Vec3 read_vec3(std::string_view data, std::size_t offset) {
    return math::Vec3{read_float(data, offset), read_float(data, offset + 4),
                      read_float(data, offset + 8)};
}

bool finite(math::Vec3 value) {
    return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

std::size_t element_count(std::string_view data, std::size_t element_size,
                          const std::string& source_name, const char* lump) {
    require(element_size != 0 && data.size() % element_size == 0, source_name,
            std::string(lump) + " has a partial element");
    return data.size() / element_size;
}

std::string_view lump_data(const std::string& source, const Document& document,
                           Lump type) {
    const Chunk* chunk = find_chunk(document, type);
    if (chunk == nullptr) {
        return {};
    }
    return std::string_view(source).substr(chunk->offset, chunk->length);
}

bool range_valid(std::uint64_t first, std::uint64_t count, std::size_t total) {
    return first <= total && count <= static_cast<std::uint64_t>(total) - first;
}

std::string material_name(const Document& document, std::uint32_t index) {
    if (index < document.materials.size()) {
        return document.materials[index].name;
    }
    return {};
}

brushes::Plane make_plane(math::Vec3 normal, float distance, const std::string& material) {
    const float normal_length = math::length(normal);
    if (!(normal_length > 0.0F) || !std::isfinite(normal_length) ||
        !std::isfinite(distance)) {
        throw std::invalid_argument("cannot construct a degenerate BSP plane");
    }
    const math::Vec3 n = math::normalized(normal);
    const float d = distance / normal_length;

    // Build two perpendicular directions and choose the winding expected by
    // brushes::Plane::normal(): cross(p2-p0, p1-p0) == n.
    std::size_t axis = 0;
    if (std::abs(n[1]) < std::abs(n[axis])) {
        axis = 1;
    }
    if (std::abs(n[2]) < std::abs(n[axis])) {
        axis = 2;
    }
    math::Vec3 axis_vector{axis == 0 ? 1.0F : 0.0F, axis == 1 ? 1.0F : 0.0F,
                           axis == 2 ? 1.0F : 0.0F};
    math::Vec3 u = math::normalized(math::cross(n, axis_vector));
    const math::Vec3 v = math::cross(n, u);
    const math::Vec3 p0{n[0] * d, n[1] * d, n[2] * d};

    brushes::Plane result;
    result.points[0] = p0;
    result.points[1] = math::Vec3{p0[0] + v[0], p0[1] + v[1], p0[2] + v[2]};
    result.points[2] = math::Vec3{p0[0] + u[0], p0[1] + u[1], p0[2] + u[2]};
    result.material = material;
    return result;
}

void parse_materials(const std::string& source, Document& document,
                     const std::string& source_name) {
    const std::string_view data = lump_data(source, document, Lump::materials);
    if (data.empty() && find_chunk(document, Lump::materials) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, material_size, source_name, "materials");
    document.materials.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * material_size;
        std::size_t name_length = 0;
        while (name_length < 64 && data[offset + name_length] != '\0') {
            ++name_length;
        }
        Material material;
        material.name.assign(data.data() + offset, name_length);
        material.surface_flags = read_u32(data, offset + 64);
        material.contents_flags = read_u32(data, offset + 68);
        document.materials.push_back(std::move(material));
    }
}

void parse_planes(const std::string& source, Document& document,
                  const std::string& source_name) {
    const std::string_view data = lump_data(source, document, Lump::planes);
    if (data.empty() && find_chunk(document, Lump::planes) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, plane_size, source_name, "planes");
    document.planes.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * plane_size;
        Plane plane;
        plane.normal = read_vec3(data, offset);
        plane.distance = read_float(data, offset + 12);
        require(finite(plane.normal) && std::isfinite(plane.distance) &&
                    math::length_squared(plane.normal) > 1.0e-12F,
                source_name, "planes contains a degenerate or non-finite plane");
        document.planes.push_back(plane);
    }
}

void parse_brush_sides(const std::string& source, Document& document,
                       const std::string& source_name) {
    const std::string_view data = lump_data(source, document, Lump::brush_sides);
    if (data.empty() && find_chunk(document, Lump::brush_sides) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, brush_side_size, source_name, "brush sides");
    document.brush_sides.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * brush_side_size;
        document.brush_sides.push_back(BrushSide{read_u32(data, offset),
                                                 read_u32(data, offset + 4)});
    }
}

void parse_brushes(const std::string& source, Document& document,
                   const std::string& source_name) {
    const std::string_view data = lump_data(source, document, Lump::brushes);
    const std::string_view side_data = lump_data(source, document, Lump::brush_sides);
    if (data.empty() && find_chunk(document, Lump::brushes) == nullptr) {
        require(document.brush_sides.empty(), source_name,
                "brush sides exist without a brushes lump");
        return;
    }
    const std::size_t count = element_count(data, brush_size, source_name, "brushes");
    const bool has_materials = find_chunk(document, Lump::materials) != nullptr;
    document.brushes.reserve(count);
    std::size_t first_side = 0;
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * brush_size;
        Brush brush;
        brush.first_side = first_side;
        brush.side_count = read_u16(data, offset);
        brush.material = read_u16(data, offset + 2);
        require(brush.side_count >= 6, source_name,
                "brush has fewer than six axial sides");
        require(range_valid(brush.first_side, brush.side_count, document.brush_sides.size()),
                source_name, "brush side range is out of bounds");
        require(!has_materials || brush.material < document.materials.size(), source_name,
                "brush material index is out of bounds");

        // Axial sides are negative/positive X, Y and Z pairs. Each value is
        // the signed distance on the corresponding positive axis; negate the
        // negative-side value when constructing an outward .map plane.
        std::array<float, 6> axial{};
        for (std::size_t side = 0; side < 6; ++side) {
            const BrushSide& raw = document.brush_sides[brush.first_side + side];
            const std::size_t side_offset =
                (brush.first_side + side) * brush_side_size;
            axial[side] = read_float(side_data, side_offset);
            require(std::isfinite(axial[side]), source_name,
                    "brush contains a non-finite axial distance");
            require(!has_materials || raw.material < document.materials.size(), source_name,
                    "brush side material index is out of bounds");
        }
        brush.planes.reserve(brush.side_count);
        brush.planes.push_back(make_plane(math::Vec3{-1, 0, 0}, -axial[0],
                                          material_name(document, document.brush_sides[brush.first_side].material)));
        brush.planes.push_back(make_plane(math::Vec3{1, 0, 0}, axial[1],
                                          material_name(document, document.brush_sides[brush.first_side + 1].material)));
        brush.planes.push_back(make_plane(math::Vec3{0, -1, 0}, -axial[2],
                                          material_name(document, document.brush_sides[brush.first_side + 2].material)));
        brush.planes.push_back(make_plane(math::Vec3{0, 1, 0}, axial[3],
                                          material_name(document, document.brush_sides[brush.first_side + 3].material)));
        brush.planes.push_back(make_plane(math::Vec3{0, 0, -1}, -axial[4],
                                          material_name(document, document.brush_sides[brush.first_side + 4].material)));
        brush.planes.push_back(make_plane(math::Vec3{0, 0, 1}, axial[5],
                                          material_name(document, document.brush_sides[brush.first_side + 5].material)));

        for (std::size_t side = 6; side < brush.side_count; ++side) {
            const BrushSide& raw = document.brush_sides[brush.first_side + side];
            require(raw.value < document.planes.size(), source_name,
                    "brush side plane index is out of bounds");
            require(!has_materials || raw.material < document.materials.size(), source_name,
                    "brush side material index is out of bounds");
            const Plane& plane = document.planes[raw.value];
            brush.planes.push_back(make_plane(plane.normal, plane.distance,
                                              material_name(document, raw.material)));
        }
        for (auto& plane : brush.planes) {
            plane.line = index + 1;
        }
        document.brushes.push_back(std::move(brush));
        first_side += document.brushes.back().side_count;
    }
    require(first_side == document.brush_sides.size(), source_name,
            "brush side count does not match brush records");
}

void parse_vertices(const std::string& source, Document& document, Lump type,
                    std::vector<Vertex>& vertices, const std::string& source_name) {
    const std::string_view data = lump_data(source, document, type);
    if (data.empty() && find_chunk(document, type) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, vertex_size, source_name, "vertices");
    vertices.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * vertex_size;
        Vertex vertex;
        vertex.position = read_vec3(data, offset);
        vertex.normal = read_vec3(data, offset + 12);
        require(finite(vertex.position) && finite(vertex.normal), source_name,
                "vertices contains a non-finite position or normal");
        for (std::size_t channel = 0; channel < 4; ++channel) {
            vertex.color[channel] = static_cast<std::uint8_t>(data[offset + 24 + channel]);
        }
        vertex.uv = math::Vec2{read_float(data, offset + 28), read_float(data, offset + 32)};
        vertex.lightmap_uv =
            math::Vec2{read_float(data, offset + 36), read_float(data, offset + 40)};
        for (std::size_t component = 0; component < 6; ++component) {
            vertex.unknown[component] = read_float(data, offset + 44 + component * 4);
        }
        vertices.push_back(vertex);
    }
}

void parse_indices(const std::string& source, Document& document, Lump type,
                   std::vector<std::uint16_t>& indices, const std::string& source_name) {
    const std::string_view data = lump_data(source, document, type);
    if (data.empty() && find_chunk(document, type) == nullptr) {
        return;
    }
    require(data.size() % 2 == 0, source_name, "index lump has an odd byte length");
    indices.reserve(data.size() / 2);
    for (std::size_t offset = 0; offset < data.size(); offset += 2) {
        indices.push_back(read_u16(data, offset));
    }
}

void parse_triangle_soups(const std::string& source, Document& document, Lump type,
                          std::vector<Vertex>& vertices, std::vector<std::uint16_t>& indices,
                          std::vector<TriangleSoup>& soups, const std::string& source_name) {
    const std::string_view data = lump_data(source, document, type);
    if (data.empty() && find_chunk(document, type) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, triangle_soup_size, source_name,
                                            "triangle soups");
    soups.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * triangle_soup_size;
        TriangleSoup soup;
        std::copy_n(data.data() + offset, soup.opaque.size(), soup.opaque.begin());
        soup.first_vertex = read_u32(data, offset + 12);
        soup.vertex_count = read_u16(data, offset + 16);
        soup.index_count = read_u16(data, offset + 18);
        soup.first_index = read_u32(data, offset + 20);
        require(soup.index_count % 3 == 0, source_name,
                "triangle soup index count is not a multiple of three");
        require(range_valid(soup.first_vertex, soup.vertex_count, vertices.size()),
                source_name, "triangle soup vertex range is out of bounds");
        require(range_valid(soup.first_index, soup.index_count, indices.size()),
                source_name, "triangle soup index range is out of bounds");
        for (std::size_t element = 0; element < soup.index_count; ++element) {
            const std::uint16_t local_index = indices[soup.first_index + element];
            require(local_index < soup.vertex_count, source_name,
                    "triangle soup index is outside its vertex range");
        }
        soups.push_back(soup);
    }
}

void parse_models(const std::string& source, Document& document,
                  const std::string& source_name) {
    const std::string_view data = lump_data(source, document, Lump::models);
    if (data.empty() && find_chunk(document, Lump::models) == nullptr) {
        return;
    }
    const std::size_t count = element_count(data, model_size, source_name, "models");
    document.models.reserve(count);
    for (std::size_t index = 0; index < count; ++index) {
        const std::size_t offset = index * model_size;
        Model model;
        model.minimum = read_vec3(data, offset);
        model.maximum = read_vec3(data, offset + 12);
        require(finite(model.minimum) && finite(model.maximum), source_name,
                "model contains a non-finite bound");
        require(model.minimum[0] <= model.maximum[0] &&
                    model.minimum[1] <= model.maximum[1] &&
                    model.minimum[2] <= model.maximum[2],
                source_name, "model minimum exceeds its maximum");
        for (std::size_t channel = 0; channel < 2; ++channel) {
            // Four consecutive uint16 fields store both first-soup indices
            // before both counts. Dynamic models use counts of zero.
            model.first_triangle_soup[channel] = read_u16(data, offset + 24 + channel * 2);
            model.triangle_soup_count[channel] = read_u16(data, offset + 28 + channel * 2);
            model.unknown[channel] = read_u32(data, offset + 32 + channel * 4);
            const auto& soups = channel == 0 ? document.layered_triangle_soups
                                              : document.simple_triangle_soups;
            require(range_valid(model.first_triangle_soup[channel],
                                model.triangle_soup_count[channel], soups.size()),
                    source_name, "model triangle soup range is out of bounds");
        }
        model.first_brush = read_u32(data, offset + 40);
        model.brush_count = read_u32(data, offset + 44);
        require(range_valid(model.first_brush, model.brush_count, document.brushes.size()),
                source_name, "model brush range is out of bounds");
        document.models.push_back(model);
    }
}

void parse_entities(const std::string& source, Document& document,
                    const std::string& source_name) {
    const Chunk* chunk = find_chunk(document, Lump::entities);
    if (chunk == nullptr) {
        return;
    }
    const std::string_view data = lump_data(source, document, Lump::entities);
    if (data.empty()) {
        return;
    }
    require(data.back() == '\0', source_name, "entity lump is not NUL-terminated");
    require(data.find('\0') == data.size() - 1, source_name,
            "entity lump contains an embedded NUL");
    document.entity_string.assign(data.data(), data.size() - 1);
    document.entity_document =
        entities::parse(document.entity_string, source_name + ":entities");
}

brushes::Brush as_geometry_brush(const Brush& source, std::size_t index) {
    brushes::Brush result;
    result.index = index;
    result.line = index + 1;
    result.planes = source.planes;
    return result;
}

} // namespace

Document parse(const std::string& source, const std::string& source_name) {
    require(source.size() >= file_header_size, source_name, "truncated BSP header");
    require(source.compare(0, 4, "IBSP") == 0, source_name, "invalid BSP magic");
    Document document;
    document.version = read_u32(source, 4);
    require(document.version == 22, source_name,
            "unsupported BSP version " + std::to_string(document.version) +
                " (expected 22)");
    const std::uint32_t chunk_count = read_u32(source, 8);
    require(chunk_count != 0, source_name, "BSP has no chunks");
    require(chunk_count <= (source.size() - file_header_size) / chunk_header_size,
            source_name, "truncated BSP chunk directory");
    const std::size_t directory_size = file_header_size + chunk_count * chunk_header_size;

    std::size_t offset = directory_size;
    document.chunks.reserve(chunk_count);
    for (std::size_t index = 0; index < chunk_count; ++index) {
        const std::size_t header = file_header_size + index * chunk_header_size;
        Chunk chunk;
        chunk.type = read_u32(source, header);
        chunk.length = read_u32(source, header + 4);
        require(std::none_of(document.chunks.begin(), document.chunks.end(),
                             [&](const Chunk& other) { return other.type == chunk.type; }),
                source_name, "duplicate BSP chunk type");
        chunk.offset = offset;
        const std::size_t padding = (4 - (chunk.length & 3U)) & 3U;
        require(chunk.length <= source.size() - std::min(offset, source.size()) &&
                    offset <= source.size(),
                source_name, "BSP chunk extends past end of file");
        const std::size_t chunk_end = offset + chunk.length;
        require(padding <= source.size() - chunk_end, source_name,
                "truncated BSP chunk padding");
        document.chunks.push_back(chunk);
        offset = chunk_end + padding;
    }
    require(offset == source.size(), source_name, "trailing data after BSP chunks");

    parse_materials(source, document, source_name);
    parse_planes(source, document, source_name);
    parse_brush_sides(source, document, source_name);
    parse_brushes(source, document, source_name);

    parse_vertices(source, document, Lump::draw_vertices, document.layered_vertices,
                   source_name);
    parse_indices(source, document, Lump::draw_indices, document.layered_indices,
                  source_name);
    parse_triangle_soups(source, document, Lump::triangles, document.layered_vertices,
                         document.layered_indices, document.layered_triangle_soups,
                         source_name);
    parse_vertices(source, document, Lump::unlayered_draw_vertices,
                   document.simple_vertices, source_name);
    parse_indices(source, document, Lump::unlayered_draw_indices,
                  document.simple_indices, source_name);
    parse_triangle_soups(source, document, Lump::unlayered_triangles,
                         document.simple_vertices, document.simple_indices,
                         document.simple_triangle_soups, source_name);
    parse_models(source, document, source_name);
    parse_entities(source, document, source_name);
    return document;
}

Document read(const std::string& path) {
    return parse(text::read_file(path), path);
}

const Chunk* find_chunk(const Document& document, Lump type) {
    const auto iterator = std::find_if(document.chunks.begin(), document.chunks.end(),
                                       [&](const Chunk& chunk) {
                                           return chunk.type == static_cast<std::uint32_t>(type);
                                       });
    return iterator == document.chunks.end() ? nullptr : &*iterator;
}

const char* lump_name(Lump type) {
    switch (type) {
    case Lump::materials:
        return "materials";
    case Lump::lightbytes:
        return "lightbytes";
    case Lump::lightgrid_entries:
        return "lightgrid_entries";
    case Lump::lightgrid_colors:
        return "lightgrid_colors";
    case Lump::planes:
        return "planes";
    case Lump::brush_sides:
        return "brush_sides";
    case Lump::brushes:
        return "brushes";
    case Lump::triangles:
        return "layered_triangles";
    case Lump::draw_vertices:
        return "layered_vertices";
    case Lump::draw_indices:
        return "layered_indices";
    case Lump::portal_vertices:
        return "portal_vertices";
    case Lump::aabb_trees:
        return "aabb_trees";
    case Lump::cells:
        return "cells";
    case Lump::portals:
        return "portals";
    case Lump::nodes:
        return "nodes";
    case Lump::leafs:
        return "leafs";
    case Lump::leaf_brushes:
        return "leaf_brushes";
    case Lump::leaf_surfaces:
        return "leaf_surfaces";
    case Lump::collision_vertices:
        return "collision_vertices";
    case Lump::collision_triangles:
        return "collision_triangles";
    case Lump::collision_edge_walkable:
        return "collision_edge_walkable";
    case Lump::collision_borders:
        return "collision_borders";
    case Lump::collision_partitions:
        return "collision_partitions";
    case Lump::collision_aabbs:
        return "collision_aabbs";
    case Lump::models:
        return "models";
    case Lump::entities:
        return "entities";
    case Lump::path_connections:
        return "path_connections";
    case Lump::reflection_probes:
        return "reflection_probes";
    case Lump::vertex_layer_data:
        return "vertex_layer_data";
    case Lump::primary_lights:
        return "primary_lights";
    case Lump::lightgrid_header:
        return "lightgrid_header";
    case Lump::lightgrid_rows:
        return "lightgrid_rows";
    case Lump::unlayered_triangles:
        return "simple_triangles";
    case Lump::unlayered_draw_vertices:
        return "simple_vertices";
    case Lump::unlayered_draw_indices:
        return "simple_indices";
    case Lump::unlayered_aabb_trees:
        return "unlayered_aabb_trees";
    case Lump::light_regions:
        return "light_regions";
    case Lump::light_region_hulls:
        return "light_region_hulls";
    case Lump::light_region_axes:
        return "light_region_axes";
    default:
        return "unknown";
    }
}

std::vector<brushes::Brush> geometry_brushes(const Document& document) {
    std::vector<brushes::Brush> result;
    result.reserve(document.brushes.size());
    for (std::size_t index = 0; index < document.brushes.size(); ++index) {
        result.push_back(as_geometry_brush(document.brushes[index], index));
    }
    return result;
}

brushes::Bounds brush_bounds(const Document& document, std::size_t index) {
    if (index >= document.brushes.size()) {
        throw std::out_of_range("BSP brush index is out of range");
    }
    return brushes::bounds(as_geometry_brush(document.brushes[index], index));
}

std::vector<brushes::Diagnostic> validate_brushes(const Document& document) {
    return brushes::validate(geometry_brushes(document));
}

std::string export_obj(const Document& document, bool simple) {
    const auto& soups = simple ? document.simple_triangle_soups
                               : document.layered_triangle_soups;
    const auto& vertices = simple ? document.simple_vertices : document.layered_vertices;
    const auto& indices = simple ? document.simple_indices : document.layered_indices;
    if (soups.empty()) {
        throw std::invalid_argument(simple ? "BSP has no simple triangle soups"
                                           : "BSP has no layered triangle soups");
    }

    std::ostringstream output;
    output << std::setprecision(9);
    output << "# iw3xo native BSP OBJ export\n";
    for (const auto& vertex : vertices) {
        const math::Vec3& position = vertex.position;
        output << "v " << position[0] << ' ' << position[1] << ' ' << position[2]
               << '\n';
    }
    for (std::size_t soup_index = 0; soup_index < soups.size(); ++soup_index) {
        const TriangleSoup& soup = soups[soup_index];
        output << "o soup_" << soup_index << '\n';
        for (std::size_t element = 0; element < soup.index_count; element += 3) {
            output << "f";
            for (std::size_t corner = 0; corner < 3; ++corner) {
                const std::uint16_t local = indices[soup.first_index + element + corner];
                output << ' ' << soup.first_vertex + local + 1;
            }
            output << '\n';
        }
    }
    return output.str();
}

} // namespace iw3xo::bsp
