#include "cop2/job.h"
#include "cop2/image_io.h"
#ifdef COP2_COLLISION
#include "lu/brick/collision.h"
#endif
#include <algorithm>
#include <chrono>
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

#ifdef COP2_COLLISION
void collision(const Request& o,const Model& model,Result& result) {
    std::vector<CollisionBox> boxes;
    for(auto& b:o.collision_boxes) {
        auto& shape=boxes.emplace_back();
        for(int axis=0;axis<3;++axis) {
            shape.center[axis]=b.lo[axis]*.5f+b.hi[axis]*.5f;
            shape.half_extents[axis]=b.hi[axis]*.5f-b.lo[axis]*.5f;
        }
    }
    result.collision=boxes.empty()?write_collision(model):write_boxes(boxes);
    result.warnings.emplace_back(boxes.empty()?
        "Experimental fixed LOD0 mesh without MOPP. Native collision unverified.":
        "Experimental authored box compound. Native collision unverified.");
}
#endif
}

Result run_job(const Request& request,std::span<const std::uint8_t> input,ResourceCache* cache) {
    Request o=request;
    if(o.optimize) o.hsr=o.lighting=o.materials=true;
    if(o.light.super_emissive) o.lighting=true;
    if(o.max_rays) o.settings.remaining_rays=std::make_shared<std::atomic<std::uint64_t>>(o.max_rays);
    const bool build=o.operation==Operation::Build;
    if(build && o.client.empty()) throw std::invalid_argument("build requires client");
    if(!build && (o.hsr||o.lighting||o.materials||o.include_collision))
        throw std::invalid_argument("processing requires build");
    if(o.include_mask&&!o.hsr) throw std::invalid_argument("mask requires HSR");
    if(o.operation==Operation::Render && o.image==Image::None) throw std::invalid_argument("render requires image");
    if(o.operation==Operation::Inspect && o.image!=Image::None) throw std::invalid_argument("inspect cannot render");
#ifndef COP2_TRACING
    if(o.hsr||o.lighting||o.image!=Image::None) throw std::invalid_argument("job requires COP2_TRACING");
#endif
#ifndef COP2_COLLISION
    if(o.include_collision) throw std::invalid_argument("collision support requires LU_BRICK_COLLISION");
#endif
    if(input.empty()||input.size()>o.limits.max_input_bytes)
        throw std::runtime_error("input empty or exceeds configured byte limit");
    Result result;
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
            auto rgba=render(lod,o.settings,o.preset,o.resolution,o.samples,o.framing,
                             o.camera?&*o.camera:nullptr);
            result.rgba_crc=crc32_z(0,rgba.data(),rgba.size());
            result.image=(o.image==Image::Png?encode_png:encode_dds)(o.resolution,o.resolution,rgba);
        });
    };
    if(o.operation==Operation::Render) {
        Lod lod;
        stage("readNif",[&]{ lod=read_nif_lod(input,result.warnings); });
        image(lod);
        return result;
    }
#endif
    std::vector<std::uint8_t> xml;
    stage("parse",[&]{ xml=read_xml(input,o.limits); result.inventory=inspect(xml); });
    if(o.client.empty()) return result;
    Model model;
    if(o.settings.cancel.stop_possible()) o.limits.cancel=o.settings.cancel;
    stage("assemble",[&] {
        model=assemble(xml,o.client,o.limits,cache);
        model.ranges=o.ranges;
        validate(model);
        result.resources=std::move(model.resources);
        for(auto& m:model.lods.front()) {
            result.materials.insert(m.material);
            result.designs.insert(m.design);
        }
        result.original=describe(model);
    });
#ifdef COP2_COLLISION
    if(o.include_collision) stage("collision",[&]{ collision(o,model,result); });
#endif
    if(o.materials) stage("materials",[&]{ apply_materials(model,o.settings); });
    result.warnings.insert(result.warnings.end(),model.warnings.begin(),model.warnings.end());
    if(!build) return result;
#ifdef COP2_TRACING
    if(o.hsr) stage("hsr",[&] {
        if(o.automatic_ground) o.visibility.ground=ground_height(model);
        result.ground=o.visibility.ground;
        for(auto& lod:model.lods) {
            auto mask=classify(lod,lod,o.settings,o.visibility);
            filter(lod,mask);
            if(!o.include_mask) mask.hidden.clear();
            result.masks.push_back(std::move(mask));
        }
    });
    if(o.lighting) stage("lighting",[&] {
        for(auto& lod:model.lods) result.bakes.push_back(bake(lod,o.settings,o.light));
    });
    if(o.optimize) stage("layout",[&]{ for(auto& lod:model.lods) optimize_layout(lod); });
    if(o.hsr||o.lighting) result.processed=describe(model);
    if(o.image!=Image::None) image(model.lods[0]);
#endif
    stage("export",[&]{ result.nif=write_nif(model); });
    result.stage_ms["readback"]=result.nif.readback_ms;
    result.stage_ms["export"]-=result.nif.readback_ms;
    return result;
}
}
