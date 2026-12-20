#include "cop2/lighting.h"
#include "trace.h"
#include <iostream>
using namespace cop2;
int main() try {
    Lod lod(3);
    for(auto& m:lod) {
        m.vertices={{{-1,0,-1}},{{0,0,1}},{{1,0,-1}}};
        for(auto& v:m.vertices) { v.normal={0,1,0}; v.color={.5f,.5f,.5f,1}; }
        m.indices={0,1,2};
    }
    lod[1].surface=Surface::Glow;
    lod[2].surface=Surface::Transparent;
    for(auto& v:lod[1].vertices) {
        v.position=v.position*100;
        v.position[1]=1;
        v.normal={0,-1,0};
        v.glow={1,0,0};
    }
    for(auto& v:lod[2].vertices) {
        v.position[1]=.5f;
        v.color[3]=.3f;
    }
    Settings s;
    s.threads=1;
    Lighting l;
    auto backwards=lod;
    if(bake(backwards,s,l).receivers!=0)
        throw std::runtime_error("backface emitted light");
    lod[1].indices={0,2,1};
    auto ordinary=lod;
    auto stats=bake(ordinary,s,l);
    if(stats.receivers!=3 || ordinary[0].surface!=Surface::Plastic ||
       ordinary[1].surface!=Surface::Glow || ordinary[0].vertices[0].color[3]!=1)
        throw std::runtime_error("ordinary glow");
    l.super_emissive=true;
    auto super=lod;
    bake(super,s,l);
    if(super[0].surface!=Surface::SuperEmissive || super[1].surface!=Surface::SuperEmissive ||
       super[1].vertices[0].color[3]!=1 || super[2].vertices[0].color[3]!=.3f)
        throw std::runtime_error("super glow opacity or emitter");
    for(auto& v:super[0].vertices)
        if(v.color[0]<=v.color[1] || v.color[3]<=0 || v.color[3]>=1 || peak(v.glow)>0)
            throw std::runtime_error("reflected light");
    optimize_layout(super);
    lu::brick::Model model;
    for(auto& level:model.lods) level=super;
    lu::brick::write_nif(model);
    auto wall=lod[1];
    wall.surface=Surface::Plastic;
    for(auto& v:wall.vertices) {v.glow={}; v.position[1]=.5f;}
    lod.push_back(wall);
    bake(lod,s,l);
    if(lod[0].surface!=Surface::Plastic || lod[0].vertices.front().color[0]>=.5f)
        throw std::runtime_error("blocked receiver");
} catch(const std::exception& e) { std::cerr<<e.what();return 1; }
