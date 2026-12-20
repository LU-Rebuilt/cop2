#pragma once
#include "math3.h"
#include "cop2/process.h"
#include <atomic>
#include <exception>
#include <limits>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <memory>

namespace cop2 {
using lu::brick::Lod;
using lu::brick::Mesh;
using lu::brick::Surface;
using lu::brick::Vertex;
constexpr float far_ray = std::numeric_limits<float>::infinity();
struct Hit {
    const Mesh* mesh{};
    unsigned triangle{};
    float distance{far_ray}, u{}, v{};
    Vec3 normal{};
    explicit operator bool() const { return mesh != nullptr; }
    const Vertex& corner(unsigned i) const {
        return mesh->vertices[mesh->indices[triangle*3+i]];
    }
    template<class Get>
    Vec3 interpolate(Get get) const {
        return get(corner(0))*(1-u-v) + get(corner(1))*u + get(corner(2))*v;
    }
};

// Owns acceleration data. The original LOD remains alive and immutable during all queries.
class Scene {
    struct Impl;
    std::unique_ptr<Impl> impl;
public:
    enum class Mode { Solid, IncludeTransparent, Lighting };
    Scene(const Lod& meshes, const Settings& settings, Mode mode = Mode::Solid);
    ~Scene();
    Hit trace(Vec3 from, Vec3 direction, float end = far_ray, float start = 0) const;
    bool occluded(Vec3 from, Vec3 direction, float end = far_ray) const;
};
inline unsigned workers(const Settings& s) {
    return s.threads ? s.threads : std::max(1u,std::thread::hardware_concurrency());
}
inline void check_cancel(const Settings& s) {
    if (s.cancel.stop_requested()) throw std::runtime_error("processing canceled");
}
template<class Fn>
void parallel_for(std::size_t count, const Settings& s, Fn fn) {
    check_cancel(s);
    if (!count) return;
    const auto concurrency = std::min<std::size_t>(workers(s),count);
    std::atomic<std::size_t> cursor{};
    std::exception_ptr failure;
    std::mutex lock;
    auto job = [&] {
        try {
            for (;;) {
                auto i=cursor.fetch_add(1,std::memory_order_relaxed);
                if (i>=count) break;
                check_cancel(s);
                fn(i);
            }
        } catch (...) {
            cursor.store(count);
            std::lock_guard guard(lock);
            if (!failure) failure=std::current_exception();
        }
    };
    {
        std::vector<std::jthread> pool;
        for (std::size_t i=1; i<concurrency; ++i) pool.emplace_back(job);
        job();
    }
    if (failure) std::rethrow_exception(failure);
}

inline float bias(Vec3 p) {
    const float magnitude=std::max({1.f,std::abs(p[0]),std::abs(p[1]),std::abs(p[2])});
    return std::max(1e-5f, 2*std::numeric_limits<float>::epsilon()*magnitude);
}
inline Vec3 offset(Vec3 p,Vec3 n) { return p+n*bias(p); }
inline Vec3 around(Vec3 axis, float z, float angle) {
    Vec3 ref = std::abs(axis[1])<.9f ? Vec3{0,1,0} : Vec3{1,0,0};
    Vec3 t=unit(cross(ref,axis)), b=cross(axis,t);
    float phi=2*std::numbers::pi_v<float>*angle;
    return axis*z+(t*std::cos(phi)+b*std::sin(phi))*std::sqrt(std::max(0.f,1-z*z));
}
inline Vec3 diffuse(Vec3 n,std::uint64_t key) {
    return around(n,std::sqrt(1-random01(key)),random01(key ^ 0x19bf83d739afe821ULL));
}
}
