#pragma once
#include "cop2/render.h"

namespace cop2 {
struct Frame {
    lu::brick::Vec3 origin,forward,right,up;
};
std::vector<std::uint8_t> comparison_sheet(const lu::brick::Lod&,const lu::brick::Lod&,
    const Frame&,const Settings&,const std::vector<std::uint8_t>&,std::string_view bake_label);
}
