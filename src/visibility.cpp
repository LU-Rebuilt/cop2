#include "cop2/visibility.h"
#include "trace.h"
#include "exterior.h"
#include <chrono>

namespace cop2 {
namespace {
using Clock=std::chrono::steady_clock;
struct Counts { std::uint64_t points{}, rays{}, removed{}; };

bool enters(Vec3 p,Vec3 d,const Box& box,float limit) {
    float first=0, last=limit;
    for(int i=0;i<3;++i) {
        if(d[i]==0) {
            if(p[i]<box.lo[i] || p[i]>box.hi[i]) return false;
            continue;
        }
        float a=(box.lo[i]-p[i])/d[i], b=(box.hi[i]-p[i])/d[i];
        first=std::max(first,std::min(a,b));
        last=std::min(last,std::max(a,b));
    }
    return first<=last && first<limit;
}

bool escapes(const Scene& scene, Vec3 p, Vec3 n, std::uint64_t key, const Visibility& v, Counts& count) {
    for(unsigned step=0;;++step) {
        auto dir=diffuse(n,mix64(key+step));
        p=offset(p,n);
        float floor=far_ray;
        if(v.ground && dir[1]<0) {
            // Origin bias can move a flush underside into the solid.
            if(p[1]<=*v.ground) return false;
            floor=(*v.ground-p[1])/dir[1];
        }
        // On the last segment only escape matters. Protected volumes
        // still require nearest-hit distance for correct ordering.
        if(step==v.bounces && v.protected_spaces.empty()) {
            if(floor!=far_ray) return false;
            ++count.rays;
            return !scene.occluded(p,dir);
        }
        auto hit=scene.trace(p,dir,floor);
        ++count.rays;
        float end=std::min(hit.distance,floor);
        if(end==far_ray) return true;
        for(auto& b:v.protected_spaces) if(enters(p,dir,b,end)) return true;
        if(step==v.bounces || !hit) return false;
        p=p+dir*hit.distance;
        n=dot(dir,hit.normal)>0 ? hit.normal*(-1) : hit.normal;
        if(!(dot(n,n)>0)) return true;
    }
}

bool hidden(const Scene& scene,const Mesh& m,std::size_t face,std::uint64_t key,
            const Visibility& v,const Settings& s,Counts& count) {
    auto pos=[&](int k){return m.vertices.at(m.indices[3*face+k]).position;};
    Vec3 a=pos(0),b=pos(1),c=pos(2);
    auto normal=cross(b-a,c-a);
    double area=length(normal)*.5;
    if(!(area>0) || !std::isfinite(area)) return false;
    normal=unit(normal);
    const Vec3 anchors[]={(a+b+c)*(1.f/3),a,b,c,(a+b)*.5f,(b+c)*.5f,(c+a)*.5f};
    double samples=std::max(7.,std::ceil(area*v.density));
    if(samples>1000000) throw std::runtime_error("HSR exceeds one million points on a face");
    for(unsigned i=0;i<samples;++i) {
        check_cancel(s);
        const auto point=mix64(key+i);
        Vec3 p;
        if(i<7) p=anchors[i];
        else {
            float u=std::sqrt(random01(point)), w=random01(~point);
            p=a*(1-u)+b*(u*(1-w))+c*(u*w);
        }
        ++count.points;
        for(unsigned j=0;j<v.paths;++j)
            if(escapes(scene,p,normal,mix64((point^0xa42ab67ULL)+j),v,count)) return false;
    }
    ++count.removed;
    return true;
}
}

float ground_height(const lu::brick::Model& model) {
    float y=far_ray;
    for(const auto& mesh:model.lods.front())
        for(auto index:mesh.indices) {
            float h=mesh.vertices.at(index).position[1];
            if(!std::isfinite(h)) throw std::invalid_argument("nonfinite ground coordinate");
            y=std::min(y,h);
        }
    if(y==far_ray) throw std::invalid_argument("automatic ground needs LOD0 geometry");
    return y;
}

static void retain(const Scene&,const Lod&,Mask&,const Settings&,const Visibility&);
static Mask classify_impl(const Lod& targets,const Lod& blockers,const Settings& s,const Visibility& v,bool exterior) {
    if(!std::isfinite(v.density)||v.density<0||!v.paths||v.paths>1024||v.bounces>64||
       (v.ground&&!std::isfinite(*v.ground))) throw std::invalid_argument("invalid HSR settings");
    for(auto& b:v.protected_spaces)
        for(int i=0;i<3;++i)
            if(!(b.lo[i]<b.hi[i])||!std::isfinite(b.lo[i])||!std::isfinite(b.hi[i]))
                throw std::invalid_argument("invalid visibility box");
    Mask out;
    auto start=Clock::now();
    Scene scene(blockers,s);
    auto ready=Clock::now();
    struct Batch { std::size_t mesh,first; Counts count; };
    std::vector<Batch> batches;
    for(std::size_t i=0;i<targets.size();++i) {
        auto& m=targets[i];
        if(m.indices.size()%3) throw std::invalid_argument("incomplete target triangle");
        auto n=m.indices.size()/3;
        out.hidden.emplace_back(n,0);
        if(m.surface!=Surface::Transparent)
            for(std::size_t f=0;f<n;f+=64) batches.push_back({i,f,{}});
    }
    parallel_for(batches.size(),s,[&](std::size_t job) {
        auto& [i,first,count]=batches[job];
        auto& row=out.hidden[i];
        for(auto f=first;f<std::min(first+64,row.size());++f)
            row[f]=hidden(scene,targets[i],f,mix64(mix64(s.seed+i)+f),v,s,count);
    });
    for(auto& batch:batches) {
        out.points+=batch.count.points;
        out.rays+=batch.count.rays;
        out.removed+=batch.count.removed;
    }
    using Ms=std::chrono::duration<double,std::milli>;
    out.setup_ms=Ms(ready-start).count();
    out.trace_ms=Ms(Clock::now()-ready).count();
    if(exterior) retain(scene,targets,out,s,v);
    return out;
}

Mask classify(const Lod& targets,const Lod& blockers,const Settings& s,const Visibility& v) {
    return classify_impl(targets,blockers,s,v,false);
}
Mask classify_model(const Lod& lod,const Settings& s,const Visibility& v) {
    return classify_impl(lod,lod,s,v,true);
}
void protect_exterior(const Lod& lod,Mask& mask,const Settings& s,const Visibility& v) {
    if(!mask.removed) return;
    auto start=Clock::now();
    Scene scene(lod,s);
    retain(scene,lod,mask,s,v);
    mask.exterior_ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

// Supplement paths leaving the surface with first hits arriving from outside.
// This pass can only keep faces. Atomic writes allow different views to agree
// on a triangle without allocating an additional copy of each LOD's mask.
static void retain(const Scene& scene,const Lod& lod,Mask& mask,const Settings& s,const Visibility& v) {
    if(!mask.removed) return;
    auto start=Clock::now();
    Vec3 lo{far_ray,far_ray,far_ray}, hi=lo*(-1);
    for(auto& m:lod) for(auto index:m.indices) {
        auto& p=m.vertices[index].position;
        for(int k=0;k<3;++k) {
            lo[k]=std::min(lo[k],p[k]);
            hi[k]=std::max(hi[k],p[k]);
        }
    }
    const auto center=(lo+hi)*.5f;
    const auto radius=length(hi-lo)*.5f;
    constexpr unsigned side=256; // Twice the default UGC image width.
    std::atomic<std::uint64_t> rays{};
    parallel_for(27*side,s,[&](std::size_t task) {
        const auto view=task/side;
        if(view==13) return;
        auto d=unit({float(view%3)-1,float(view/3%3)-1,float(view/9)-1});
        if(v.ground && d[1]>0) return;
        auto u=unit(cross(d,std::abs(d[1])<.9f?Vec3{0,1,0}:Vec3{1,0,0}));
        auto up=cross(u,d);
        const float y=2*(float(task%side)+.5f)/side-1;
        unsigned queries=0;
        for(unsigned x=0;x<side;++x) {
            auto p=center+(u*(2*(x+.5f)/side-1)+up*y-d*2)*radius;
            if(v.ground && p[1]<=*v.ground) continue;
            ++queries;
            auto hit=scene.trace(p,d);
            if(!hit || dot(hit.normal,d)>=0) continue;
            if(v.ground && p[1]+d[1]*hit.distance<=*v.ground) continue;
            auto& flag=mask.hidden[hit.mesh-lod.data()][hit.triangle];
            std::atomic_ref<std::uint8_t> mark(flag);
            if(mark.load(std::memory_order_relaxed)!=2) mark.store(2,std::memory_order_relaxed);
        }
        rays+=queries;
    });
    // Preserve both halves of a flat surface across the arbitrary split
    // diagonal. Only direct hits seed this one-ring expansion.
    const auto prior=mask.removed;
    mask.removed=0;
    for(std::size_t i=0;i<lod.size();++i) {
        const auto& m=lod[i];
        auto& flags=mask.hidden[i];
        std::vector<std::uint8_t> seen(m.vertices.size());
        for(std::size_t f=0;f<flags.size();++f) if(flags[f]==2) {
            for(unsigned k=0;k<3;++k) seen[m.indices[3*f+k]]=1;
            flags[f]=0;
        }
        for(std::size_t f=0;f<flags.size();++f) if(flags[f]) {
            auto a=m.indices[3*f],b=m.indices[3*f+1],c=m.indices[3*f+2];
            if(seen[a]+seen[b]+seen[c]>=2) {
                const auto& p=m.vertices;
                if(!v.ground || std::max({p[a].position[1],p[b].position[1],p[c].position[1]})>*v.ground)
                    flags[f]=0;
            }
            mask.removed+=flags[f];
        }
    }
    mask.restored=prior-mask.removed;
    mask.exterior_rays=rays.load();
    mask.exterior_ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

void filter(Lod& lod,const Mask& mask) {
    if(mask.hidden.size()!=lod.size()) throw std::invalid_argument("mask mesh count");
    for(std::size_t i=0;i<lod.size();++i)
        if(mask.hidden[i].size()*3!=lod[i].indices.size()) throw std::invalid_argument("mask face count");
    for(std::size_t i=0;i<lod.size();++i) {
        auto& m=lod[i];
        std::vector<Vertex> kept;
        std::vector<std::uint32_t> remap(m.vertices.size(),UINT32_MAX);
        std::size_t dst=0;
        for(std::size_t j=0;j<m.indices.size();++j) if(!mask.hidden[i][j/3]) {
            auto src=m.indices[j];
            auto& index=remap.at(src);
            if(index==UINT32_MAX) {
                index=static_cast<std::uint32_t>(kept.size());
                kept.push_back(m.vertices[src]);
            }
            m.indices[dst++]=index;
        }
        m.indices.resize(dst);
        m.vertices.swap(kept);
    }
    std::erase_if(lod,[](const Mesh& m){return m.indices.empty();});
}
}
