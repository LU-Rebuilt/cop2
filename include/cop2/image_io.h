#pragma once

#include "lu/brick/model.h"
#include <optional>

namespace cop2 {
// Reads the highest detail of a trusted, static, vertex-colored LU NIF.
lu::brick::Lod read_nif_lod(std::span<const std::uint8_t> data, std::vector<std::string>& warnings);

// In topology order, with the root first. Parent is an index into earlier parts.
struct Module {
    std::vector<std::uint8_t> nif;
    std::size_t parent{};
    std::string anchor;
    std::optional<lu::brick::Vec3> fallback;
};
lu::brick::Lod assemble_modules(std::span<const Module> parts, std::array<float,4> rotation_xyzw,
    const lu::brick::Limits& limits, std::vector<std::string>& warnings);

// Input is row-major top-down straight alpha RGBA8. DDS is a single DXT5 level.
std::vector<std::uint8_t> encode_png(unsigned width, unsigned height, std::span<const std::uint8_t> rgba);
std::vector<std::uint8_t> encode_dds(unsigned width, unsigned height, std::span<const std::uint8_t> rgba);
} // namespace cop2
