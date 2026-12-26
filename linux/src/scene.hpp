#pragma once
#include "iw3xo/prefabs.hpp"
#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>

namespace iw3xo {
using math::Vec3;
using prefabs::Line;
using Selection = std::set<int>;
struct Marker {
    Vec3 point;
    int owner;
};
struct Scene {
    std::vector<Line> lines;
    std::map<int, surfaces::Mesh> world;
    std::vector<prefabs::Draw> draws;
    std::vector<Marker> markers;
    int entityCount = 0;
    // Entity IDs identify whole instances. Local brush IDs start after the entities.
    Selection selected;
    std::vector<brushes::Brush> blocks;
    Selection pick(int id, bool toggle) const {
        if (id >= entityCount + int(blocks.size()) || (toggle && id < 0))
            return selected;
        auto ids = toggle ? selected : Selection{};
        if (id >= 0 && !ids.erase(id))
            ids.insert(id);
        return ids;
    }

    static Scene load(const std::string &source, const std::string &path,
                      const entities::Document &doc) {
        if (!entities::looks_like_map(doc) || doc.entities.empty())
            throw std::runtime_error("Expected a map with entities");
        Scene scene;
        scene.geometry(brushes::parse(source, path), doc.entities.size());
        if (!path.empty())
            scene.library = std::make_unique<prefabs::Library>(path);
        scene.expand(doc);
        scene.updateMarkers(doc);
        return scene;
    }
    int brush() const {
        if (selected.size() != 1 || *selected.begin() < entityCount)
            return -1;
        return *selected.begin() - entityCount;
    }
    bool editableBrushes() const {
        return !selected.empty() && std::all_of(selected.begin(), selected.end(), [&](int id) {
            const int i = id - entityCount;
            return i >= 0 && i < int(blocks.size()) && blocks[i].kind == "legacy";
        });
    }
    bool highlighted(int id) const {
        if (id <= 0)
            return false;
        if (selected.contains(id))
            return true;
        if (id < entityCount)
            return false;
        const int owner = blocks.at(id - entityCount).entity_index;
        return owner > 0 && selected.contains(owner);
    }
    void geometry(std::vector<brushes::Brush> parsed, int count) {
        entityCount = count;
        blocks = std::move(parsed);
        lines.clear();
        world.clear();
        skipped = 0;
        for (int i = 0; i < int(blocks.size()); i++) {
            auto &block = blocks[i];
            auto edges = brushes::edges(block);
            surfaces::append(world[count + i], block, edges);
            if (edges.empty())
                ++skipped;
            for (auto &edge : edges)
                lines.push_back({edge, count + i, !block.mesh_rows.empty()});
        }
        baseLines = lines.size();
    }
    bool showMarkers = true;
    bool showPrefabs = true;
    std::unique_ptr<prefabs::Library> library;
    std::size_t baseLines = 0, skipped = 0, prefabSkipped = 0, instances = 0, missing = 0;

    std::span<const Line> visible() const {
        return {lines.data(), showPrefabs ? lines.size() : baseLines};
    }
    void expand(const entities::Document &doc) {
        if (!library)
            return;
        auto preview = library->expand(doc);
        draws = std::move(preview.draws);
        lines.resize(baseLines);
        lines.insert(lines.end(), preview.lines.begin(), preview.lines.end());
        instances = preview.instances;
        missing = preview.missing;
        prefabSkipped = preview.skipped;
    }

    void updateMarkers(const entities::Document &doc) {
        markers.clear();
        int index = 0;
        for (const auto &entity : doc.entities) {
            const auto origin = entities::property(entity, "origin");
            Vec3 v{};
            if (!origin.empty() && (std::istringstream(origin) >> v[0] >> v[1] >> v[2]) &&
                std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]))
                markers.push_back({v, index});
            ++index;
        }
    }
};

} // namespace iw3xo
