#include "iw3xo/geometry_edit.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <stdexcept>

namespace iw3xo::geometry_edit {
namespace {
using math::Vec3;
std::string decimal(float x) {
    if (!std::isfinite(x))
        throw std::invalid_argument("Invalid coordinate");
    char buf[64];
    auto [end, err] = std::to_chars(buf, buf + sizeof(buf), x, std::chars_format::fixed);
    if (err != std::errc{})
        throw std::invalid_argument("Coordinate out of range");
    return {buf, end};
}
void check_material(const std::string &name) {
    if (name.empty() || name.size() > 255 ||
        name.find_first_not_of(
            "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.~&/$#@+") !=
            std::string::npos ||
        name.find("//") != std::string::npos || name.find("..") != std::string::npos)
        throw std::invalid_argument("Enter a material name without spaces or quotes.");
}
std::string box(Vec3 lo, Vec3 hi, const std::string &name, const std::string &nl) {
    check_material(name);
    for (int k = 0; k < 3; k++)
        if (!(lo[k] < hi[k]))
            throw std::invalid_argument("Brush needs positive dimensions");
    std::string out = "{" + nl;
    for (int k = 0; k < 3; k++)
        for (int side = 0; side < 2; side++) {
            auto a = lo;
            if (side)
                a[k] = hi[k];
            auto b = a, c = a;
            b[(k + 1) % 3] = hi[(k + 1) % 3];
            c[(k + 2) % 3] = hi[(k + 2) % 3];
            if (side)
                std::swap(b, c);
            for (auto p : {a, b, c})
                out += " ( " + decimal(p[0]) + " " + decimal(p[1]) + " " + decimal(p[2]) + " )";
            out += " " + name + " 128 128 0 0 0 0 lightmap_gray 16384 16384 0 0 0 0" + nl;
        }
    return out + "}";
}
} // namespace

Result apply(const std::string &source, const entities::Document &doc,
             const std::vector<brushes::Brush> &blocks, const Change &change) {
    const std::string nl = source.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    Result r{source, -1, -1};
    auto validate = [&](const std::string &block) {
        auto edited = brushes::parse("{" + nl + block + nl + "}");
        if (edited.size() != 1 || !brushes::bounds(edited.front()).valid)
            throw std::invalid_argument("Edit would produce an invalid solid");
    };
    if (change.action == Action::Box) {
        for (size_t i = 0; i < doc.entities.size(); i++)
            if (entities::property(doc.entities[i], "classname") == "worldspawn") {
                r.owner = int(i);
                break;
            }
        if (r.owner < 0)
            throw std::invalid_argument("Map needs a worldspawn");
        const auto end = doc.entities[r.owner].source_end - 1;
        r.selection = int(std::count_if(blocks.begin(), blocks.end(),
                                        [&](auto &b) { return b.source_end <= end; }));
        auto raw = box(change.first, change.second, change.material, nl);
        validate(raw);
        r.source.insert(end, nl + raw + nl);
    } else {
        const auto &b = blocks.at(change.brush);
        if (b.kind != "legacy")
            throw std::invalid_argument("Select a planar iwmap brush");
        r.owner = int(b.entity_index);
        r.selection = change.brush;
        const size_t length = b.source_end - b.source_begin;
        if (change.action == Action::Remove) {
            r.source.erase(b.source_begin, length);
            r.selection = -1;
            return r;
        }
        if (change.action == Action::Material)
            check_material(change.material);
        Vec3 scale{1, 1, 1}, offset = change.first;
        if (change.action == Action::Resize) {
            auto bounds = brushes::bounds(b);
            if (!bounds.valid)
                throw std::invalid_argument("Invalid original brush");
            for (int k = 0; k < 3; k++) {
                if (!(change.first[k] < change.second[k]))
                    throw std::invalid_argument("Brush needs positive dimensions");
                scale[k] =
                    (change.second[k] - change.first[k]) / (bounds.maximum[k] - bounds.minimum[k]);
                offset[k] = change.first[k] - scale[k] * bounds.minimum[k];
            }
        }
        std::string raw = source.substr(b.source_begin, length);
        // Token spans are relative to the original block. Work backwards to
        // retain exact trivia, keys, texture parameters and unmodified numbers.
        for (auto it = b.planes.rbegin(); it != b.planes.rend(); ++it) {
            if (change.action == Action::Material) {
                auto span = it->material_span;
                raw.replace(span.begin, span.end - span.begin, change.material);
            } else
                for (int i = 8; i >= 0; i--) {
                    int k = i % 3;
                    if (scale[k] == 1 && offset[k] == 0)
                        continue;
                    auto span = it->coordinate_spans[i];
                    raw.replace(span.begin, span.end - span.begin,
                                decimal(it->points[i / 3][k] * scale[k] + offset[k]));
                }
        }
        validate(raw);
        if (change.action == Action::Clone) {
            r.source.insert(b.source_end, nl + raw);
            ++r.selection;
        } else
            r.source.replace(b.source_begin, length, raw);
    }
    return r;
}
} // namespace iw3xo::geometry_edit
