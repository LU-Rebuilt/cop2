#include "cop2/inspect.h"
#include "lego/lxfml/lxfml_reader.h"
#include <stdexcept>
#include <unordered_set>

namespace cop2 {
Inventory inspect(std::span<const std::uint8_t> xml) {
    const auto model = lu::assets::lxfml_parse(xml);
    Inventory out;
    out.version_major = model.version_major;
    out.bricks = model.bricks.size();
    out.unmodeled = model.unmodeled.size();
    std::unordered_set<int> designs;
    for (const auto& scene : model.scene.models)
        for (const auto& group : scene.groups)
            for (const auto& part : group.parts)
                for (const auto& d : part.decorations) if (d.decoration_id) {
                    ++out.decorated_parts;
                    break;
                }
    for (const auto& brick : model.bricks) {
        for (const auto& part : brick.parts) {
            ++out.parts;
            designs.insert(part.design_id);
            if (part.bones.size() > 1) ++out.multi_bone_parts;
            if (part.decoration.find_first_not_of("0, \t\n\r") != std::string::npos) ++out.decorated_parts;
        }
    }
    if (!out.parts) throw std::runtime_error("no placed parts in the model");
    out.designs = designs.size();
    return out;
}
}
