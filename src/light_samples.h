#pragma once
#include "cop2/lighting.h"
namespace cop2 {
struct Sample { float visibility{}; lu::brick::Vec3 received{}; };
using Samples=std::vector<std::vector<Sample>>;
BakeStats compose(lu::brick::Lod&,Samples&,const Lighting&,const Settings&);
}
