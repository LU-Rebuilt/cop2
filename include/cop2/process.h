#pragma once
#include "lu/brick/model.h"
#include <atomic>
#include <memory>
#include <stop_token>

namespace cop2 {
struct Settings {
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
