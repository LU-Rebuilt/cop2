#pragma once
#include "cop2/job.h"

namespace cop2 {
struct Options : Request {
    std::string command;
    std::filesystem::path source, output, kfm, report, config, mask, icon, unlit, assembly, preview, comparison, mapping;
    bool replace{}, timings{};
};
Options parse_options(int argc, char** argv);
}
