#pragma once
#include "lu/brick/model.h"

namespace lu::brick {
// Pass the unoptimized model. Exports a single fixed LOD0 triangle mesh
// with no MOPP acceleration. Native client collision behavior is unverified.
std::vector<std::uint8_t> write_collision(const Model& model);

struct CollisionBox {
    Vec3 center{}, half_extents{};
};
// One fixed compound of 1–256 axis-aligned boxes in model coordinates.
// Half-extents must be positive. Native client behavior remains unverified.
std::vector<std::uint8_t> write_boxes(std::span<const CollisionBox> boxes);
}
