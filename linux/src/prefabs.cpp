#include "iw3xo/prefabs.hpp"
#include "iw3xo/text.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace iw3xo::prefabs {
namespace fs = std::filesystem;

Library::Library(const fs::path &map) {
    stack.push_back(fs::canonical(map));
    root = stack.front().parent_path();
    for (auto dir = root; dir != dir.root_path(); dir = dir.parent_path()) {
        if (dir.filename() == "map_source") {
            root = dir;
            break;
        }
    }
}

Instance Library::instance(const entities::Entity &entity) {
    auto vector = [&](const char *key) {
        std::istringstream stream(entities::property(entity, key));
        stream.imbue(std::locale::classic());
        math::Vec3 v{};
        for (float &n : v)
            if (!(stream >> n) || !std::isfinite(n))
                return math::Vec3{};
        return v;
    };
    math::Vec3 f, r, u;
    math::angle_vectors(vector("angles"), &f, &r, &u);
    math::Orientation pose{{f[0], f[1], f[2], -r[0], -r[1], -r[2], u[0], u[1], u[2]},
                           vector("origin")};
    auto path = entities::property(entity, "model");
    std::replace(path.begin(), path.end(), '\\', '/');
    std::istringstream input(entities::property(entity, "modelscale"));
    input.imbue(std::locale::classic());
    float scale = 1;
    if (!(input >> scale) || !std::isfinite(scale) || scale <= 0)
        scale = 1;
    return {path, pose, scale};
}

namespace {
// Resolve Windows-style references one component at a time. Prefer the exact
// Linux spelling, and never guess between two different case variants.
fs::path resolve(const fs::path &root, const fs::path &model) {
    if (model.is_absolute())
        return {};
    fs::path current = root;
    for (const auto &part : model.lexically_normal()) {
        if (part == "..")
            return {};
        std::error_code ec;
        fs::path next = current / part;
        if (!fs::exists(next, ec)) {
            next.clear();
            fs::directory_iterator entry(current, ec);
            while (!ec && entry != fs::directory_iterator{}) {
                if (text::iequals(entry->path().filename().string(), part.string())) {
                    if (!next.empty())
                        return {};
                    next = entry->path();
                }
                entry.increment(ec);
            }
            if (ec || next.empty())
                return {};
        }
        current = fs::canonical(next, ec);
        const auto relative = current.lexically_relative(root);
        if (ec || relative.empty() || *relative.begin() == "..")
            return {};
    }
    std::error_code ec;
    return fs::is_regular_file(current, ec) ? current : fs::path{};
}
} // namespace

void Library::append(const Instance &ref, int owner, Preview &out) {
    // Bound both recursive cycles and fan-out from repeated empty prefabs.
    if (stack.size() > 24 || out.instances + out.missing >= 100000 ||
        !text::iequals(fs::path(ref.path).extension().string(), ".map")) {
        ++out.missing;
        return;
    }
    auto [resolved, inserted] = paths.try_emplace(ref.path);
    if (inserted)
        resolved->second = resolve(root, ref.path);
    const auto &file = resolved->second;
    if (file.empty() || std::find(stack.begin(), stack.end(), file) != stack.end()) {
        ++out.missing;
        return;
    }
    auto it = cache.find(file.string());
    if (it == cache.end()) {
        Asset asset;
        try {
            const auto bytes = text::read_file(file.string());
            auto doc = entities::parse(bytes, file.string());
            if (!entities::looks_like_map(doc) || doc.entities.empty()) {
                ++out.missing;
                return;
            }
            for (const auto &brush : brushes::parse(bytes, file.string())) {
                auto edges = brushes::edges(brush);
                if (edges.empty())
                    ++asset.skipped;
                surfaces::append(asset.mesh, brush, edges);
                for (auto &edge : edges)
                    asset.lines.push_back({edge, -1, !brush.mesh_rows.empty()});
            }
            for (auto &entity : doc.entities)
                if (entities::property(entity, "classname") == "misc_prefab")
                    asset.children.push_back(instance(entity));
                else if (!entities::property(entity, "model").empty())
                    asset.models.push_back(instance(entity));
        } catch (const std::runtime_error &) {
            ++out.missing;
            return;
        }
        it = cache.emplace(file.string(), std::move(asset)).first;
    }
    const auto &asset = it->second;
    if (asset.lines.size() + out.lines.size() > 2000000) {
        ++out.missing;
        return;
    }
    ++out.instances;
    out.draws.push_back({ref, &asset.mesh, owner, true});
    auto compose = [&](Instance child) {
        for (float &n : child.pose.origin)
            n *= ref.scale;
        child.pose = math::concatenate(child.pose, ref.pose);
        child.scale *= ref.scale;
        return child;
    };
    for (auto &model : asset.models) {
        if (out.draws.size() >= 200000)
            break;
        out.draws.push_back({compose(model), nullptr, owner, true});
    }
    out.skipped += asset.skipped;
    for (auto line : asset.lines) {
        for (auto &point : line.edge)
            point = math::orientation_position(ref.pose, point, ref.scale);
        line.owner = owner;
        out.lines.push_back(line);
    }
    stack.push_back(file);
    for (const auto &child : asset.children)
        append(compose(child), owner, out);
    stack.pop_back();
}

Preview Library::expand(const entities::Document &doc) {
    Preview result;
    for (std::size_t i = 0; i < doc.entities.size(); ++i) {
        auto &entity = doc.entities[i];
        if (entities::property(entity, "classname") == "misc_prefab")
            append(instance(entity), static_cast<int>(i), result);
        else if (!entities::property(entity, "model").empty())
            result.draws.push_back({instance(entity), nullptr, static_cast<int>(i), false});
    }
    return result;
}

} // namespace iw3xo::prefabs
