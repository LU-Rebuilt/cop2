#include "cop2/options.h"
#include "files.h"
#include <nlohmann/json.hpp>
#include <zlib.h>
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>

#include <csignal>
#include <thread>
#include <atomic>
#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#endif

namespace {
std::atomic_flag interrupted{};
void interrupt(int) { interrupted.test_and_set(); }
std::uint64_t peak_memory() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS info{};
    GetProcessMemoryInfo(GetCurrentProcess(),&info,sizeof(info));
    return info.PeakWorkingSetSize;
#else
    rusage info{};
    getrusage(RUSAGE_SELF,&info);
    return static_cast<std::uint64_t>(info.ru_maxrss)*1024;
#endif
}
using Json = nlohmann::ordered_json;
using Clock = std::chrono::steady_clock;

Json geometry(const std::vector<cop2::Geometry>& levels) {
    Json lods=Json::array();
    for(auto& g:levels)
        lods.push_back({{"vertices",g.vertices},{"triangles",g.triangles},{"transparentTriangles",g.transparent},
                        {"min",g.lo},{"max",g.hi}});
    return lods;
}

void run(cop2::Options o) {
    auto start=Clock::now();
    auto input=cop2::read_file(o.source,o.limits.max_input_bytes);
    cop2::Outputs outputs(o.source,o.replace);
    namespace fs=std::filesystem;
    auto protect=[&](const fs::path& dependency) {
        for(const auto& p:{o.output,o.icon,o.mask,o.report,o.collision,o.comparison})
            if(!p.empty() && fs::exists(p) && fs::equivalent(p,dependency))
                throw std::invalid_argument("output would overwrite a source dependency");
    };
    std::vector<std::uint8_t> table;
    if(!o.mapping.empty()) {
        protect(o.mapping);
        table=cop2::read_file(o.mapping,o.limits.max_input_bytes);
        o.mapping_xml={reinterpret_cast<const char*>(table.data()),table.size()};
    }
    if(o.ldraw) o.read_submodel=[&,root=fs::canonical(o.source).parent_path()](std::string_view name) {
        const auto path=fs::canonical(root/fs::u8path(name));
        const auto rel=path.lexically_relative(root);
        if(rel.empty() || *rel.begin()=="..") throw std::runtime_error("submodel outside source folder");
        protect(path);
        auto bytes=cop2::read_file(path,o.limits.max_input_bytes);
        return std::string(bytes.begin(),bytes.end());
    };
    std::vector<cop2::Module> modules;
    if(o.command=="render" && o.source.extension()==".json") {
        if(o.client.empty()) throw std::invalid_argument("modular rendering requires --client");
        const auto recipe=Json::parse(input);
        const auto& parts=recipe.at("modules");
        if(!parts.is_array() || (parts.size()!=3 && parts.size()!=7))
            throw std::invalid_argument("expected three rocket or seven car parts");
        o.preset=parts.size()==3?"Rocket":"Car";
        if(!recipe.at("rotation").is_array() || recipe.at("rotation").size()!=4)
            throw std::invalid_argument("expected XYZW rotation");
        o.module_rotation=recipe.at("rotation").get<std::array<float,4>>();
        const auto root=fs::canonical(o.client/"res");
        auto remaining=o.limits.max_input_bytes;
        for(const auto& part:parts) {
            auto asset=fs::u8path(part.at("asset").get<std::string>());
            if(asset.has_root_path()) throw std::invalid_argument("expected a relative module path");
            const auto path=fs::canonical(root/asset);
            const auto rel=path.lexically_relative(root);
            if(rel.empty() || *rel.begin()==".." || (path.extension()!=".nif" && path.extension()!=".NIF"))
                throw std::invalid_argument("expected a NIF inside client/res");
            protect(path);
            auto& module=modules.emplace_back();
            module.nif=cop2::read_file(path,remaining);
            remaining-=module.nif.size();
            if(modules.size()>1) {
                if(!part.at("parent").is_number_unsigned()) throw std::invalid_argument("invalid parent index");
                module.parent=part.at("parent").get<std::size_t>();
                module.anchor=part.at("anchor").get<std::string>();
                if(part.contains("fallback")) module.fallback=part.at("fallback").get<lu::brick::Vec3>();
            }
        }
        o.modules=modules;
    }
    auto job=cop2::run_job(o,input);
    auto& info=job.inventory;
    Json result=Json::object();
    if(o.command!="render")
        result={{"versionMajor",info.version_major},{"bricks",info.bricks},{"parts",info.parts},
                {"designs",info.designs},{"multiBoneParts",info.multi_bone_parts},
                {"decoratedParts",info.decorated_parts},{"unmodeled",info.unmodeled}};
    result["schema"]=1;
    result["command"]=o.command;
    result["inputBytes"]=input.size();
    result["warnings"]=job.warnings;
    result["stageMs"]=job.stage_ms;
    for(auto& d:job.dispatches)
        result["dispatches"].push_back({{"pass",d.pass},{"lod",d.lod},{"backend",d.backend},
            {"reason",d.reason},{"device",d.device},{"uploadMs",d.upload_ms},{"accelMs",d.accel_ms},
            {"dispatchMs",d.dispatch_ms},{"readbackMs",d.readback_ms}});
    if(!job.original.empty()) {
        result["resourceCrc32"]=job.resources;
        result["materialIds"]=job.materials;
        result["designIds"]=job.designs;
        result["lods"]=geometry(job.original);
        result["ranges"]=o.ranges;
    }
    if(!job.comparison.empty()) {
        const auto before=job.original.front().triangles, after=job.processed.front().triangles;
        outputs.stage(o.comparison,job.comparison);
        result["comparison"]={{"before",before},{"after",after},{"removed",before-after},
            {"reductionPercent",100.0*(before-after)/before},{"preset",o.preset},{"panelSize",512}};
    }
    if(o.materials) {
        result["variation"]=o.settings.variation;
        result["seed"]=o.settings.seed;
    }
    if(job.ground) result["groundHeight"]=*job.ground;
    Json masks=Json::array();
    for(auto& mask:job.masks) {
        result["hsr"].push_back({{"points",mask.points},{"rays",mask.rays},{"removed",mask.removed},
                                {"exteriorRays",mask.exterior_rays},{"restored",mask.restored},
                                {"exteriorMs",mask.exterior_ms},
                                {"setupMs",mask.setup_ms},{"traceMs",mask.trace_ms}});
        if(o.include_mask) masks.push_back(mask.hidden);
    }
    for(auto& b:job.bakes)
        result["bake"].push_back({{"vertices",b.vertices},{"rays",b.rays},{"receivers",b.receivers},
                                 {"setupMs",b.setup_ms},{"traceMs",b.trace_ms}});
    if(!job.processed.empty()) result["processed"]=geometry(job.processed);
    auto staging=Clock::now();
    if(o.include_mask) {
        auto text=masks.dump();
        outputs.stage(o.mask,{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()});
    }
    if(o.include_collision) {
        for(auto& b:o.collision_boxes) result["collisionBoxes"].push_back({b.lo,b.hi});
        result["collisionBytes"]=job.collision.size();
        outputs.stage(o.collision,job.collision);
    }
    if(!job.image.empty()) {
        outputs.stage(o.icon,job.image);
        result["image"]={{"preset",o.preset},{"resolution",o.resolution},{"samples",o.samples},
                         {"rgbaCrc32",job.rgba_crc},{"bytes",job.image.size()},{"renderMs",job.stage_ms.at("image")}};
    }
    if(o.command=="convert") outputs.stage(o.output,job.lxfml);
    if(!table.empty()) result["mappingCrc32"]=crc32_z(0,table.data(),table.size());
    if(o.command=="build") {
        result["renderComponent"]={{"shader_id",job.shader_id}};
        result["shapes"]=job.nif.shapes;
        result["nifBytes"]=job.nif.bytes.size();
        result["nifCrc32"]=crc32_z(0,job.nif.bytes.data(),job.nif.bytes.size());
        outputs.stage(o.output,job.nif.bytes);
    }
    result["stageMs"]["staging"]=std::chrono::duration<double,std::milli>(Clock::now()-staging).count();
    result["version"]=COP2_VERSION;
    result["peakResidentBytes"]=peak_memory();
    result["inputCrc32"]=crc32_z(0,input.data(),input.size());
    result["settings"]={{"seed",o.settings.seed},{"threads",o.settings.threads?o.settings.threads:
        std::max(1u,std::thread::hardware_concurrency())},{"correctColors",o.settings.correct_colors},
        {"baseline",!o.settings.base_client.empty()},{"materials",o.materials},{"optimize",o.optimize},
        {"hsr",o.hsr},{"density",o.visibility.density},{"paths",o.visibility.paths},
        {"bounces",o.visibility.bounces},{"bake",o.lighting},{"aoSamples",o.light.samples},
        {"aoDistance",o.light.distance},{"smooth",o.light.smooth},{"glowStrength",o.light.strength},
        {"superEmissive",o.light.super_emissive},{"framing",o.framing},
        {"maxVertices",o.limits.max_vertices},{"maxTriangles",o.limits.max_triangles},
        {"maxInputBytes",o.limits.max_input_bytes},{"maxRays",o.max_rays}};
    if(o.automatic_ground) result["settings"]["ground"]="auto";
    else if(o.visibility.ground) result["settings"]["ground"]=*o.visibility.ground;
    result["settings"]["backend"]=o.backend==cop2::Backend::Cpu?"cpu":o.backend==cop2::Backend::Gpu?"gpu":"auto";
    result["settings"]["gpuMemoryBytes"]=o.settings.gpu_memory_bytes;
    for(auto& b:o.visibility.protected_spaces) result["settings"]["boxes"].push_back({b.lo,b.hi});
    if(o.camera) result["settings"]["camera"]={o.camera->forward,o.camera->up,o.camera->lens_mm};
    result["elapsedMs"] = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
    const auto report = result.dump() + "\n";
    if (!o.report.empty()) outputs.stage(o.report, {reinterpret_cast<const std::uint8_t*>(report.data()),report.size()});
    if(interrupted.test()) throw std::runtime_error("processing canceled");
    const auto publication=Clock::now();
    outputs.publish();
    if(o.timings) std::cerr<<Json{{"publishMs",std::chrono::duration<double,std::milli>(
        Clock::now()-publication).count()}}.dump()<<'\n';
    std::cout << report;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "cop2 inspect MODEL [--client DIR]\n"
                     "cop2 convert MODEL.ldr|mpd|dat [--mapping ldraw.xml] [--output MODEL.lxfml]\n"
                     "Model inputs: LXF, LXFML, LDR, MPD, model DAT. --mapping optional for LDraw.\n"
                     "cop2 build MODEL --client DIR [--output MODEL.nif]\n"
                     "Outputs default beside MODEL. Use --output-dir DIR or individual filenames.\n"
                     "Options: --config FILE.toml --report [FILE.json] --timings --replace --materials\n"
#ifdef COP2_TRACING
                     "cop2 render MODEL.nif [--output IMAGE.png] [--preset BrickBuild|Car|Rocket]\n"
                     "cop2 render BUILD.json --client CLIENT [--output IMAGE.dds]\n"
                     "Build also supports --icon [IMAGE.dds|IMAGE.png] and --preset\n"
                     "Comparison: --optimize --comparison [SHEET.png]\n"
                     "Processing: --optimize or individual --materials --hsr --bake [--super-emissive]\n"
                     "Visibility: --hsr [--mask [FILE.json]]\n"
#endif
#ifdef COP2_COLLISION
                     "Experimental: --collision [FILE.hkx] (LOD0 mesh or configured collision_boxes)\n"
#endif
                     ;
        return 0;
    }
    try {
        auto options=cop2::parse_options(argc,argv);
        std::signal(SIGINT,interrupt);
        std::signal(SIGTERM,interrupt);
        std::stop_source stop;
        options.settings.cancel=options.limits.cancel=stop.get_token();
        std::jthread monitor([&](std::stop_token done) {
            while(!done.stop_requested() && !interrupted.test())
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if(interrupted.test()) stop.request_stop();
        });
        run(options);
        return std::cout ? 0 : 1;
    } catch (const std::invalid_argument& e) {
        std::cerr << "cop2: " << e.what() << "\nRun cop2 --help for usage.\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "cop2: " << e.what() << '\n';
        return interrupted.test()?130:1;
    }
}
