#pragma once
#include "cop2/process.h"
#include <string_view>

namespace cop2 {
struct CameraOverride {
    lu::brick::Vec3 forward{}, up{}; // Model coordinates, Y up.
    float lens_mm{};
};

CameraOverride modular_rocket_camera();

// Render the highest-detail model into top-down straight-alpha sRGB RGBA8.
// framing_scale >= 1 adds padding by moving the camera back with the same lens.
std::vector<std::uint8_t> render(const lu::brick::Lod& lod, const Settings& settings,
    std::string_view preset="brickbuild", unsigned resolution=128, unsigned samples=16,
    float framing_scale=1.03f, const CameraOverride* camera=nullptr);

// 1536 x 512 RGBA8. Both indexed meshes share the original LOD0 projection.
std::vector<std::uint8_t> render_comparison(const lu::brick::Lod& original,
    const lu::brick::Lod& processed, const Settings&, std::string_view preset,
    unsigned samples, float framing_scale, const CameraOverride* camera=nullptr,
    std::string_view bake_label={});
}
