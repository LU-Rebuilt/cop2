#pragma once
#include "lu/brick/model.h"
#include <atomic>
#include <memory>
#include <stop_token>

namespace cop2 {
struct IconStyle {
    float shift_x{}, shift_y{}, zoom{1};
    float ambient{1}, fill{}, specular{1}, roughness{.20f};
    float exposure{1}, contrast{1}, shadows{1}, occlusion{1};
    float sun_strength{1}, sun_radius{12};
    lu::brick::Vec3 sun_direction{};
};
struct Settings {
    IconStyle icon;
    std::uint64_t seed{};
    unsigned threads{};
    std::uint64_t gpu_memory_bytes{};
    float variation{5};
    bool correct_colors{true};
    std::filesystem::path base_client;
    std::stop_token cancel;
    std::shared_ptr<std::atomic<std::uint64_t>> remaining_rays;
};
void apply_materials(lu::brick::Model& model, const Settings& settings);
}
