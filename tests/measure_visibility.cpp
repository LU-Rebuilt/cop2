// Private-fixture diagnostic. Count frontmost opaque hits marked hidden by each mask.
#include "trace.h"
#include "cop2/visibility.h"
#include <fstream>
#include <iostream>
#include <syncstream>
#include <nlohmann/json.hpp>
using namespace cop2;
using namespace lu::brick;

static std::vector<Mask> load(const char* path) {
    std::ifstream in(path);
    auto data=nlohmann::json::parse(in);
    std::vector<Mask> masks;
    for(auto& level:data) level.get_to(masks.emplace_back().hidden);
    return masks;
}
int main(int argc,char** argv) try {
    if(argc!=5) throw std::invalid_argument("expected CLIENT SOURCE REFERENCE_MASK CANDIDATE_MASK");
    std::ifstream file(argv[2],std::ios::binary);
    auto model=assemble(read_xml(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),{})),argv[1]);
    auto reference=load(argv[3]), candidate=load(argv[4]);
    Settings s;
    s.threads=std::min(4u,workers(s));
    for(int i=0;i<3;++i) {
        auto& lod=model.lods[i];
        Scene scene(lod,s);
        auto& a=reference.at(i).hidden;
        auto& b=candidate.at(i).hidden;
        auto before=lod, after=lod;
        filter(before,reference[i]);
        filter(after,candidate[i]);
        Scene old_scene(before,s), new_scene(after,s);
        Vec3 lo{far_ray,far_ray,far_ray},hi=lo*(-1);
        for(auto& m:lod) for(auto j:m.indices) for(int k=0;k<3;++k) {
            lo[k]=std::min(lo[k],m.vertices[j].position[k]);
            hi[k]=std::max(hi[k],m.vertices[j].position[k]);
        }
        auto center=(lo+hi)*.5f;
        auto radius=length(hi-lo)*.5f;
        struct Counts { unsigned hits{},both{},lost{},saved{}; };
        // Held-out spherical directions and a different grid from the production pass.
        std::array<Counts,32> views{};
        parallel_for(views.size(),s,[&](std::size_t view) {
            auto d=around({0,1,0},2*(float(view)+.5f)/views.size()-1,
                          std::fmod(float(view)*.618033989f+.17f,1.f));
            auto u=unit(cross(d,std::abs(d[1])<.9f?Vec3{0,1,0}:Vec3{1,0,0}));
            auto v=cross(u,d);
            auto& counts=views[view];
            constexpr unsigned side=193;
            for(unsigned y=0;y<side;++y) for(unsigned x=0;x<side;++x) {
                auto p=center+(u*(2*(x+.5f)/side-1)+v*(2*(y+.5f)/side-1)-d*2)*radius;
                auto hit=scene.trace(p,d);
                if(!hit || dot(hit.normal,d)>=0) continue;
                auto m=hit.mesh-lod.data();
                bool old=a.at(m).at(hit.triangle), now=b.at(m).at(hit.triangle);
                auto missing=[&](const Scene& filtered) {
                    auto other=filtered.trace(p,d);
                    return !other || dot(other.normal,d)>=0 || other.distance>hit.distance+4*bias(p);
                };
                old=old && missing(old_scene);
                now=now && missing(new_scene);
                if(now && !old && argc==5) {
                    auto xyz=p+d*hit.distance;
                    std::osyncstream(std::cerr)<<"missing "<<hit.mesh->design<<"/"<<m<<" face="<<hit.triangle
                        <<" at "<<xyz[0]<<","<<xyz[1]<<","<<xyz[2]<<" uv="<<hit.u<<","<<hit.v
                        <<" cosine="<<dot(hit.normal,d)<<"\n";
                }
                ++counts.hits;
                counts.both+=old&&now;
                counts.lost+=!old&&now;
                counts.saved+=old&&!now;
            }
        });
        Counts total{};
        for(auto& c:views) {
            total.hits+=c.hits;
            total.both+=c.both;
            total.lost+=c.lost;
            total.saved+=c.saved;
        }
        std::cout<<i<<" hits="<<total.hits<<" bothHidden="<<total.both
                 <<" newHidden="<<total.lost<<" newlyKept="<<total.saved<<"\n";
    }
} catch(const std::exception& e) { std::cerr<<e.what(); return 1; }
