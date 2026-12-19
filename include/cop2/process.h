#pragma once
#include "lu/brick/model.h"
#include <map>
#include <stop_token>

namespace cop2 {
struct Settings {
    std::uint64_t seed{};
    unsigned threads{};
    float variation{5};
    bool correct_colors{true};
    std::filesystem::path base_client;
    std::stop_token cancel;
};
void apply_materials(lu::brick::Model& model, const Settings& settings);
}
