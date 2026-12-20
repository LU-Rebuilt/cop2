#include "device.h"
#include "../trace.h"
#include <iostream>

using namespace cop2;
namespace {
void require(bool ok,const char* why) { if(!ok) throw std::runtime_error(why); }
template<class F> void fails(F fn,std::string_view text) {
    try { fn(); }
    catch(const std::exception& e) {
        if(std::string_view(e.what()).find(text)!=std::string_view::npos) return;
        throw;
    }
    throw std::runtime_error("expected failure for "+std::string(text));
}
}

int main() try {
    gpu::Session session;
    std::cout<<session.name()<<'\n';
    Settings s;
    s.threads=1;
    s.seed=0xa9464cbe331259d1ULL;
    Lod targets(1),walls(1);
    auto& m=targets[0];
    m.vertices={{{-.5f,0,-.5f}},{{0,0,.5f}},{{.5f,0,-.5f}},{{2,0,0}}};
    m.indices={0,1,2,0,1,3};
    auto& w=walls[0];
    for(int i=0;i<8;++i)
        w.vertices.push_back({{i&1?1.f:-1.f,i&2?1.f:-1.f,i&4?1.f:-1.f}});
    w.indices={0,1,2,1,3,2,4,5,6,5,7,6,0,2,4,4,2,6,1,3,5,3,5,7,2,3,6,3,6,7};
    Visibility v;
    auto compare=[&](const Lod& blockers,std::uint64_t expected) {
        auto reference=classify(targets,blockers,s,v);
        auto mask=session.classify(targets,blockers,s,v);
        require(mask.hidden==reference.hidden && mask.removed==expected,"HSR mask mismatch");
        require(mask.points==reference.points && mask.rays==reference.rays,"HSR path sequence mismatch");
    };
    v.bounces=0;
    compare(walls,1);
    v.bounces=4;
    compare(walls,0);
    v.ground=-1.f;
    compare(walls,1);
    v.ground.reset();
    w.indices.insert(w.indices.end(),{0,1,4,1,4,5});
    // More paths than one dispatch, and a partial final group.
    v.paths=71;
    v.density=171;
    compare(walls,1);
    v.protected_spaces={{{-2,1.01f,-2},{2,2,2}}};
    compare(walls,1);
    v.protected_spaces={{{-1,.1f,-1},{1,.9f,1}}};
    compare(walls,0);
    v.protected_spaces.clear();
    w.surface=Surface::Transparent;
    compare(walls,0);
    m.indices={0,1,2,0,2,1,0,0,0};
    v.ground=0.f;
    compare({},1);
    m.surface=Surface::Transparent;
    compare({},0);

    // Compare actual per-vertex lighting with the same samples cast through
    // Embree. Asymmetric colors also check the primitive and barycentric order.
    Lod scene(3);
    auto& receiver=scene[0];
    receiver.vertices={{{0,0,0},{0,1,0}},{{1,0,0},{0,1,0}},{{0,0,1},{0,1,0}}};
    receiver.indices={0,2,1};
    auto& light=scene[1];
    light.vertices={{{-4,1,-4},{0,-1,0}},{{4,1,-4},{0,-1,0}},{{0,1,4},{0,-1,0}}};
    light.indices={0,1,2};
    for(int k=0;k<3;++k) light.vertices[k].glow[k]=1;
    scene[2]=light;
    scene[2].surface=Surface::Transparent;
    Lighting l;
    l.samples=512;
    auto reversed=scene;
    reversed[1].indices={0,2,1};
    auto through=session.lighting(reversed,s,l);
    for(auto& sample:through[0])
        require(sample.visibility==1 && length(sample.received)==0,"backface blocked or emitted light");
    auto samples=session.lighting(scene,s,l);
    require(samples[2].empty(),"transparent bake");
    Scene cpu(scene,s,Scene::Mode::Lighting);
    for(unsigned i=0;i<2;++i) for(unsigned j=0;j<3;++j) {
        auto& vertex=scene[i].vertices[j];
        const auto& vertices=scene[i].vertices;
        auto center=(vertices[0].position+vertices[1].position+vertices[2].position)*(1.f/3);
        auto span=unit(center-vertex.position)*.16f;
        auto key=mix64(mix64(s.seed+i)+j);
        Sample expected;
        for(unsigned k=0;k<l.samples;++k) {
            auto origin=offset(vertex.position+span*((k+.5f)/l.samples),vertex.normal);
            auto hit=cpu.trace(origin,diffuse(vertex.normal,key+k),l.distance);
            if(!hit) ++expected.visibility;
            else expected.received=expected.received+hit.interpolate([](auto& v){return v.glow;});
        }
        require(samples[i][j].visibility==expected.visibility/l.samples,"AO visibility");
        require(length(samples[i][j].received-expected.received*(l.strength/l.samples))<1.e-4f,"received glow");
    }
    require(session.timings().dispatch_ms>0 && session.timings().accel_ms>0,"timings");
    // Unequal incident areas and an odd budget exercise partial jobs and accumulation.
    receiver.vertices.push_back({{0,0,-2},{0,1,0}});
    receiver.indices.insert(receiver.indices.end(),{0,1,3});
    for(auto& mesh:scene) for(auto& vertex:mesh.vertices) vertex.color={.5f,.5f,.5f,1};
    l.samples=65;
    l.super_emissive=true;
    auto copy=scene;
    bake(copy,s,l);
    s.remaining_rays=std::make_shared<std::atomic<std::uint64_t>>(7*l.samples);
    auto split=session.lighting(scene,s,l);
    require(s.remaining_rays->load()==0,"split job ray budget");
    auto gpu_lod=scene;
    compose(gpu_lod,split,l,s);
    for(std::size_t i=0;i<receiver.vertices.size();++i)
        for(int channel=0;channel<4;++channel)
            require(std::abs(copy[0].vertices[i].color[channel]-gpu_lod[0].vertices[i].color[channel])<1.e-4f,
                    "split AO and glow CPU/GPU mismatch");
    s.remaining_rays.reset();
    s.gpu_memory_bytes=1;
    fails([&]{ session.lighting(scene,s,l); },"memory budget");
    s.gpu_memory_bytes=0;
    s.remaining_rays=std::make_shared<std::atomic<std::uint64_t>>(1);
    fails([&]{ session.lighting(scene,s,l); },"ray budget");
    m.surface=Surface::Plastic;
    v.paths=1;
    v.density=0;
    auto exact=session.classify(targets,{},s,v);
    require(exact.rays==1 && exact.removed==1 && s.remaining_rays->load()==0,
            "only actual queries consume the last available ray");
    fails([&]{ session.classify(targets,{},s,Visibility{}); },"ray budget");
    s.remaining_rays.reset();
    compare({},1); // reuse after exceptions
    std::stop_source cancel;
    s.cancel=cancel.get_token();
    cancel.request_stop();
    fails([&]{ session.lighting(scene,s,l); },"canceled");
    fails([&]{ session.classify(targets,{},s,v); },"canceled");
} catch(const gpu::Unsupported& e) {
    std::cerr<<e.what()<<'\n';
    return 77;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
