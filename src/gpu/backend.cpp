#include "device.h"
#include "../trace.h"
#include <bit>
#include <chrono>
#include <cstring>

namespace cop2::gpu {
namespace {
using Clock=std::chrono::steady_clock;
using U32=std::uint32_t;
using U64=std::uint64_t;
double ms(Clock::time_point start) {
    return std::chrono::duration<double,std::milli>(Clock::now()-start).count();
}

// Bound mapped staging space and worst-case work per synchronous submission.
// These affect cancellation latency and occupancy, never sampling quality.
constexpr U32 batch_size=16384;
constexpr U32 batch_work=4*1024*1024;
constexpr U32 max_rounds=128; // 32 paths per workgroup round
struct alignas(16) Vector { Vec3 xyz; float pad{}; };
struct Pair { Vector a,b; };
struct Job { Vector a,b,c; U64 key; U32 points{},pad{}; };
struct Result { U32 state,points; U64 rays; };
static_assert(sizeof(Pair)==32 && sizeof(Job)==64 && sizeof(Result)==16);
static_assert(std::endian::native==std::endian::little);

void consume(const Settings& s,U64 rays) {
    if(!s.remaining_rays) return;
    auto left=s.remaining_rays->load(std::memory_order_relaxed);
    do {
        if(left<rays) throw std::runtime_error("ray budget exhausted");
    } while(!s.remaining_rays->compare_exchange_weak(left,left-rays,std::memory_order_relaxed));
}

void finite(Vec3 v) {
    for(float x:v) if(!std::isfinite(x)) throw std::invalid_argument("nonfinite GPU trace input");
}

struct Pass {
    const Settings& s;
    Clock::time_point start=Clock::now(),ready{};
    Timings time;
    SceneBuffers buffers;

    Pass(Device& device,const Settings& settings,const Lod& lod,std::span<const Box> boxes,U32 capacity)
        :s(settings),buffers(device) {
        check_cancel(s);
        device.budget=s.gpu_memory_bytes;
        U64 nv=0,ni=0;
        for(auto& mesh:lod) {
            if(mesh.surface==Surface::Transparent || mesh.indices.empty()) continue;
            if(mesh.indices.size()%3) throw std::invalid_argument("incomplete GPU triangle");
            nv+=mesh.vertices.size();
            ni+=mesh.indices.size();
            if(nv>UINT32_MAX || ni>UINT32_MAX || ni/3>device.limits.maxPrimitiveCount)
                throw std::runtime_error("GPU acceleration structure size exceeded");
        }
        constexpr auto storage=VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
        constexpr auto source=storage|VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR|
                              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;
        buffers.vertices.create(nv*sizeof(Pair),source);
        buffers.indices.create(ni*sizeof(U32),source);
        buffers.boxes.create(boxes.size()*sizeof(Pair),storage);
        buffers.jobs.create(capacity*sizeof(Job),storage);
        // Reserve a final counter for HSR's last, budget-constrained round.
        buffers.results.create((capacity+1)*sizeof(Result),storage,true,true);

        auto setup=Clock::now();
        auto verts=static_cast<Pair*>(buffers.vertices.data);
        auto indices=static_cast<U32*>(buffers.indices.data);
        U32 offset=0;
        U32 checked=0;
        for(auto& mesh:lod) {
            check_cancel(s);
            if(mesh.surface==Surface::Transparent || mesh.indices.empty()) continue;
            for(auto& v:mesh.vertices) {
                if(++checked%batch_size==0) check_cancel(s);
                finite(v.position);
                finite(v.glow);
                *verts++={{v.position},{v.glow}};
            }
            for(auto i:mesh.indices) {
                if(++checked%batch_size==0) check_cancel(s);
                if(i>=mesh.vertices.size()) throw std::invalid_argument("invalid GPU trace index");
                *indices++=offset+i;
            }
            offset+=static_cast<U32>(mesh.vertices.size());
        }
        auto volumes=static_cast<Pair*>(buffers.boxes.data);
        for(auto& box:boxes) *volumes++={{box.lo},{box.hi}};
        time.upload_ms=ms(setup);
        check_cancel(s);
        auto accel=Clock::now();
        buffers.build(static_cast<U32>(nv),static_cast<U32>(ni/3));
        buffers.bind();
        time.accel_ms=ms(accel);
        time.setup_ms=ms(start);
        ready=Clock::now();
    }

