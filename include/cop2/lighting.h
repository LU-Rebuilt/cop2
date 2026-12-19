#pragma once
#include "cop2/process.h"
namespace cop2 {
struct Lighting {
    unsigned samples{64};
    float distance{5}, strength{3};
    bool smooth{true}, super_emissive{};
};
struct BakeStats {
    std::uint64_t vertices{}, rays{}, receivers{};
    double setup_ms{}, trace_ms{};
};
BakeStats bake(lu::brick::Lod&,const Settings&,const Lighting& = {});
void optimize_layout(lu::brick::Lod&);
}
