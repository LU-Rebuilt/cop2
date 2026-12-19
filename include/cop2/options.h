#pragma once
#include "lu/brick/model.h"
#include <filesystem>
#include <string>

namespace cop2 {
struct Options {
    std::string command;
    std::filesystem::path source, client, output, report, config, collision;
    lu::brick::Limits limits;
    std::array<float,4> ranges{0,50,100,10000};
    bool replace{};
};
Options parse_options(int argc, char** argv);
}
