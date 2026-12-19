#pragma once
#include "cop2/job.h"

namespace cop2 {
struct Options : Request {
    std::string command;
    std::filesystem::path source, output, report, config, collision, mask, icon;
    bool replace{};
};
Options parse_options(int argc, char** argv);
}
