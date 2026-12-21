#pragma once
#include "cop2/inspect.h"
#include "cop2/visibility.h"
#include "cop2/lighting.h"
#include "cop2/render.h"
#include "cop2/image_io.h"
#include <set>
#include <functional>

namespace cop2 {
enum class Operation { Inspect, Build, Render, Convert };
enum class ModelType { Automatic, BrickBuild, Car, Rocket, QuadrupedPet };
enum class Image { None, Png, Dds };
enum class Backend { Auto, Cpu, Gpu };

struct Request {
    std::optional<ModelType> type; // Omitted: static brick build or infer from modular LOTs.
    std::string nif_name;
    std::string kfm_stem; // Defaults to the NIF stem.
    Backend backend{Backend::Auto};
    Operation operation{Operation::Build};
    std::string assembly_part_lots;
    std::filesystem::path client;
    bool ldraw{};
    std::string_view mapping_xml;
    std::function<std::string(std::string_view)> read_submodel;
    lu::brick::Limits limits;
    std::array<float,4> ranges{0,50,100,10000};
    Settings settings;
    bool materials{}, hsr{}, lighting{}, optimize{};
    Lighting light;
    Visibility visibility;
    bool bend_pet_knees{};
    bool embed_pet_idle{}, icon_from_nif{}, include_unlit{}, include_assembly{}, include_preview{}, automatic_ground{}, include_mask{}, include_comparison{};
    Image image{};
    std::string preset{"BrickBuild"};
    std::uint64_t max_rays{};
    unsigned resolution{128}, samples{16};
    float framing{1.03f};
    std::optional<CameraOverride> camera;
};

struct Geometry {
    std::size_t vertices{}, triangles{}, transparent{};
    lu::brick::Vec3 lo{}, hi{};
};

struct Dispatch {
    std::string pass, backend, reason, device;
    std::size_t lod{};
    double upload_ms{}, accel_ms{}, dispatch_ms{}, readback_ms{};
};

struct PetMeasurements {
    lu::brick::Vec3 size_studs{};
    std::array<float,4> foot_y_studs{}; // Front pair, then rear pair, in rig palette order.
    // Columns X, Y, Z and translation, in the source model's LXFML units.
    std::array<float,12> rig_to_model{};
    std::string rejection() const;
};

struct Result {
    std::optional<PetMeasurements> pet_measurements;
    std::string pet_rejection;
    std::vector<std::filesystem::path> module_assets;
    std::string image_preset,model_type;
    std::vector<uint8_t> kfm, animation_header;
    std::vector<Dispatch> dispatches;
    Inventory inventory;
    std::map<std::string,std::uint32_t> resources;
    std::set<int> materials, designs;
    std::vector<std::string> warnings;
    std::vector<Geometry> original, processed;
    std::optional<float> ground;
    std::vector<Mask> masks;
    std::vector<BakeStats> bakes;
    lu::brick::NifResult nif, unlit;
    std::vector<std::uint8_t> image, preview, comparison, lxfml;
    std::uint32_t rgba_crc{};
    int shader_id{100};
    std::map<std::string,double> stage_ms;
};

// Synchronous. The caller owns input, resources and publication. One cache per worker.
// Errors throw and never return a partial result. Use settings.cancel for the whole job.
Result run_job(const Request&,std::span<const std::uint8_t>,lu::brick::ResourceCache* cache=nullptr);
}