    void upload(std::span<const Job> jobs) {
        check_cancel(s);
        auto before=Clock::now();
        std::memcpy(buffers.jobs.data,jobs.data(),jobs.size_bytes());
        time.upload_ms+=ms(before);
    }
    void run(const Params& p,bool hsr) {
        check_cancel(s);
        auto before=Clock::now();
        buffers.d.dispatch(p,hsr);
        time.dispatch_ms+=ms(before);
        check_cancel(s);
    }
    Timings finish() {
        check_cancel(s);
        time.trace_ms=ms(ready);
        return time;
    }
};
}

struct Session::Impl {
    Device device;
    Timings times;
};

Session::Session():impl(std::make_unique<Impl>()) { impl->device.init(); }
Session::~Session()=default;
std::string Session::name() const { return impl->device.properties.deviceName; }
Timings Session::timings() const { return impl->times; }

Mask Session::classify(const Lod& targets,const Lod& blockers,const Settings& s,const Visibility& v) {
    check_cancel(s);
    if(!std::isfinite(v.density) || v.density<0 || !v.paths || v.paths>1024 || v.bounces>64 ||
       (v.ground&&!std::isfinite(*v.ground))) throw std::invalid_argument("invalid HSR settings");
    if(v.protected_spaces.size()>batch_work/(v.bounces+1)-1)
        throw std::runtime_error("GPU visibility box work exceeds dispatch capacity");
    for(auto& b:v.protected_spaces)
        for(int i=0;i<3;++i)
            if(!(b.lo[i]<b.hi[i]) || !std::isfinite(b.lo[i]) || !std::isfinite(b.hi[i]))
                throw std::invalid_argument("invalid visibility box");

    Params p{};
    p.boxes=static_cast<U32>(v.protected_spaces.size());
    p.paths=v.paths;
    p.bounces=v.bounces;
    p.has_ground=v.ground.has_value();
    p.ground=v.ground.value_or(0);
    const U32 path_limit=batch_work/(1+p.boxes)/(1+p.bounces);
    Mask out;
    U32 capacity=0;
    for(auto& mesh:targets) {
        if(mesh.indices.size()%3) throw std::invalid_argument("incomplete target triangle");
        auto n=mesh.indices.size()/3;
        out.hidden.emplace_back(n,0);
        if(mesh.surface!=Surface::Transparent)
            capacity+=static_cast<U32>(std::min<std::size_t>(batch_size-capacity,n));
    }
    capacity=std::min(capacity,std::max(1u,path_limit/32));
    Pass pass(impl->device,s,blockers,v.protected_spaces,capacity);
    std::vector<Job> jobs;
    std::vector<std::uint8_t*> destination;
    jobs.reserve(capacity);
    destination.reserve(capacity);

    auto flush=[&] {
        if(jobs.empty()) return;
        pass.upload(jobs);
        p.count=static_cast<U32>(jobs.size());
        p.first=0;
        U32 pending=p.count;
        U64 accounted=0;
        while(pending) {
            // Each result carries the original ordering and the running prefix
            // counts. Finished workgroups return immediately on continuation.
            U32 chunk=std::min(32*max_rounds,path_limit/pending);
            if(s.remaining_rays) {
                auto budget=s.remaining_rays->load(std::memory_order_relaxed);
                auto allowed=budget/pending/(1+p.bounces);
                chunk=static_cast<U32>(std::max<U64>(1,std::min<U64>(chunk,allowed)));
                p.limit_queries=allowed==0;
                if(p.limit_queries) {
                    p.query_limit=static_cast<U32>(budget);
                    static_cast<Result*>(pass.buffers.results.data)[p.count]={};
                }
            }
            p.end=p.first+chunk;
            pass.run(p,true);
            auto before=Clock::now();
            auto results=static_cast<const Result*>(pass.buffers.results.data);
            U64 rays=0;
            pending=0;
            for(U32 j=0;j<p.count;++j) {
                auto r=results[j];
                if(!r.state) ++pending;
                if(r.state==2) *destination[j]=1;
                rays+=r.rays;
            }
            consume(s,rays-accounted);
            accounted=rays;
            p.first=p.end;
            if(!pending) {
                out.rays+=rays;
                for(U32 j=0;j<p.count;++j) {
                    out.points+=results[j].points;
                    out.removed+=*destination[j];
                }
            }
            pass.time.readback_ms+=ms(before);
        }
        jobs.clear();
        destination.clear();
    };
    for(std::size_t i=0;i<targets.size();++i) {
        auto& m=targets[i];
        if(m.surface==Surface::Transparent) continue;
        for(std::size_t f=0;f<out.hidden[i].size();++f) {
            check_cancel(s);
            auto pos=[&](int k){return m.vertices.at(m.indices[3*f+k]).position;};
            auto a=pos(0),b=pos(1),c=pos(2);
            finite(a); finite(b); finite(c);
            double area=length(cross(b-a,c-a))*.5;
            if(!(area>0) || !std::isfinite(area)) continue;
            double samples=std::max(7.,std::ceil(area*v.density));
            if(samples>1000000) throw std::runtime_error("HSR exceeds one million points on a face");
            jobs.push_back({{a},{b},{c},mix64(mix64(s.seed+i)+f),static_cast<U32>(samples)});
            destination.push_back(&out.hidden[i][f]);
            if(jobs.size()==capacity || (s.remaining_rays && jobs.size()>=
                s.remaining_rays->load(std::memory_order_relaxed)/(p.bounces+1))) flush();
        }
    }
    flush();
    impl->times=pass.finish();
    out.setup_ms=impl->times.setup_ms;
    out.trace_ms=impl->times.trace_ms;
    return out;
}

Samples Session::lighting(const Lod& lod,const Settings& s,const Lighting& l) {
    check_cancel(s);
    if(!l.samples || l.samples>4096 || !std::isfinite(l.distance) || l.distance<=0 ||
       !std::isfinite(l.strength) || l.strength<0)
        throw std::invalid_argument("invalid lighting settings");
    Params p{};
    p.paths=l.samples;
    p.distance=l.distance;
    p.strength=l.strength;
    Samples out(lod.size());
    U32 capacity=0;
    for(std::size_t i=0;i<lod.size();++i) if(lod[i].surface!=Surface::Transparent) {
        auto n=lod[i].vertices.size();
        capacity+=static_cast<U32>(std::min<std::size_t>(batch_size-capacity,std::max(n,lod[i].indices.size())));
        out[i].resize(n);
    }
    capacity=std::min(capacity,batch_work/l.samples);
    Pass pass(impl->device,s,lod,{},capacity);
    std::vector<Job> jobs;
    std::vector<Sample*> destination;
    jobs.reserve(capacity);
    destination.reserve(capacity);
    auto flush=[&] {
        if(jobs.empty()) return;
        p.count=static_cast<U32>(jobs.size());
        U64 rays=0;
        for(const auto& job:jobs) rays+=job.points;
        consume(s,rays);
        pass.upload(jobs);
        pass.run(p,false);
        auto before=Clock::now();
        auto results=static_cast<const Result*>(pass.buffers.results.data);
        for(U32 j=0;j<p.count;++j) {
            const auto part=std::bit_cast<Sample>(results[j]);
            auto& value=*destination[j];
            value.visibility+=part.visibility;
            value.received=value.received+part.received;
        }
        pass.time.readback_ms+=ms(before);
        jobs.clear();
        destination.clear();
    };
    for(std::size_t i=0;i<lod.size();++i) {
        if(out[i].empty()) continue;
        for(const auto& site:light_sites(lod[i],l.samples,s)) {
            check_cancel(s);
            const auto j=site.vertex;
            auto& v=lod[i].vertices[j];
            finite(v.position);
            auto n=unit(v.normal);
            if(!(length(n)>0)) throw std::runtime_error("zero length normal in lighting bake");
            jobs.push_back({{site.point},{n},{site.span},mix64(mix64(s.seed+i)+j)+site.first,site.count});
            destination.push_back(&out[i][j]);
            if(jobs.size()==capacity) flush();
        }
    }
    flush();
    for(auto& row:out) for(auto& value:row) {
        value.visibility/=l.samples;
        value.received=value.received*(l.strength/l.samples);
    }
    impl->times=pass.finish();
    return out;
}
}
