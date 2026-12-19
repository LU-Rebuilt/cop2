#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace cop2 {
struct Inventory {
    int version_major{};
    std::size_t bricks{}, parts{}, designs{}, multi_bone_parts{}, decorated_parts{}, unmodeled{};
};

Inventory inspect(std::span<const std::uint8_t> xml);
}
