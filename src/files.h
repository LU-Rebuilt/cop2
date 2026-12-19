#pragma once
#include <filesystem>
#include <cstdint>
#include <span>
#include <vector>

namespace cop2 {
namespace fs = std::filesystem;
std::vector<std::uint8_t> read_file(const fs::path& path, std::size_t limit);
class Outputs {
    struct Entry {
        fs::path path, staging;
        bool backed_up{}, published{};
    };
    fs::path input;
    bool replace;
    std::vector<Entry> entries;
public:
    Outputs(fs::path input_path, bool overwrite);
    Outputs(const Outputs&) = delete;
    Outputs& operator=(const Outputs&) = delete;
    ~Outputs();
    void stage(const fs::path& path, std::span<const std::uint8_t> bytes);
    void publish();
};
}
