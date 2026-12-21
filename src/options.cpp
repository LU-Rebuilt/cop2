#include "cop2/options.h"
#include "files.h"
#include <toml.hpp>
#include <set>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace cop2 {
namespace {
void read_config(Options& o) {
    const auto bytes = read_file(o.config, o.limits.max_input_bytes);
    const auto table = toml::parse(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
    for (auto&& [key, node] : table) {
        const std::string name(key.str());
        if(name=="icon" && node.is_table()) {
            auto& style=o.settings.icon;
            for (auto&& [field, entry]:*node.as_table()) {
                auto number=entry.value<double>();
                auto bounded=[&](float low,float high) {
                    if(!number || !std::isfinite(*number) || *number<low || *number>high)
                        throw std::invalid_argument("invalid icon parameter: "+std::string(field.str()));
                    return static_cast<float>(*number);
                };
                const auto k=field.str();
                if(k=="shift_x") style.shift_x=bounded(-.5f,.5f);
                else if(k=="shift_y") style.shift_y=bounded(-.5f,.5f);
                else if(k=="zoom") style.zoom=bounded(.25f,4);
                else if(k=="ambient") style.ambient=bounded(0,5);
                else if(k=="fill") style.fill=bounded(0,5);
                else if(k=="specular") style.specular=bounded(0,10);
                else if(k=="roughness") style.roughness=bounded(.04f,1);
                else if(k=="exposure") style.exposure=bounded(.01f,10);
                else if(k=="contrast") style.contrast=bounded(.1f,2);
                else if(k=="shadows") style.shadows=bounded(0,1);
                else if(k=="occlusion") style.occlusion=bounded(0,1);
                else if(k=="sun_strength") style.sun_strength=bounded(0,10);
                else if(k=="sun_radius") style.sun_radius=bounded(0,90);
                else if(k=="sun_direction" && entry.is_array() && entry.as_array()->size()==3) {
                    double norm=0;
                    for(int i=0;i<3;++i) {
                        number=entry.as_array()->at(i).value<double>();
                        auto v=style.sun_direction[i]=bounded(-1,1);
                        norm+=v*v;
                    }
                    if(norm<.99 || norm>1.01) throw std::invalid_argument("icon sun_direction must be a unit vector");
                } else throw std::invalid_argument("unknown icon parameter: "+std::string(k));
            }
        } else if(name=="backend" && node.is_string()) {
            const auto& backend=node.as_string()->get();
            if(backend=="gpu") o.backend=Backend::Gpu;
            else if(backend=="cpu") o.backend=Backend::Cpu;
            else if(backend!="auto") throw std::invalid_argument("backend expects auto, cpu or gpu");
        } else if(name=="gpu_memory_bytes" && node.is_integer() && node.as_integer()->get()>0) {
            o.settings.gpu_memory_bytes=node.as_integer()->get();
        } else if (name=="max_rays" && node.is_integer() && node.as_integer()->get()>0) {
            o.max_rays=node.as_integer()->get();
        } else if (name=="camera" && node.is_array() && node.as_array()->size()==7) {
            auto& c=o.camera.emplace();
            for(int i=0;i<7;i++) {
                auto n=node.as_array()->at(i).value<double>();
                if(!n) throw std::invalid_argument("camera requires forward, up and lens in mm");
                (i==6?c.lens_mm:(i<3?c.forward:c.up)[i%3])=static_cast<float>(*n);
            }
        } else if(name=="framing" && node.is_number()) {
            o.framing=static_cast<float>(*node.value<double>());
        } else if (name=="resolution" || name=="samples" || name == "ao_samples" || name == "threads" || name == "paths" || name == "bounces") {
            auto value = node.value_exact<std::int64_t>();
            if (!value || *value < 0 || *value > UINT32_MAX) throw std::invalid_argument("invalid " + name);
            auto& dest = name=="resolution" ? o.resolution : name=="samples" ? o.samples : name=="ao_samples" ? o.light.samples : name=="threads" ? o.settings.threads :
                         name=="paths" ? o.visibility.paths : o.visibility.bounces;
            dest = static_cast<unsigned>(*value);
        } else if (name == "ao_distance" && node.is_number()) {
            o.light.distance = static_cast<float>(*node.value<double>());
        } else if (name == "glow_strength" && node.is_number()) {
            o.light.strength = static_cast<float>(*node.value<double>());
        } else if (name == "smooth" && node.is_boolean()) {
            o.light.smooth = node.as_boolean()->get();
        } else if (name == "density" && node.is_number()) {
            o.visibility.density = static_cast<float>(*node.value<double>());
        } else if (name == "ground" && node.is_string()) {
            const auto& value=node.as_string()->get();
            if(value!="auto" && value!="off") throw std::invalid_argument("ground expects auto, off or a height");
            o.automatic_ground=value=="auto";
        } else if (name == "ground" && node.is_number()) {
            o.visibility.ground = static_cast<float>(*node.value<double>());
        } else if (name == "visibility_boxes" && node.is_array()) {
            for(auto& row:*node.as_array()) {
                if(!row.is_array() || row.as_array()->size()!=6)
                    throw std::invalid_argument("box needs min XYZ and max XYZ");
                Box b;
                for(int i=0;i<6;++i) {
                    auto n=row.as_array()->at(i).value<double>();
                    if(!n) throw std::invalid_argument("invalid box coordinate");
                    (i<3?b.lo:b.hi)[i%3]=static_cast<float>(*n);
                }
                o.visibility.protected_spaces.push_back(b);
            }
        } else if (name == "client" && node.is_string()) {
            o.client = o.config.parent_path() / fs::u8path(node.as_string()->get());
        } else if (name == "base_client" && node.is_string()) {
            o.settings.base_client = o.config.parent_path() / fs::u8path(node.as_string()->get());
        } else if (name == "seed" && node.is_integer() && node.as_integer()->get() >= 0) {
            o.settings.seed = node.as_integer()->get();
        } else if (name == "variation" && node.is_number()) {
            o.settings.variation = static_cast<float>(*node.value<double>());
        } else if (name == "correct_colors" && node.is_boolean()) {
            o.settings.correct_colors = node.as_boolean()->get();
        } else if (name == "ranges" && node.is_array() && node.as_array()->size() == 4) {
            for (std::size_t i = 0; i < 4; ++i) {
                const auto value = node.as_array()->at(i).value<double>();
                if (!value) throw std::invalid_argument("expected numeric LOD ranges");
                o.ranges[i] = static_cast<float>(*value);
            }
        } else if (name == "max_input_bytes" || name == "max_vertices" || name == "max_triangles") {
            const auto value = node.value_exact<std::int64_t>();
            if (!value || *value <= 0) throw std::invalid_argument("invalid limit: " + name);
            auto& limit = name == "max_vertices" ? o.limits.max_vertices :
                name == "max_triangles" ? o.limits.max_triangles : o.limits.max_input_bytes;
            if (static_cast<std::uint64_t>(*value) > limit)
                throw std::invalid_argument("cannot raise safety limit: " + name);
            limit = static_cast<std::size_t>(*value);
        } else throw std::invalid_argument("unknown or invalid config value: " + name);
    }
}
}

Options parse_options(int argc, char** argv) {
    Options o;
    if (argc < 3) throw std::invalid_argument("expected a command and source file");
    o.command = argv[1];
    const bool modular=o.command=="render" && std::string_view(argv[2])=="--modules";
    if(modular) {
        if(argc<4 || !argv[3][0]) throw std::invalid_argument("missing assemblyPartLOTs");
        o.assembly_part_lots=argv[3];
    } else o.source = fs::u8path(argv[2]);
    if (o.command != "build" && o.command != "inspect" && o.command != "render" && o.command != "convert")
        throw std::invalid_argument("unknown command: " + o.command);
    auto extension=o.source.extension().string();
    for(auto& c:extension) if(c>='A' && c<='Z') c+='a'-'A';
    o.ldraw=extension==".ldr" || extension==".mpd" || extension==".dat";
    std::set<std::string> seen;
    fs::path client, directory;
    for (int i = modular?4:3; i < argc; ++i) {
        const std::string key(argv[i]);
        if (!seen.insert(key).second) throw std::invalid_argument("duplicate option: " + key);
        if (key == "--bend-pet-knees") { o.bend_pet_knees = true; continue; }
        if (key == "--embed-pet-idle") { o.embed_pet_idle = true; continue; }
        if (key == "--icon-from-nif") { o.icon_from_nif = true; continue; }
        if (key == "--replace") { o.replace = true; continue; }
        if (key == "--timings") { o.timings = true; continue; }
        if (key == "--optimize") { o.optimize=o.hsr=o.lighting=o.materials=true; continue; }
        if (key == "--bake") { o.lighting=true; continue; }
        if (key == "--super-emissive") { o.lighting=o.light.super_emissive=true; continue; }
        if (key == "--hsr") { o.hsr = true; continue; }
        if (key == "--materials") { o.materials = true; continue; }
        const bool optional=key=="--report" || key=="--icon" || key=="--mask" || key=="--comparison";
        if (optional && (i+1==argc || std::string_view(argv[i+1]).starts_with("--"))) continue;
        if (++i >= argc || std::string_view(argv[i]).starts_with("--") || !argv[i][0])
            throw std::invalid_argument("missing value for " + key);
        const auto path = fs::u8path(argv[i]);
        if (key == "--config") o.config = path;
        else if (key == "--mapping") o.mapping = path;
        else if (key == "--client") client = path;
        else if (key == "--output-dir") directory = path;
        else if (key == "--report") o.report = path;
        else if (key == "--output") o.output = path;
        else if (key == "--unlit") o.unlit = path;
        else if (key == "--assembly") o.assembly = path;
        else if (key == "--preview") o.preview = path;
        else if (key == "--icon") o.icon = path;
        else if (key == "--comparison") o.comparison = path;
        else if (key == "--kfm") o.kfm=path;
        else if (key == "--type") {
            const std::string_view value(argv[i]);
            if(value=="automatic") o.type=ModelType::Automatic;
            else if(value=="brick-build") o.type=ModelType::BrickBuild;
            else if(value=="car") o.type=ModelType::Car;
            else if(value=="rocket") o.type=ModelType::Rocket;
            else if(value=="quadruped-pet") o.type=ModelType::QuadrupedPet;
            else throw std::invalid_argument("unknown model type");
        }
        else if (key == "--preset") o.preset = argv[i];
        else if (key == "--mask") o.mask = path;
        else throw std::invalid_argument("unknown option: " + key);
    }
    if(seen.contains("--type") && seen.contains("--preset")) throw std::invalid_argument("use --type or legacy --preset");
    if(modular && !seen.contains("--type")) o.type=ModelType::Automatic;
    if(o.bend_pet_knees && (o.command!="build" || (o.type!=ModelType::Automatic && o.type!=ModelType::QuadrupedPet)))
        throw std::invalid_argument("--bend-pet-knees requires automatic or quadruped-pet build");
    if(o.embed_pet_idle && (o.command!="build" || !o.kfm.empty() || (o.type!=ModelType::Automatic && o.type!=ModelType::QuadrupedPet)))
        throw std::invalid_argument("--embed-pet-idle requires automatic or quadruped-pet build without --kfm");
    if(!o.kfm.empty() && (o.command!="build" || o.kfm.extension()!=".kfm"))
        throw std::invalid_argument("--kfm requires build and a .kfm path");
    if (!o.config.empty()) read_config(o);
    if (!client.empty()) o.client = client;
    if(modular) {
        if(o.client.empty() || o.output.empty() || seen.contains("--preset"))
            throw std::invalid_argument("render --modules needs --client and --output and selects its own preset");
        o.source=o.output;
    }
    if(directory.empty()) directory=o.source.parent_path();
    auto derive=[&](fs::path& dest,const char* suffix) {
        if(dest.empty()) {
            dest=directory/o.source.stem();
            dest+=suffix;
        }
    };
    if(!o.ldraw && !o.mapping.empty()) throw std::invalid_argument("--mapping requires LDraw input");
    if(o.command=="convert") derive(o.output,".lxfml");
    if(o.command=="build") derive(o.output,".nif");
    if(o.command=="build") o.nif_name=o.output.filename().string();
    if(o.command=="render") derive(o.output,".png");
    if(seen.contains("--report")) derive(o.report,".report.json");
    if(seen.contains("--icon")) derive(o.icon,".dds");
    if(seen.contains("--mask")) derive(o.mask,".mask.json");
    if(seen.contains("--comparison")) {
        derive(o.comparison,".comparison.png");
        auto ext=o.comparison.extension().string();
        for(auto& c:ext) if(c>='A' && c<='Z') c+='a'-'A';
        if(ext!=".png") throw std::invalid_argument("comparison requires .png");
        o.include_comparison=true;
    }
    if (!o.icon.empty() && o.command!="build") throw std::invalid_argument("--icon requires build");
    if (o.command=="render") {
        o.icon=o.output;
    }
    if (o.icon.empty() && !o.include_comparison && seen.contains("--preset")) throw std::invalid_argument("--preset needs an image");
    if (!o.mask.empty() && !o.hsr) throw std::invalid_argument("--mask requires HSR");
#ifndef COP2_TRACING
    if (!o.icon.empty() || o.hsr || o.lighting) throw std::invalid_argument("optimization requires COP2_TRACING");
#endif
    if ((o.materials || o.hsr || o.lighting) && o.command != "build") throw std::invalid_argument("processing requires build");
    if (o.command == "inspect" && !o.output.empty())
        throw std::invalid_argument("inspect uses --report, not --output");
    if (o.command == "build" && o.client.empty())
        throw std::invalid_argument("build requires --client");
    if (!o.unlit.empty()) {
        if (o.command!="build" || !o.lighting || o.unlit.extension()!=".nif")
            throw std::invalid_argument("--unlit requires a lighting bake and a .nif path");
        o.include_unlit=true;
    }
    if (!o.assembly.empty()) {
        if(!modular || o.assembly.extension()!=".nif")
            throw std::invalid_argument("--assembly requires --modules and a .nif path");
        o.include_assembly=true;
    }
    if (!o.preview.empty()) {
        if(o.icon.empty() || o.preview.extension()!=".png")
            throw std::invalid_argument("--preview requires an icon and a .png path");
        o.include_preview=true;
    }
    std::set<fs::path> planned;
    for (const auto& p : {o.report, o.output, o.kfm, o.mask, o.unlit, o.assembly, o.preview,
                          o.command=="render"?fs::path{}:o.icon, o.comparison}) {
        if(p.empty()) continue;
        auto name=fs::weakly_canonical(fs::absolute(p)).native();
        for(auto& c:name) if(c>='A' && c<='Z') c+='a'-'A';
        if(!planned.emplace(name).second) throw std::invalid_argument("duplicate output path");
        if (!o.config.empty() && fs::exists(p) && fs::equivalent(p, o.config))
            throw std::invalid_argument("output would overwrite configuration");
    }
    o.operation=o.command=="inspect"?Operation::Inspect:o.command=="render"?Operation::Render:
                o.command=="convert"?Operation::Convert:Operation::Build;
    o.include_mask=!o.mask.empty();
    if(!o.icon.empty()) {
        auto ext=o.icon.extension().string();
        for(auto& c:ext) if(c>='A' && c<='Z') c+='a'-'A';
        if(ext!=".png" && ext!=".dds") throw std::invalid_argument("expected .png or .dds output");
        o.image=ext==".png"?Image::Png:Image::Dds;
    }
    return o;
}
}
