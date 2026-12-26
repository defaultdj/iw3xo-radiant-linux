#pragma once
#include "iw3xo/brushes.hpp"
#include <filesystem>
#include <map>

namespace iw3xo::surfaces {
struct Vertex {
    math::Vec3 point;
    math::Vec2 uv;
    // Mesh coordinates and brush shifts are in original material texels.
    math::Vec2 texels{};
};
using Mesh = std::map<std::string, std::vector<Vertex>>;
void append(Mesh &mesh, const brushes::Brush &brush, const std::vector<brushes::Edge> &edges);
Mesh model(const std::filesystem::path &raw, const std::string &name);
std::string color_map(const std::string &material);
} // namespace iw3xo::surfaces
