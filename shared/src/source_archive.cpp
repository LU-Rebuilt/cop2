#include "lego/brick_assembly/brick_definition.h"
#include "lu/brick/model.h"

#include "lego/lxfml/lxf_archive.h"

namespace lu::brick {
namespace {
using Bytes = std::span<const std::uint8_t>;
using Buffer = std::vector<std::uint8_t>;

} // namespace

namespace detail {
Buffer materials_xml(Bytes data, const Limits& limits) {
    return assets::read_brick_archive_entry(data,"Materials.xml",limits.max_input_bytes);
}

void check_xml(Bytes data, const Limits& limits) {
    assets::check_brick_xml(data,limits.max_input_bytes);
}
} // namespace detail

Buffer read_xml(Bytes source, const Limits& limits) {
    return assets::brick_xml(source,limits.max_input_bytes);
}
} // namespace lu::brick
