#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace iw3xo::entities {

struct Property {
    std::string key;
    std::string value;
    std::size_t key_begin = 0;
    std::size_t key_end = 0;
    std::size_t value_begin = 0;
    std::size_t value_end = 0;
};

struct Entity {
    std::vector<Property> properties;
    std::size_t brush_count = 0;
    std::size_t source_begin = 0;
    std::size_t source_end = 0;
    std::size_t insertion_offset = 0;
};

// A layer declaration in an iwmap header, for example:
// "000_Global" flags active
struct Layer {
    std::string name;
    std::string flags; // value after the flags keyword; empty when omitted
    std::size_t source_begin = 0;
    std::size_t source_end = 0;
    std::size_t line = 1;
    std::size_t column = 1;
};

struct Document {
    int version = 0;
    bool has_map_header = false;
    std::vector<Layer> layers;
    std::vector<Entity> entities;
};

struct ScriptModel {
    std::size_t entity_index = 0;
    std::string classname;
    std::string model;
    float origin[3] = {0.0F, 0.0F, 0.0F};
    float angles[3] = {0.0F, 0.0F, 0.0F};
    bool dynamic = false;
    bool prefab = false; // misc_prefab; returned only when include_prefabs is true
};

[[nodiscard]] Document parse(const std::string& source,
                             const std::string& source_name = "<memory>");

[[nodiscard]] const Property* find_property(const Entity& entity,
                                            const std::string& key);
[[nodiscard]] std::string property(const Entity& entity, const std::string& key);

[[nodiscard]] std::string extract(const std::string& source, const Document& document);
[[nodiscard]] std::string set_property(const std::string& source, const Document& document,
                                       std::size_t entity_index, const std::string& key,
                                       const std::string& value);

[[nodiscard]] std::vector<ScriptModel> script_models(const Document& document,
                                                     bool include_dynamic = false,
                                                     bool include_prefabs = false);

// True when the document really is an iwmap file: it declares an 'iwmap' header
// or contains at least one entity with a classname/def property. Brace-based text
// such as RadiantFilters.txt or cod4_layered_material_library.txt otherwise parses
// as a "map" with a plausible-looking entity count.
[[nodiscard]] bool looks_like_map(const Document& document);

} // namespace iw3xo::entities
