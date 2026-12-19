#pragma once
#include "lu/brick/model.h"
#include "cop2/visibility.h"
#include "cop2/lighting.h"
#include "cop2/render.h"
#include <filesystem>
#include <string>

namespace cop2 {
struct Options {
    std::string command;
    std::filesystem::path source, client, output, report, config, collision;
    lu::brick::Limits limits;
    std::array<float,4> ranges{0,50,100,10000};
    bool replace{};
    Settings settings;
    bool materials{}, hsr{}, lighting{}, optimize{};
    Lighting light;
    std::filesystem::path mask;
    Visibility visibility;
    bool automatic_ground{};
    std::vector<Box> collision_boxes;
    std::filesystem::path icon;
    std::string preset{"BrickBuild"};
    std::uint64_t max_rays{};
    unsigned resolution{128}, samples{16};
    float framing{1.03f};
    std::optional<CameraOverride> camera;
};
Options parse_options(int argc, char** argv);
}
