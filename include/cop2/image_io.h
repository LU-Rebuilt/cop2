#pragma once

#include "lu/brick/model.h"
namespace lu::modular { struct Assembly; }

namespace cop2 {
// Reads the highest detail of a trusted, static, vertex-colored LU NIF.
lu::brick::Lod read_nif_lod(std::span<const std::uint8_t> data, std::vector<std::string>& warnings);

lu::brick::Lod module_geometry(const lu::modular::Assembly& assembly,
    const lu::brick::Limits& limits, std::vector<std::string>& warnings);

// Input is row-major top-down straight alpha RGBA8. DDS is a single DXT5 level.
std::vector<std::uint8_t> encode_png(unsigned width, unsigned height, std::span<const std::uint8_t> rgba);
std::vector<std::uint8_t> encode_dds(unsigned width, unsigned height, std::span<const std::uint8_t> rgba);
} // namespace cop2
