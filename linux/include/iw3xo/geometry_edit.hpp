#pragma once
#include "iw3xo/brushes.hpp"
#include "iw3xo/entities.hpp"

namespace iw3xo::geometry_edit {
enum class Action { Box, Move, Clone, Remove, Material, Resize };
struct Change {
    Action action;
    int brush = -1;               // global index in brushes::parse
    math::Vec3 first{}, second{}; // translation or opposite corners
    std::string material;
};
struct Result {
    std::string source;
    int owner;
    int selection;
};

Result apply(const std::string &source, const entities::Document &doc,
             const std::vector<brushes::Brush> &blocks, const Change &change);
} // namespace iw3xo::geometry_edit
