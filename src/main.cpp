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

namespace {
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
        result["lods"] = geometry(model);
        result["warnings"] = model.warnings;
        result["ranges"] = model.ranges;
        if (o.command == "build") {
#ifdef COP2_COLLISION
            if (!o.collision.empty()) {
                const auto hkx = write_collision(model);
                result["collisionBytes"] = hkx.size();
                model.warnings.emplace_back("Experimental fixed LOD0 mesh without MOPP. Native collision unverified.");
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
                Json masks=Json::array();
                for(auto& lod:model.lods) {
                    auto mask=cop2::classify(lod,lod,o.settings,o.visibility);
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
#endif
#ifdef COP2_TRACING
            if(!o.icon.empty()) image(o,model.lods[0],outputs,result);
#endif
            const auto nif = write_nif(model);
            result["shapes"] = nif.shapes;
            result["nifBytes"] = nif.bytes.size();
            result["nifCrc32"] = crc32_z(0,nif.bytes.data(),nif.bytes.size());
            outputs.stage(o.output, nif.bytes);
        }
    }
    }
    result["elapsedMs"] = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now()-start).count();
    const auto report = result.dump() + "\n";
    if (!o.report.empty()) outputs.stage(o.report, {reinterpret_cast<const std::uint8_t*>(report.data()),report.size()});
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
                     "Experimental: --collision FILE.hkx (fixed LOD0 mesh without MOPP)\n"
#endif
                     ;
        return 0;
    }
    try {
        run(cop2::parse_options(argc,argv));
        return std::cout ? 0 : 1;
    } catch (const std::invalid_argument& e) {
        std::cerr << "cop2: " << e.what() << "\nRun cop2 --help for usage.\n";
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "cop2: " << e.what() << '\n';
        return 1;
    }
}
