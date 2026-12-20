#pragma once
#include "cop2/lighting.h"
namespace cop2 {
struct Sample { float visibility{}; lu::brick::Vec3 received{}; };
using Samples=std::vector<std::vector<Sample>>;
// Each site owns a disjoint range of the vertex's original direction stream.
struct LightSite {
    lu::brick::Vec3 point;
    std::size_t vertex;
    unsigned first, count;
    lu::brick::Vec3 span{};
};
std::vector<LightSite> light_sites(const lu::brick::Mesh&,unsigned samples,const Settings&);
BakeStats compose(lu::brick::Lod&,Samples&,const Lighting&,const Settings&);
}
