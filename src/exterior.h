#pragma once
#include "cop2/visibility.h"

namespace cop2 {
// Only the self-occluding job has identical source and target face indices.
Mask classify_model(const lu::brick::Lod&,const Settings&,const Visibility&);
void protect_exterior(const lu::brick::Lod&,Mask&,const Settings&,const Visibility&);
}
