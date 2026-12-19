#include "cop2/inspect.h"
#include "cop2/options.h"
#include "files.h"
#include "cop2/image_io.h"
#ifdef COP2_COLLISION
#include "lu/brick/collision.h"
#endif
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
#include <set>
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
using namespace lu::brick;

Json geometry(const Model& model) {
    Json lods = Json::array();
    for (const auto& lod : model.lods) {
        std::size_t vertices = 0, triangles = 0, transparent = 0;
        Vec3 lo{}, hi{};
        bool first = true;
        for (const auto& mesh : lod) {
            vertices += mesh.vertices.size();
            triangles += mesh.indices.size()/3;
            if (mesh.surface == Surface::Transparent) transparent += mesh.indices.size()/3;
            for (auto index : mesh.indices) {
                const auto& p = mesh.vertices[index].position;
                if (first) { lo = hi = p; first = false; }
                for (int i=0; i<3; ++i) {
                    lo[i] = std::min(lo[i],p[i]);
                    hi[i] = std::max(hi[i],p[i]);
                }
            }
        }
        lods.push_back({{"vertices",vertices},{"triangles",triangles},{"transparentTriangles",transparent},
                        {"min",lo},{"max",hi}});
    }
    return lods;
}

#ifdef COP2_TRACING
void image(const cop2::Options& o, const Lod& lod, cop2::Outputs& outputs,Json& result) {
    const auto start=Clock::now();
    auto ext=o.icon.extension().string();
    for(auto& c:ext) if(c>='A' && c<='Z') c+='a'-'A';
    if(ext!=".png" && ext!=".dds") throw std::invalid_argument("expected .png or .dds output");
    auto rgba=cop2::render(lod,o.settings,o.preset,o.resolution,o.samples,o.framing,
                          o.camera ? &*o.camera : nullptr);
    auto bytes=(ext==".png" ? cop2::encode_png : cop2::encode_dds)(o.resolution,o.resolution,rgba);
    outputs.stage(o.icon,bytes);
    result["image"]={{"preset",o.preset},{"resolution",o.resolution},{"samples",o.samples},
                     {"rgbaCrc32",crc32_z(0,rgba.data(),rgba.size())},{"bytes",bytes.size()},
                     {"renderMs",std::chrono::duration<double,std::milli>(Clock::now()-start).count()}};
}
#endif

