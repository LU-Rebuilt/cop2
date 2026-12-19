#pragma once
#include "lu/brick/model.h"

namespace lu::brick {
// Pass the unoptimized model. Exports a single fixed LOD0 triangle mesh
// with no MOPP acceleration. Native client collision behavior is unverified.
std::vector<std::uint8_t> write_collision(const Model& model);
}
