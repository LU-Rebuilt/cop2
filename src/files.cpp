#include "files.h"
#include <fstream>
#include <random>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#endif

namespace cop2 {
std::vector<std::uint8_t> read_file(const fs::path& path, std::size_t limit) {
    if (!fs::is_regular_file(path)) throw std::runtime_error("expected a regular input file");
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    const auto n = static_cast<std::streamoff>(stream.tellg());
    if (n <= 0 || static_cast<std::uintmax_t>(n) > limit)
        throw std::runtime_error("input empty, unreadable or exceeds configured byte limit");
    std::vector<std::uint8_t> data(static_cast<std::size_t>(n));
    if (!stream.seekg(0).read(reinterpret_cast<char*>(data.data()), n))
        throw std::runtime_error("input read failed");
    return data;
}

Outputs::Outputs(fs::path input_path, bool overwrite)
    : input(fs::canonical(input_path)), replace(overwrite) {}

void Outputs::stage(const fs::path& name, std::span<const std::uint8_t> bytes) {
    const auto path = fs::canonical(fs::absolute(name).parent_path()) / name.filename();
    if (name.filename().empty() || fs::is_symlink(path) ||
        (fs::exists(path) && (!fs::is_regular_file(path) || fs::equivalent(path, input))))
        throw std::runtime_error("unsafe output path: " + path.string());
    if (fs::exists(path) && !replace)
        throw std::runtime_error("output exists, use --replace to overwrite: " + path.string());
    for (const auto& e : entries)
        if (
#ifdef _WIN32
            CompareStringOrdinal(e.path.c_str(),-1,path.c_str(),-1,TRUE)==CSTR_EQUAL ||
#endif
            e.path == path || (fs::exists(path) && fs::exists(e.path) && fs::equivalent(e.path, path)))
            throw std::runtime_error("duplicate output path");
    auto dir = path.parent_path() / (".cop2-" + std::to_string(std::random_device{}()));
    if (!fs::create_directory(dir)) throw std::runtime_error("cannot allocate staging directory");
    entries.push_back({path, dir});
    std::ofstream f;
    f.exceptions(std::ios::failbit | std::ios::badbit);
    f.open(dir / "new", std::ios::binary);
    f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    f.close();
}

void Outputs::publish() {
    try {
        for (auto& e : entries) {
            if (fs::exists(e.path)) {
                if (!replace || fs::is_symlink(e.path) || !fs::is_regular_file(e.path) ||
                    fs::equivalent(e.path, input))
                    throw std::runtime_error("destination changed during export");
                fs::rename(e.path, e.staging / "old");
                e.backed_up = true;
            }
            // Publish without clobbering a competing job.
#ifdef _WIN32
            if (!MoveFileW((e.staging / "new").c_str(), e.path.c_str()))
                throw std::system_error(static_cast<int>(GetLastError()), std::system_category(), "publish");
#else
            fs::create_hard_link(e.staging / "new", e.path);
#endif
            e.published = true;
        }
    } catch (...) {
        for (auto it = entries.rbegin(); it != entries.rend(); ++it) {
            std::error_code ec;
            if (it->published
#ifndef _WIN32
                && fs::equivalent(it->path, it->staging / "new", ec)
#endif
            )
                fs::remove(it->path, ec);
            if (it->backed_up && !fs::exists(it->path, ec) && !ec)
                fs::rename(it->staging / "old", it->path, ec);
        }
        throw;
    }
    for (auto& e : entries) {
        std::error_code ec;
        if (e.backed_up) fs::remove(e.staging / "old", ec);
    }
}

Outputs::~Outputs() {
    for (auto& e : entries) {
        std::error_code ec;
        fs::remove(e.staging / "new", ec);
        // A failed rollback leaves the backup intact for manual recovery.
        fs::remove(e.staging, ec);
    }
}
}
