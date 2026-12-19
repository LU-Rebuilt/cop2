#pragma once
#include "cop2/process.h"
#include <optional>
namespace cop2 {
struct Box { lu::brick::Vec3 lo,hi; };
struct Visibility {
    float density{16};
    unsigned paths{16}, bounces{8};
    std::optional<float> ground;
    std::vector<Box> protected_spaces;
};
float ground_height(const lu::brick::Model& model);
struct Mask {
    std::vector<std::vector<std::uint8_t>> hidden;
    std::uint64_t points{}, rays{}, removed{};
    std::uint64_t exterior_rays{}, restored{};
    double exterior_ms{};
    double setup_ms{}, trace_ms{};
};
Mask classify(const lu::brick::Lod& targets,const lu::brick::Lod& blockers,
              const Settings&,const Visibility& = {});
void filter(lu::brick::Lod&,const Mask&);
}
