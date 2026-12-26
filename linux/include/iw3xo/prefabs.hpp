#pragma once

#include "iw3xo/entities.hpp"
#include "iw3xo/surfaces.hpp"

#include <filesystem>
#include <map>

namespace iw3xo::prefabs {

struct Line {
    brushes::Edge edge;
    int owner;
    bool mesh;
};

struct Instance {
    std::string path;
    math::Orientation pose;
    float scale;
};
struct Draw {
    Instance transform;
    const surfaces::Mesh *geometry; // owned by Library, null for XModel
    int owner;
    bool nested;
};
struct Preview {
    std::vector<Draw> draws;
    std::vector<Line> lines;
    std::size_t instances = 0;
    std::size_t missing = 0;
    std::size_t skipped = 0;
};

// Cache local geometry once per source map. Only the parent entity is editable.
class Library {
  public:
    explicit Library(const std::filesystem::path &map);
    Preview expand(const entities::Document &doc);

  private:
    struct Asset {
        std::vector<Line> lines;
        surfaces::Mesh mesh;
        std::vector<Instance> children, models;
        std::size_t skipped = 0;
    };
    std::filesystem::path root;
    std::map<std::string, Asset> cache;
    std::map<std::string, std::filesystem::path> paths;
    std::vector<std::filesystem::path> stack;
    static Instance instance(const entities::Entity &entity);
    void append(const Instance &ref, int owner, Preview &out);
};

} // namespace iw3xo::prefabs
