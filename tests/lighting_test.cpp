#include "cop2/lighting.h"
#include "trace.h"
#include "light_samples.h"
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
    {
        auto fan=lod.front();
        fan.vertices={{{0,0,0}},{{1,0,0}},{{0,0,1}},{{0,0,-3}},{{5,5,5}}};
        fan.indices={0,2,1,0,1,3,4,4,4};
        auto sites=light_sites(fan,64,s);
        if(sites.size()!=7 || sites[0].count!=16 || sites[3].first!=16 || sites[3].count!=48 ||
           sites[0].point!=fan.vertices[0].position ||
           length(sites[0].span-unit(Vec3{1,0,1})*.16f)>1.e-6f ||
           sites.back().point!=fan.vertices[4].position)
            throw std::runtime_error("incident areas, inset or degenerate fallback");
        for(unsigned rays:{1u,3u,65u,4096u}) {
            unsigned next[5]{};
            for(auto site:light_sites(fan,rays,s)) {
                if(!site.count || site.first!=next[site.vertex]) throw std::runtime_error("direction range");
                next[site.vertex]+=site.count;
            }
            for(auto n:next) if(n!=rays) throw std::runtime_error("budget per vertex");
        }
    }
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
