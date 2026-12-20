#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <stop_token>
#include <vector>

namespace lu::brick {
using Vec3 = std::array<float, 3>;
using Color = std::array<float, 4>;
enum class Surface { Plastic, Transparent, Metal, Glow, SuperEmissive, Glitter };
struct Vertex {
    Vec3 position{}, normal{};
    Color color{1,1,1,1}; // sRGB and opacity, or emission control on shader 19
    std::array<float,2> uv{};
    Vec3 glow{}; // linear RGB
};
struct Mesh {
    Surface surface{Surface::Plastic};
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::int32_t brick{}, part{}, design{}, subpart{}, material{};
    bool has_uv{};
};
using Lod = std::vector<Mesh>;
struct Model {
    std::array<Lod,3> lods;
    std::array<float,4> ranges{0,50,100,10000};
    std::vector<std::string> warnings;
    std::map<std::string,std::uint32_t> resources; // Logical resource key -> CRC32
};
struct Limits {
    std::size_t max_input_bytes{64u << 20};
    std::size_t max_vertices{12000000};
    std::size_t max_triangles{12000000};
    std::stop_token cancel;
};
std::vector<std::uint8_t> read_xml(std::span<const std::uint8_t> source, const Limits& limits = {});
// Reuse on one worker at a time. Directory entries and selected file contents
// are rechecked on every import. No client files are held open between calls.
class ResourceCache {
public:
    ResourceCache();
    ~ResourceCache();
    ResourceCache(ResourceCache&&) noexcept;
    ResourceCache& operator=(ResourceCache&&) noexcept;
    void clear() noexcept;
private:
    struct State;
    std::unique_ptr<State> state_;
    friend Model assemble(std::span<const std::uint8_t>, const std::filesystem::path&, const Limits&, ResourceCache*);
};
Model assemble(std::span<const std::uint8_t> xml, const std::filesystem::path& client,
               const Limits& limits = {}, ResourceCache* cache = nullptr);
struct NifResult {
    double readback_ms{};
    std::vector<std::uint8_t> bytes;
    std::array<std::size_t,3> shapes{};
};
NifResult write_nif(const Model& model);
void validate(const Model& model);
std::vector<std::uint8_t> read_brick_database(const std::filesystem::path& client, const Limits& limits = {});
std::map<int, Color> read_palette(const std::filesystem::path& client, const Limits& limits = {});
} // namespace lu::brick
