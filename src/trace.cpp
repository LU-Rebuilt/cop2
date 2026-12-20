#include "trace.h"
#include <embree4/rtcore.h>
#include <cstring>
#include <string>

namespace cop2 {
struct Scene::Impl {
    std::shared_ptr<std::atomic<std::uint64_t>> remaining;
    RTCDevice device{};
    RTCScene scene{};
    std::vector<const Mesh*> sources;

    ~Impl() {
        if (scene) rtcReleaseScene(scene);
        if (device) rtcReleaseDevice(device);
    }
    void check() const {
        auto err=rtcGetDeviceError(device);
        if (err != RTC_ERROR_NONE) throw std::runtime_error("Embree error " + std::to_string(err));
    }
};

static void ignoreBackfaces(const RTCFilterFunctionNArguments* args) {
    const auto n=args->N;
    for(unsigned i=0;i<n;++i) {
        if(!args->valid[i]) continue;
        if(RTCRayN_dir_x(args->ray,n,i)*RTCHitN_Ng_x(args->hit,n,i)+
           RTCRayN_dir_y(args->ray,n,i)*RTCHitN_Ng_y(args->hit,n,i)+
           RTCRayN_dir_z(args->ray,n,i)*RTCHitN_Ng_z(args->hit,n,i)>=0)
            args->valid[i]=0;
    }
}
Scene::Scene(const Lod& meshes, const Settings& s, Mode mode) : impl(std::make_unique<Impl>()) {
    const bool transparent=mode==Mode::IncludeTransparent;
    check_cancel(s);
    if (s.threads>std::max(1u,std::thread::hardware_concurrency()))
        throw std::invalid_argument("threads exceeds available logical processors");
    auto& state=*impl;
    state.remaining=s.remaining_rays;
    state.device=rtcNewDevice(("threads="+std::to_string(workers(s))).c_str());
    if (!state.device) throw std::runtime_error("cannot initialize Embree");
    state.scene=rtcNewScene(state.device);
    state.check();
    rtcSetSceneFlags(state.scene,RTC_SCENE_FLAG_ROBUST);
    for (const auto& mesh : meshes) {
        if ((!transparent && mesh.surface==Surface::Transparent) || mesh.indices.empty()) continue;
        check_cancel(s);
        if (mesh.indices.size()%3) throw std::runtime_error("incomplete triangle");
        for (auto i : mesh.indices)
            if (i>=mesh.vertices.size()) throw std::runtime_error("invalid trace index");
        for (auto& v:mesh.vertices)
            for (auto x:v.position)
                if(!std::isfinite(x)) throw std::runtime_error("invalid trace position");
        auto geometry=rtcNewGeometry(state.device,RTC_GEOMETRY_TYPE_TRIANGLE);
        state.check();
        // The enclosing Vertex stride leaves room for Embree's 16-byte position access.
        rtcSetSharedGeometryBuffer(geometry,RTC_BUFFER_TYPE_VERTEX,0,RTC_FORMAT_FLOAT3,
            mesh.vertices.data(),offsetof(Vertex,position),sizeof(Vertex),mesh.vertices.size());
        rtcSetSharedGeometryBuffer(geometry,RTC_BUFFER_TYPE_INDEX,0,RTC_FORMAT_UINT3,
            mesh.indices.data(),0,3*sizeof(std::uint32_t),mesh.indices.size()/3);
        if(mode==Mode::Lighting) {
            rtcSetGeometryIntersectFilterFunction(geometry,ignoreBackfaces);
            rtcSetGeometryOccludedFilterFunction(geometry,ignoreBackfaces);
        }
        rtcCommitGeometry(geometry);
        rtcAttachGeometryByID(state.scene,geometry,static_cast<unsigned>(state.sources.size()));
        rtcReleaseGeometry(geometry);
        state.check();
        state.sources.push_back(&mesh);
    }
    rtcSetSceneProgressMonitorFunction(state.scene,[](void* p,double) {
        return !static_cast<const Settings*>(p)->cancel.stop_requested();
    },const_cast<Settings*>(&s));
    rtcCommitScene(state.scene);
    rtcSetSceneProgressMonitorFunction(state.scene,nullptr,nullptr);
    state.check();
}
Scene::~Scene()=default;

static void consume(std::atomic<std::uint64_t>* counter) {
    if (counter) {
        auto left=counter->load(std::memory_order_relaxed);
        do {
            if(!left) throw std::runtime_error("ray budget exhausted");
        } while(!counter->compare_exchange_weak(left,left-1,std::memory_order_relaxed));
    }
}
bool Scene::occluded(Vec3 from,Vec3 direction,float end) const {
    consume(impl->remaining.get());
    RTCRay ray{};
    ray.org_x=from[0]; ray.org_y=from[1]; ray.org_z=from[2];
    ray.dir_x=direction[0]; ray.dir_y=direction[1]; ray.dir_z=direction[2];
    ray.tfar=end;
    ray.mask=~0u;
    rtcOccluded1(impl->scene,&ray);
    return ray.tfar<0;
}
Hit Scene::trace(Vec3 from,Vec3 direction,float end,float start) const {
    consume(impl->remaining.get());
    RTCRayHit q{};
    q.ray.org_x=from[0]; q.ray.org_y=from[1]; q.ray.org_z=from[2];
    q.ray.dir_x=direction[0]; q.ray.dir_y=direction[1]; q.ray.dir_z=direction[2];
    q.ray.tnear=start;
    q.ray.tfar=end;
    q.ray.mask=~0u;
    q.hit.geomID=RTC_INVALID_GEOMETRY_ID;
    rtcIntersect1(impl->scene,&q);
    if (q.hit.geomID == RTC_INVALID_GEOMETRY_ID) return {};
    return {impl->sources[q.hit.geomID], q.hit.primID, q.ray.tfar,q.hit.u,q.hit.v,
            unit({q.hit.Ng_x,q.hit.Ng_y,q.hit.Ng_z})};
}
}
