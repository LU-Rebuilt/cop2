#include "lu/brick/model.h"
#include <cmath>
#include <stdexcept>

namespace lu::brick {
void validate(const Model& model) {
    float previous = -1;
    for (float distance : model.ranges) {
        if (!std::isfinite(distance) || distance < 0 || distance <= previous)
            throw std::runtime_error("LOD distances must be finite, nonnegative and strictly increasing");
        previous = distance;
    }
    for (const auto& lod : model.lods) {
        bool visible = false;
        for (const auto& mesh : lod) {
            if (mesh.indices.size() % 3) throw std::runtime_error("incomplete triangle");
            for (auto i : mesh.indices)
                if (i >= mesh.vertices.size()) throw std::runtime_error("invalid vertex index");
            for (const auto& v : mesh.vertices) {
                auto check = [](const auto& values) {
                    for (float value : values)
                        if (!std::isfinite(value)) throw std::runtime_error("nonfinite vertex attribute");
                };
                check(v.position);
                check(v.normal);
                check(v.color);
                check(v.uv);
                check(v.glow);
            }
            visible |= !mesh.indices.empty();
        }
        if (!visible) throw std::runtime_error("LOD has no triangles");
    }
}
}
