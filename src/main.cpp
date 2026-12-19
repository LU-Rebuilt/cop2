#include "cop2/inspect.h"
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 3 || std::string_view(argv[1]) != "inspect") {
        const bool help = argc == 2 && std::string_view(argv[1]) == "--help";
        (help ? std::cout : std::cerr) << "Usage: cop2 inspect MODEL.lxfml\n"
            "Print a JSON inventory of raw LXFML. Does not resolve client resources.\n";
        return help ? 0 : 2;
    }
    try {
        std::ifstream file(argv[2], std::ios::binary | std::ios::ate);
        if (!file) throw std::runtime_error("cannot open input");
        const auto size = static_cast<std::streamoff>(file.tellg());
        if (size <= 0) throw std::runtime_error("empty or unreadable input");
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
        if (!file.seekg(0).read(reinterpret_cast<char*>(bytes.data()), size))
            throw std::runtime_error("incomplete read");
        const auto info = cop2::inspect(bytes);
        std::cout << "{\"versionMajor\":" << info.version_major << ",\"bricks\":" << info.bricks
                  << ",\"parts\":" << info.parts << ",\"designs\":" << info.designs
                  << ",\"multiBoneParts\":" << info.multi_bone_parts
                  << ",\"decoratedParts\":" << info.decorated_parts
                  << ",\"unmodeled\":" << info.unmodeled << "}\n";
        return std::cout ? 0 : 1;
    } catch (const std::exception& error) {
        std::cerr << "cop2 inspect: " << error.what() << '\n';
        return 1;
    }
}
