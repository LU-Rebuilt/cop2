#include "cop2/lighting.h"
#include "trace.h"
#include "light_samples.h"
#include <chrono>
#include <meshoptimizer.h>

namespace cop2 {
namespace {
void smooth(const Mesh& mesh,std::vector<Sample>& data) {
    // Only interpolate through actual topology. Split normals, separate parts
    // and material seams never share an accumulator.
    auto sums=data;
    std::vector<float> weights(data.size(),1);
    for(std::size_t j=0;j<mesh.indices.size();++j) {
        auto a=mesh.indices[j], b=mesh.indices[j-j%3+(j+1)%3];
        float weight=sat(dot(mesh.vertices[a].normal,mesh.vertices[b].normal));
        for(auto [i,k]:{std::pair{a,b},std::pair{b,a}}) {
            weights[i]+=weight;
            sums[i].visibility+=weight*data[k].visibility;
            sums[i].received=sums[i].received+data[k].received*weight;
        }
    }
    for(std::size_t i=0;i<data.size();++i) {
        data[i].visibility=.5f*(data[i].visibility+sums[i].visibility/weights[i]);
        data[i].received=(data[i].received+sums[i].received*(1/weights[i]))*.5f;
    }
}
}

std::vector<LightSite> light_sites(const Mesh& mesh,unsigned samples,const Settings& settings) {
    struct Fan { double total{}, cumulative{}; unsigned used{}; };
    std::vector<Fan> fans(mesh.vertices.size());
    std::vector<float> areas;
    areas.reserve(mesh.indices.size()/3);
    const auto& idx=mesh.indices;
    for(std::size_t t=0;t<idx.size();t+=3) {
        if(t%4096==0) check_cancel(settings);
        auto a=mesh.vertices[idx[t]].position;
        auto b=mesh.vertices[idx[t+1]].position;
        auto c=mesh.vertices[idx[t+2]].position;
        float area=length(cross(b-a,c-a));
        if(!std::isfinite(area)) throw std::invalid_argument("nonfinite lighting triangle area");
        areas.push_back(area);
        for(unsigned j=0;j<3;++j) fans[idx[t+j]].total+=area;
    }
    std::vector<LightSite> sites;
    sites.reserve(idx.size());
    for(std::size_t t=0;t<idx.size();t+=3) {
        if(t%4096==0) check_cancel(settings);
        const float area=areas[t/3];
        if(!(area>0)) continue;
        for(unsigned j=0;j<3;++j) {
            const auto id=idx[t+j];
            auto& fan=fans[id];
            // Round cumulative shares so even a one-ray bake spends its exact budget.
            fan.cumulative+=area;
            const auto end=static_cast<unsigned>(std::round(samples*fan.cumulative/fan.total));
            if(end==fan.used) continue;
            const auto p=mesh.vertices[id].position;
            const auto a=mesh.vertices[idx[t+(j+1)%3]].position;
            const auto b=mesh.vertices[idx[t+(j+2)%3]].position;
            // Sample from the corner toward the face. Limit travel to one stud
            // height so long faces don't move the whole bake under a stud.
            auto span=((a-p)+(b-p))*(.5f/3);
            constexpr float studHeight=.16f;
            if(float len=length(span);len>studHeight) span=span*(studHeight/len);
            sites.push_back({p,id,fan.used,end-fan.used,span});
            fan.used=end;
        }
    }
    for(std::size_t j=0;j<fans.size();++j)
        if(!fans[j].used) sites.push_back({mesh.vertices[j].position,j,0,samples});
    return sites;
}

BakeStats bake(Lod& lod,const Settings& s,const Lighting& l) {
    if(!l.samples||l.samples>4096||!std::isfinite(l.distance)||l.distance<=0||
       !std::isfinite(l.strength)||l.strength<0)
        throw std::invalid_argument("invalid lighting settings");
    using Clock=std::chrono::steady_clock;
    using Ms=std::chrono::duration<double,std::milli>;
    auto start=Clock::now();
    BakeStats stats;
    std::vector<std::vector<Sample>> data(lod.size());
    auto ready=start;
    {
        Scene scene(lod,s,Scene::Mode::Lighting);
        const bool emitters=l.strength>0 && std::any_of(lod.begin(),lod.end(),[](const Mesh& mesh) {
            return mesh.surface!=Surface::Transparent && std::any_of(mesh.vertices.begin(),mesh.vertices.end(),
                [](const Vertex& v){return peak(v.glow)>0;});
        });
        ready=Clock::now();
        parallel_for(lod.size(),s,[&](std::size_t i) {
            const auto& mesh=lod[i];
            if(mesh.surface==Surface::Transparent) return;
            auto& row=data[i];
            row.resize(mesh.vertices.size());
            for(const auto& site:light_sites(mesh,l.samples,s)) {
                check_cancel(s);
                const auto j=site.vertex;
                auto& v=mesh.vertices[j];
                auto normal=unit(v.normal);
                if(!(length(normal)>0)) throw std::runtime_error("zero length normal in lighting bake");
                auto key=mix64(mix64(s.seed+i)+j)+site.first;
                auto& value=row[j];
                for(unsigned k=0;k<site.count;++k) {
                    auto from=offset(site.point+site.span*((k+.5f)/site.count),normal);
                    const auto direction=diffuse(normal,key+k);
                    if(!emitters) {
                        if(!scene.occluded(from,direction,l.distance)) ++value.visibility;
                        continue;
                    }
                    auto hit=scene.trace(from,direction,l.distance);
                    if(!hit) ++value.visibility;
                    else if(l.strength>0)
                        value.received=value.received+hit.interpolate([](auto& p){return p.glow;});
                }
            }
            for(auto& value:row) {
                value.visibility/=l.samples;
                value.received=value.received*(l.strength/l.samples);
            }
        });
    }
    stats=compose(lod,data,l,s);
    stats.setup_ms=Ms(ready-start).count();
    stats.trace_ms=Ms(Clock::now()-ready).count();
    return stats;
}

BakeStats compose(Lod& lod,Samples& data,const Lighting& l,const Settings& s) {
    BakeStats stats;
    if(data.size()!=lod.size()) throw std::runtime_error("lighting mesh count mismatch");
    for(std::size_t i=0;i<lod.size();++i) {
        check_cancel(s);
        auto& m=lod[i];
        if(data[i].empty() && m.surface==Surface::Transparent) continue;
        if(data[i].size()!=m.vertices.size()) throw std::runtime_error("lighting vertex count mismatch");
        if(l.smooth) smooth(m,data[i]);
        bool emit=false;
        for(std::size_t j=0;j<data[i].size();++j) {
            auto& v=m.vertices[j];
            const auto& a=data[i][j];
            auto base=rgb(v.color);
            auto reflected=base*a.received;
            auto emission=v.glow+reflected;
            if(peak(reflected)>0) ++stats.receivers;
            if(peak(emission)>0) emit=true;
            auto lit=base*a.visibility+reflected;
            for(int k=0;k<3;++k) lit[k]=std::max(lit[k],v.glow[k]);
            set_rgb(v.color,lit);
            if(l.super_emissive) v.color[3]=sat(peak(emission));
        }
        if(l.super_emissive) {
            if(emit) m.surface=Surface::SuperEmissive;
            else for(auto& v:m.vertices) v.color[3]=1;
        }
        stats.vertices+=data[i].size();
    }
    stats.rays=stats.vertices*l.samples;
    return stats;
}

void optimize_layout(Lod& lod) {
    for(auto& m:lod) {
        if(m.indices.empty() || m.surface==Surface::Transparent) continue;
        meshopt_optimizeVertexCache(m.indices.data(),m.indices.data(),m.indices.size(),m.vertices.size());
        auto n=meshopt_optimizeVertexFetch(m.vertices.data(),m.indices.data(),m.indices.size(),
                                           m.vertices.data(),m.vertices.size(),sizeof(Vertex));
        m.vertices.resize(n);
    }
}
}
