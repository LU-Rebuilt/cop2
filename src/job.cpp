#include "cop2/job.h"
#include "cop2/image_io.h"
#include "netdevil/modular/modular.h"
#include "exterior.h"
#include "pet.h"
#include "lego/ldraw/ldraw.h"
#ifdef COP2_GPU
#include "gpu/backend.h"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <zlib.h>

namespace cop2 {
namespace {
using namespace lu::brick;
using Clock=std::chrono::steady_clock;
std::vector<Geometry> describe(const Model& model) {
    std::vector<Geometry> out;
    for(const auto& lod:model.lods) {
        auto& g=out.emplace_back();
        bool first=true;
        for(const auto& mesh:lod) {
            g.vertices+=mesh.vertices.size();
            g.triangles+=mesh.indices.size()/3;
            if(mesh.surface==Surface::Transparent) g.transparent+=mesh.indices.size()/3;
            for(auto index:mesh.indices) {
                const auto& p=mesh.vertices[index].position;
                if(first) { g.lo=g.hi=p; first=false; }
                for(int k=0;k<3;++k) {
                    g.lo[k]=std::min(g.lo[k],p[k]);
                    g.hi[k]=std::max(g.hi[k],p[k]);
                }
            }
        }
    }
    return out;
}
}

Result run_job(const Request& request,std::span<const std::uint8_t> input,ResourceCache* cache) {
    Request o=request;
    if(o.optimize) o.hsr=o.lighting=o.materials=true;
    if(o.light.super_emissive) o.lighting=true;
    if(o.max_rays) o.settings.remaining_rays=std::make_shared<std::atomic<std::uint64_t>>(o.max_rays);
    const bool build=o.operation==Operation::Build;
    if(o.operation==Operation::Convert && !o.ldraw)
        throw std::invalid_argument("convert expects an LDraw model");
    if(build && o.client.empty()) throw std::invalid_argument("build requires client");
    if(!build && (o.hsr||o.lighting||o.materials))
        throw std::invalid_argument("processing requires build");
    if(o.icon_from_nif && (!build || o.image==Image::None)) throw std::invalid_argument("icon-from-nif requires build with an icon");
    if(o.include_unlit && (!build || !o.lighting)) throw std::invalid_argument("unlit output requires lighting");
    if(o.include_mask&&!o.hsr) throw std::invalid_argument("mask requires HSR");
    if(o.include_comparison && !o.hsr) throw std::invalid_argument("comparison requires --optimize or --hsr");
    if(o.operation==Operation::Render && o.image==Image::None) throw std::invalid_argument("render requires image");
    if(o.operation==Operation::Inspect && o.image!=Image::None) throw std::invalid_argument("inspect cannot render");
#ifndef COP2_TRACING
    if(o.hsr||o.lighting||o.image!=Image::None) throw std::invalid_argument("job requires COP2_TRACING");
#endif
    if(!o.assembly_part_lots.empty() && o.operation!=Operation::Render)
        throw std::invalid_argument("modules require render");
    if((input.empty() && o.assembly_part_lots.empty())||input.size()>o.limits.max_input_bytes)
        throw std::runtime_error("input empty or exceeds configured byte limit");
    Result result;
    auto select=[&](ModelType t) {
        switch(t) {
        case ModelType::QuadrupedPet: result.model_type="quadruped-pet"; o.preset="QuadrupedPet"; break;
        case ModelType::Rocket: result.model_type="rocket"; o.preset="Rocket"; break;
        case ModelType::Car: result.model_type="car"; o.preset="Car"; break;
        default: result.model_type="brick-build"; break;
        }
        result.image_preset=o.preset;
    };
    select(o.type.value_or(ModelType::BrickBuild));
    if(o.operation!=Operation::Render && (o.type==ModelType::Car || o.type==ModelType::Rocket))
        throw std::invalid_argument("car and rocket require render with modules or a NIF");
    auto check=[&] {
        if(o.settings.cancel.stop_requested()||o.limits.cancel.stop_requested())
            throw std::runtime_error("processing canceled");
    };
    auto stage=[&](const char* name,auto fn) {
        check();
        auto start=Clock::now();
        fn();
        result.stage_ms[name]=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
        check();
    };
#ifdef COP2_TRACING
    auto image=[&](const Lod& lod) {
        stage("image",[&] {
            result.image_preset=o.preset;
            auto rgba=render(lod,o.settings,o.preset,o.resolution,o.samples,o.framing,
                             o.camera?&*o.camera:nullptr);
            if(o.include_preview) result.preview=encode_png(o.resolution,o.resolution,rgba);
            result.rgba_crc=crc32_z(0,rgba.data(),rgba.size());
            result.image=(o.image==Image::Png?encode_png:encode_dds)(o.resolution,o.resolution,rgba);
        });
    };
    if(o.operation==Operation::Render) {
        Lod lod;
        if(o.assembly_part_lots.empty()) stage("readNif",[&]{
            bool rigged=false;
            bool detect=o.type==ModelType::Automatic || o.type==ModelType::QuadrupedPet;
            lod=read_nif_lod(input,result.warnings,detect?&rigged:nullptr);
            if(rigged) select(ModelType::QuadrupedPet);
        });
        else stage("assemble",[&] {
            if(o.client.empty()) throw std::invalid_argument("modules require client");
            auto assembly=lu::modular::assemble(o.client,o.assembly_part_lots,o.limits.max_input_bytes);
            result.module_assets.push_back(assembly.database);
            for(const auto& part:assembly.parts) result.module_assets.push_back(part.asset);
            auto kind=assembly.build_type==3?ModelType::Rocket:ModelType::Car;
            if(o.type && o.type!=ModelType::Automatic && o.type!=kind)
                throw std::invalid_argument("model type conflicts with module LOTs");
            select(kind);
            lod=module_geometry(assembly,o.limits,result.warnings);
        });
        image(lod);
        if(o.include_assembly) {
            if(o.assembly_part_lots.empty()) throw std::invalid_argument("assembly requires module LOTs");
            stage("assemblyPreview",[&]{
                // The pose editor needs the exact display mesh at every viewing distance.
                Model preview;
                preview.lods.fill(lod);
                result.nif=write_nif(preview);
            });
        }
        return result;
    }
#endif
    std::vector<std::uint8_t> xml;
    if(o.ldraw) stage("translate",[&] {
        if(o.mapping_xml.size()>o.limits.max_input_bytes)
            throw std::runtime_error("mapping exceeds configured byte limit");
        std::size_t remaining=o.limits.max_input_bytes-input.size();
        auto translated=lu::assets::ldraw_convert(
            {reinterpret_cast<const char*>(input.data()),input.size()},o.mapping_xml,
            [&](std::string_view name){
                check();
                if(!o.read_submodel) throw std::runtime_error("no external submodel resolver");
                auto contents=o.read_submodel(name);
                if(contents.size()>remaining) throw std::runtime_error("submodel byte limit exceeded");
                remaining-=contents.size();
                return contents;
            },[&](std::string_view name,unsigned part) {
                result.warnings.push_back("Ignored decal on "+std::string(name)+" for part "+std::to_string(part));
            });
        if(translated.size()>o.limits.max_input_bytes) throw std::runtime_error("expanded XML exceeds byte limit");
        xml.assign(translated.begin(),translated.end());
    });
    stage("parse",[&]{
        if(!o.ldraw) xml=read_xml(input,o.limits);
        result.inventory=inspect(xml);
    });
    std::optional<Pet> pet;
    if(o.type==ModelType::Automatic || o.type==ModelType::QuadrupedPet) {
        pet=recognize_pet(xml,result.pet_rejection,o);
        if(!pet && o.type==ModelType::QuadrupedPet)
            throw std::invalid_argument(result.pet_rejection);
        if(pet && o.client.empty()) {
            select(ModelType::QuadrupedPet);
            result.warnings.emplace_back("Structural match only. Supply a client to measure pet dimensions and feet.");
        }
    }
    if(o.operation==Operation::Convert) result.lxfml=xml;
    if(o.client.empty()) return result;
    Model model;
    if(o.settings.cancel.stop_possible()) o.limits.cancel=o.settings.cancel;
    stage("assemble",[&] {
        model=assemble(xml,o.client,o.limits,cache);
        if(pet && o.type==ModelType::Automatic) {
            // Test in rig space before changing any vertices. Rejected builds keep their authored pose.
            result.pet_measurements=pet->measure(model.lods.front());
            result.pet_rejection=result.pet_measurements->rejection();
            if(!result.pet_rejection.empty()) pet.reset();
        }
        if(pet) {
            select(ModelType::QuadrupedPet);
            pet->align(model);
        }
        model.ranges=o.ranges;
        validate(model);
        result.resources=std::move(model.resources);
        for(auto& m:model.lods.front()) {
            result.materials.insert(m.material);
            result.designs.insert(m.design);
        }
        result.original=describe(model);
    });
    if(o.materials) stage("materials",[&]{ apply_materials(model,o.settings); });
    result.warnings.insert(result.warnings.end(),model.warnings.begin(),model.warnings.end());
    if(!build) return result;
    if(pet) {
        if(o.nif_name.empty()) throw std::invalid_argument("pet build requires nif_name");
        result.shader_id=1;
        auto root=std::filesystem::is_directory(o.client/"res")?o.client/"res":o.client;
        result.module_assets.push_back(root/"mesh/pets/quadruped/pq_goat.nif");
        if(o.embed_pet_idle) {
            result.module_assets.push_back(root/"animations/pets/quadrupeds/animations/pq_m_idle-01.kf");
        } else {
            result.kfm=pet_kfm(o.client,o.nif_name);
            result.animation_header=pet_header(o.client,o.kfm_stem.empty()
                ? std::filesystem::path(o.nif_name).stem().string() : o.kfm_stem);
            result.module_assets.push_back(root/"animations/pets/quadrupeds/pq_goat.kfm");
            result.module_assets.push_back(root/"animations/pets/quadrupeds/pq_cat_anim.h");
        }
        result.warnings.emplace_back("Quadruped export uses one opaque LOD with the stock goat rig");
    }
    auto export_mesh=[&]{ return pet?pet->skin(model.lods.front(),o.client,o.embed_pet_idle,o.bend_pet_knees):write_nif(model); };
#ifdef COP2_TRACING
    std::string fallback;
    Lod original;
    if(o.include_comparison) original=model.lods.front();
#ifdef COP2_GPU
    std::unique_ptr<gpu::Session> session;
    // One full batch of LOD0 triangles at the standard HSR settings.
    // Smaller assets lose more to cold device creation than they save.
    const auto& top=result.original.front();
    const auto work=o.hsr ? (top.triangles-top.transparent)*std::uint64_t(o.visibility.paths)*
                              (1ull+o.visibility.bounces)*7 : 0ull;
    const auto lighting_work=o.lighting ? top.vertices*std::uint64_t(o.light.samples) : 0ull;
    if(o.backend==Backend::Auto && work+lighting_work < 16384ull*16*9*7)
        fallback="below cold GPU crossover";
#else
    fallback="built without Vulkan support";
#endif
    auto dispatch=[&](const char* pass,std::size_t level,auto cpu,auto accelerated) {
        check();
        auto& d=result.dispatches.emplace_back();
        d.pass=pass;
        d.lod=level;
        d.backend="cpu";
        if(o.backend==Backend::Cpu) return cpu();
        if(o.backend==Backend::Auto && !fallback.empty()) {
            d.reason=fallback;
            return cpu();
        }
#ifdef COP2_GPU
        if(fallback.empty()) {
            try {
                if(!session) stage("device",[&]{session=std::make_unique<gpu::Session>();});
                d.device=session->name();
                auto value=accelerated(*session);
                auto timings=session->timings();
                d.backend="gpu";
                d.upload_ms=timings.upload_ms;
                d.accel_ms=timings.accel_ms;
                d.dispatch_ms=timings.dispatch_ms;
                d.readback_ms=timings.readback_ms;
                return value;
            } catch(const std::runtime_error& e) {
                check();
                if(o.backend==Backend::Gpu || (o.max_rays && o.settings.remaining_rays->load()==0)) throw;
                fallback=e.what();
                session.reset();
            }
        }
#endif
        if(o.backend==Backend::Gpu) throw std::runtime_error("GPU required: "+fallback);
        d.reason=fallback;
        return cpu();
    };
    if(o.hsr) stage("hsr",[&] {
        if(o.automatic_ground) o.visibility.ground=ground_height(model);
        result.ground=o.visibility.ground;
        for(auto& lod:model.lods) {
            auto classify_group=[&](const Lod& group) {
                auto mask=dispatch("hsr",result.masks.size(),
                    [&]{return classify_model(group,o.settings,o.visibility);},
                    [&](auto& device){return device.classify(group,group,o.settings,o.visibility);});
                if(result.dispatches.back().backend=="gpu") protect_exterior(group,mask,o.settings,o.visibility);
                return mask;
            };
            Mask mask;
            if(!pet) mask=classify_group(lod);
            else {
                // A moving limb must never hide faces on another limb.
                std::map<unsigned,std::vector<size_t>> groups;
                for(size_t i=0;i<lod.size();++i) groups[pet->bone.at(lod[i].part)].push_back(i);
                mask.hidden.resize(lod.size());
                for(auto& [bone,ids]:groups) {
                    Lod group;
                    for(auto i:ids) group.push_back(std::move(lod[i]));
                    auto part=classify_group(group);
                    for(size_t j=0;j<ids.size();++j) {
                        lod[ids[j]]=std::move(group[j]);
                        mask.hidden[ids[j]]=std::move(part.hidden.at(j));
                    }
                    mask.points+=part.points; mask.rays+=part.rays; mask.removed+=part.removed;
                    mask.exterior_rays+=part.exterior_rays; mask.restored+=part.restored;
                    mask.setup_ms+=part.setup_ms; mask.trace_ms+=part.trace_ms; mask.exterior_ms+=part.exterior_ms;
                }
            }
            filter(lod,mask);
            if(!o.include_mask) mask.hidden.clear();
            result.masks.push_back(std::move(mask));
        }
    });
    if(o.include_unlit) stage("unlit",[&]{ result.unlit=export_mesh(); });
    if(o.lighting) stage("lighting",[&] {
        for(auto& lod:model.lods) {
            auto b=dispatch("lighting",result.bakes.size(),
                [&]{return bake(lod,o.settings,o.light);},
                [&](auto& device){
                    auto samples=device.lighting(lod,o.settings,o.light);
                    auto stats=compose(lod,samples,o.light,o.settings);
                    stats.setup_ms=device.timings().setup_ms;
                    stats.trace_ms=device.timings().trace_ms;
                    return stats;
                });
            result.bakes.push_back(b);
        }
    });
    if(o.optimize) stage("layout",[&]{ for(auto& lod:model.lods) optimize_layout(lod); });
    if(o.hsr||o.lighting) result.processed=describe(model);
    if(o.image!=Image::None && !o.icon_from_nif) image(model.lods[0]);
    if(o.include_comparison) stage("comparison",[&] {
        // Device initialization is already included in the stage that triggered it.
        double ms=result.stage_ms.at("hsr");
        if(o.lighting) ms+=result.stage_ms.at("lighting");
        bool cpu=false,gpu_used=false;
        std::string device;
        for(const auto& d:result.dispatches) {
            if(d.backend=="gpu") { gpu_used=true; device=d.device; }
            else cpu=true;
        }
        std::string label=o.lighting?"BAKE  ":"HSR  ";
        label+=gpu_used?(cpu?"GPU + CPU":"GPU"):"CPU";
        auto elapsed=std::to_string(std::llround(ms));
        if(elapsed.size()<4) elapsed.insert(0,4-elapsed.size(),'0');
        elapsed.insert(elapsed.size()-3,".");
        label+="  "+elapsed+" S";
        if(!device.empty()) {
            for(char& c:device) if(c>='a'&&c<='z') c-=32;
            label+="  "+device;
        }
        auto pixels=render_comparison(original,model.lods.front(),o.settings,o.preset,o.samples,
                                      o.framing,o.camera?&*o.camera:nullptr,label);
        result.comparison=encode_png(1536,512,pixels);
    });
#endif
    stage("export",[&]{ result.nif=export_mesh(); });
    result.stage_ms["readback"]=result.nif.readback_ms;
    result.stage_ms["export"]-=result.nif.readback_ms;
#ifdef COP2_TRACING
    if(o.icon_from_nif) {
        // Use exactly the data available to a later standalone render, including NIF quantization.
        Lod saved;
        stage("readNif",[&]{ bool rigged=false; saved=read_nif_lod(result.nif.bytes,result.warnings,pet?&rigged:nullptr); });
        image(saved);
    }
#endif
    return result;
}
}