void process(const cop2::Options& o,const std::vector<std::uint8_t>& input,cop2::Outputs& outputs,Json& result) {
    const auto xml = read_xml(input, o.limits);
    const auto info = cop2::inspect(xml);
    result = {{"versionMajor",info.version_major},{"bricks",info.bricks},{"parts",info.parts},
        {"designs",info.designs},{"multiBoneParts",info.multi_bone_parts},
        {"decoratedParts",info.decorated_parts},{"unmodeled",info.unmodeled},
        {"schema",1},{"command",o.command},{"inputBytes",input.size()},
        {"inputCrc32",crc32(0,input.data(),static_cast<uInt>(input.size()))}};
    if (!o.client.empty()) {
        auto model = assemble(xml, o.client, o.limits);
        model.ranges = o.ranges;
        validate(model);
        result["resourceCrc32"]=model.resources;
        std::set<int> colors,designs;
        for(auto& m:model.lods.front()) {colors.insert(m.material);designs.insert(m.design);}
        result["materialIds"]=colors;
        result["designIds"]=designs;
        result["lods"] = geometry(model);
        result["warnings"] = model.warnings;
        result["ranges"] = model.ranges;
        if (o.command == "build") {
#ifdef COP2_COLLISION
            if (!o.collision.empty()) {
                std::vector<CollisionBox> boxes;
                for(auto& b:o.collision_boxes) {
                    auto& shape=boxes.emplace_back();
                    for(int axis=0;axis<3;++axis) {
                        shape.center[axis]=b.lo[axis]*.5f+b.hi[axis]*.5f;
                        shape.half_extents[axis]=b.hi[axis]*.5f-b.lo[axis]*.5f;
                    }
                    result["collisionBoxes"].push_back({b.lo,b.hi});
                }
                const auto hkx = boxes.empty()?write_collision(model):write_boxes(boxes);
                result["collisionBytes"] = hkx.size();
                model.warnings.emplace_back(boxes.empty()?
                    "Experimental fixed LOD0 mesh without MOPP. Native collision unverified.":
                    "Experimental authored box compound. Native collision unverified.");
                outputs.stage(o.collision, hkx);
            }
#endif
            if (o.materials) {
                cop2::apply_materials(model, o.settings);
                result["variation"] = o.settings.variation;
                result["seed"] = o.settings.seed;
            }
            result["warnings"] = model.warnings;
#ifdef COP2_TRACING
            if (o.hsr) {
                auto visibility=o.visibility;
                if(o.automatic_ground) visibility.ground=cop2::ground_height(model);
                if(visibility.ground) result["groundHeight"]=*visibility.ground;
                Json masks=Json::array();
                for(auto& lod:model.lods) {
                    auto mask=cop2::classify(lod,lod,o.settings,visibility);
                    result["hsr"].push_back({{"points",mask.points},{"rays",mask.rays},{"removed",mask.removed},
                        {"setupMs",mask.setup_ms},{"traceMs",mask.trace_ms}});
                    cop2::filter(lod,mask);
                    if(!o.mask.empty()) masks.push_back(mask.hidden);
                }
                if(!o.mask.empty()) {
                    auto text=masks.dump();
                    outputs.stage(o.mask,{reinterpret_cast<const std::uint8_t*>(text.data()),text.size()});
                }
            }
            if(o.lighting) {
                for(auto& lod:model.lods) {
                    auto b=cop2::bake(lod,o.settings,o.light);
                    result["bake"].push_back({{"vertices",b.vertices},{"rays",b.rays},
                        {"receivers",b.receivers},{"setupMs",b.setup_ms},{"traceMs",b.trace_ms}});
                    if(o.optimize) cop2::optimize_layout(lod);
                }
            }
            if(o.hsr || o.lighting) {
                result["processed"]=geometry(model);
            }
            if(!o.icon.empty()) image(o,model.lods[0],outputs,result);
#endif
            const auto nif = write_nif(model);
            // LU Renderer dispatches Sxx_ prefixes only for Multishader assets.
            result["renderComponent"]={{"shader_id",100}};
            result["shapes"] = nif.shapes;
            result["nifBytes"] = nif.bytes.size();
            result["nifCrc32"] = crc32_z(0,nif.bytes.data(),nif.bytes.size());
            outputs.stage(o.output, nif.bytes);
        }
    }
}

void run(const cop2::Options& o) {
    const auto start = Clock::now();
    auto input = cop2::read_file(o.source, o.limits.max_input_bytes);
    cop2::Outputs outputs(o.source, o.replace);
    Json result;
#ifdef COP2_TRACING
    if(o.command=="render") {
        std::vector<std::string> warnings;
        auto lod=cop2::read_nif_lod(input,warnings);
        result={{"schema",1},{"command",o.command},{"warnings",warnings}};
        image(o,lod,outputs,result);
    } else
#endif
    {
        process(o,input,outputs,result);
    }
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
    for(auto& b:o.visibility.protected_spaces) result["settings"]["boxes"].push_back({b.lo,b.hi});
    if(o.camera) result["settings"]["camera"]={o.camera->forward,o.camera->up,o.camera->lens_mm};
    result["elapsedMs"] = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
    const auto report = result.dump() + "\n";
    if (!o.report.empty()) outputs.stage(o.report, {reinterpret_cast<const std::uint8_t*>(report.data()),report.size()});
    if(interrupted.test()) throw std::runtime_error("processing canceled");
    outputs.publish();
    std::cout << report;
}
}

int main(int argc, char** argv) {
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << "cop2 inspect MODEL.lxf[ml] [--client DIR]\n"
                     "cop2 build MODEL.lxf[ml] --client DIR --output MODEL.nif\n"
                     "Options: --config FILE.toml --report FILE.json --replace --materials\n"
#ifdef COP2_TRACING
                     "cop2 render MODEL.nif --output IMAGE.png [--preset BrickBuild|Car|Rocket]\n"
                     "Build also supports --icon IMAGE.png or IMAGE.dds and --preset\n"
                     "Processing: --optimize or individual --materials --hsr --bake [--super-emissive]\n"
                     "Visibility: --hsr [--mask FILE.json]\n"
#endif
#ifdef COP2_COLLISION
                     "Experimental: --collision FILE.hkx (LOD0 mesh or configured collision_boxes)\n"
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
