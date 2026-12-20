#include "trace.h"
#include <iostream>
namespace cop2 {
void test() {
    Lod meshes(1);
    auto& m=meshes.front();
    m.vertices={{{0,0,0}},{{0,1,0}},{{0,0,1}}};
    m.indices={0,1,2};
    Settings s;
    s.threads=1;
    for (float scale:{.01f,1.f,1000.f}) {
        for(auto& v:m.vertices) v.position[0]=scale;
        Scene scene(meshes,s);
        Vec3 from{0,.25f,.25f}, dir{1,0,0};
        auto hit=scene.trace(from,dir);
        Scene lighting(meshes,s,Scene::Mode::Lighting);
        if(lighting.occluded(from,dir,2*scale) || lighting.trace(from,dir) ||
           !lighting.occluded({2*scale,.25f,.25f},{-1,0,0},2*scale))
            throw std::runtime_error("lighting face orientation");
        if (!hit || std::abs(hit.distance-scale)>scale*1e-5f || hit.normal[0]!=1 ||
            scene.trace(from,dir,scale*.5f) || scene.trace(offset(from+dir*scale,dir),dir))
            throw std::runtime_error("wrong hit or bias");
        if (length(hit.interpolate([](auto& v){return v.position;})-(from+dir*scale))>1e-6f*std::max(1.f,scale))
            throw std::runtime_error("wrong barycentric coordinates");
    }
    m.surface=Surface::Transparent;
    if (Scene(meshes,s).trace({0,.1f,.1f},{1,0,0}) ||
        !Scene(meshes,s,Scene::Mode::IncludeTransparent).trace({0,.1f,.1f},{1,0,0}))
        throw std::runtime_error("transparency policy");
    for(unsigned i=0;i<1024;++i) {
        auto d=diffuse({0,1,0},i);
        if(d[1]<0 || std::abs(length(d)-1)>1e-5f) throw std::runtime_error("invalid sample");
    }
    std::stop_source stop;
    s.cancel=stop.get_token();
    stop.request_stop();
    try { Scene canceled(meshes,s); } catch (const std::runtime_error&) { return; }
    throw std::runtime_error("ignored cancellation");
}
}
int main() try { cop2::test(); } catch(const std::exception& e) { std::cerr<<e.what(); return 1; }
