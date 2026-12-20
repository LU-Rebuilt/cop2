#include "cop2/render.h"
#include "trace.h"
#include "comparison.h"

namespace cop2 {
namespace {
// Source: Squareville/LU-Toolbox-UGC-Render dfadd2b, UGC_Renders.blend.
// Transform Blender (x,y,z) to model (x,z,-y). Light vectors point towards the sun.
struct Sun {
    Vec3 direction, energy;
    float min_cos;
};
struct Rig {
    CameraOverride camera;
    std::vector<Sun> suns;
    IconStyle style;
};
Rig rig_for(std::string_view preset) {
    std::string name(preset);
    for (char& c : name) if (c>='A' && c<='Z') c+='a'-'A';
    const float degree=std::numbers::pi_v<float>/180.f;
    const float key_min_cos=std::cos(12*degree); // 24 degree diameter for softer shadows.
    if (name=="car" || name=="brickbuild")
        return {{{-.756203f,-.334462f,-.562398f},{-.259540f,.942306f,-.211419f},50},
                {{{.228931f,.769358f,.596388f},{2.5f,2.5f,2.5f},key_min_cos}}};
    if (name=="quadrupedpet")
        return {{{-.67f,-.31f,-.674f},{0,1,0},58},
                {{{.4f,.74f,.54f},{2.6f,2.44f,2.25f},key_min_cos},
                 {{-.82f,.5f,-.28f},{.45f,.56f,.75f},std::cos(18*degree)}}};
    if (name=="rocket")
        return {{{-.337619f,-.715482f,-.611636f},{.911378f,-.410964f,-.022336f},35},
                {{{.896296f,.235753f,.375597f},Vec3{1,.938685f,.930111f}*2,key_min_cos},
                 {{-.743997f,.021427f,.667839f},Vec3{.313988f,.603827f,1}*.22f,std::cos(7.5f*degree)}}};
    throw std::invalid_argument("unknown UGC preset (expected BrickBuild, Car, Rocket or QuadrupedPet)");
}

Frame frame(const Lod& lod, const CameraOverride& camera, float scale) {
    if (!(camera.lens_mm>0 && std::isfinite(camera.lens_mm)))
        throw std::invalid_argument("camera requires a finite positive lens");
    const auto f=unit(camera.forward), r=unit(cross(f,camera.up)), u=unit(cross(r,f));
    const float tangent=18/camera.lens_mm; // 36 mm sensor, square output
    if (!(length(u)>.99f && tangent>0 && std::isfinite(tangent)))
        throw std::invalid_argument("camera requires finite nonparallel directions and a positive lens");
    // Opposing perspective side planes fitted independently against every indexed vertex.
    // Their intersection fixes the lateral center. The add-on then dollies straight back.
    Vec3 reference{};
    bool first=true;
    float left=-far_ray,right=-far_ray,top=-far_ray,bottom=-far_ray;
    for (const auto& mesh:lod) for (auto i:mesh.indices) {
        auto p=mesh.vertices.at(i).position;
        if (first) { reference=p; first=false; }
        p=p-reference;
        const float x=dot(p,r), y=dot(p,u), z=dot(p,f)*tangent;
        left=std::max(left,-x-z); right=std::max(right,x-z);
        top=std::max(top,y-z); bottom=std::max(bottom,-y-z);
    }
    const Vec3 center=reference+r*((right-left)*.5f)+u*((top-bottom)*.5f);
    float distance=-far_ray, near_depth=far_ray;
    for (const auto& mesh:lod) for (auto i:mesh.indices) {
        const auto p=mesh.vertices[i].position-center;
        const float extent=std::max(std::abs(dot(p,r)),std::abs(dot(p,u)));
        distance=std::max(distance,extent*scale/tangent-dot(p,f));
        near_depth=std::min(near_depth,dot(p,f));
    }
    if (first || !std::isfinite(distance) || !(distance+near_depth>0))
        throw std::invalid_argument("model cannot be framed");
    const auto origin=center-f*distance;
    for (auto value:origin)
        if (!std::isfinite(value)) throw std::invalid_argument("camera origin exceeds numeric range");
    return {origin,f,r*tangent,u*tangent};
}

float opacity(const Hit& hit) {
    if (hit.mesh->surface != Surface::Transparent) return 1;
    return sat(hit.corner(0).color[3]*(1-hit.u-hit.v)+hit.corner(1).color[3]*hit.u+hit.corner(2).color[3]*hit.v);
}

// Backface culling and transparent continuation, bounded by the reference transparency depth.
constexpr unsigned layers=8;
float visibility(const Scene& scene, Vec3 p, Vec3 dir) {
    float weight=1;
    for (unsigned i=0;i<layers;++i) {
        auto hit=scene.trace(p,dir);
        if (!hit) return weight;
        if (dot(hit.normal,dir)<0) {
            weight*=1-opacity(hit);
            if (weight==0) return 0;
        }
        p=offset(p+dir*hit.distance,dir);
    }
    return 0;
}

float fresnel(float cosine) {
    float x=1-sat(cosine);
    return .04f+.96f*x*x*x*x*x;
}

// GGX dielectric lobe with correlated Smith masking, including the projected light factor.
float highlight(Vec3 n,Vec3 view, Vec3 light, float nv, float nl, float roughness) {
    auto half=unit(view+light);
    float nh=sat(dot(n,half));
    float a2=roughness*roughness;
    a2*=a2;
    float d=nh*nh*(a2-1)+1;
    float distribution=a2/(std::numbers::pi_v<float>*d*d);
    auto g=[a2](float x){return std::sqrt(x*x*(1-a2)+a2);};
    return distribution*fresnel(dot(view,half))*.5f*nl/(nl*g(nv)+nv*g(nl));
}

Vec3 shade(const Scene& scene, const Rig& rig, const Hit& hit, Vec3 p, Vec3 view, std::uint64_t key) {
    const auto albedo=hit.interpolate([](const Vertex& v){return rgb(v.color);});
    Vec3 n=unit(hit.interpolate([](const Vertex& v){return v.normal;}));
    if (!(dot(n,view)>0 && dot(n,hit.normal)>0)) n=hit.normal;
    const float nv=sat(dot(n,view));
    const auto from=offset(p,hit.normal);
    const bool glass=hit.mesh->surface==Surface::Transparent;
    Vec3 radiance=glass?Vec3{}:hit.interpolate([](const Vertex& v){return v.glow;})*6;
    const auto& style=rig.style;
    const float world=.192105f*style.ambient;
    if(style.fill) radiance=radiance+albedo*(style.fill*nv);
    const Vec3 env=diffuse(n,key);
    const auto ao=dot(env,hit.normal)>0?visibility(scene,from,env):0.f;
    radiance=radiance+albedo*(world*std::lerp(1.f,ao,style.occlusion));
    // LU NativeFresnel multiplies the base color independently of direct specular.
    const float rim=.8f*(.1f+.9f*std::pow(1.f-nv,3.5f));
    radiance=radiance+albedo*rim;
    for (const auto& sun:rig.suns) {
        key=mix64(key);
        const auto light=around(sun.direction,1-(1-sun.min_cos)*random01(key),random01(key^1));
        const float nl=sat(dot(n,light));
        if (nl<=0 || dot(hit.normal,light)<=0) continue;
        const float visible=std::lerp(1.f,visibility(scene,from,light),style.shadows);
        if (visible==0) continue;
        const auto spec=highlight(n,view,light,nv,nl,style.roughness)*style.specular;
        radiance=radiance+(albedo*(nl/std::numbers::pi_v<float>)+Vec3{spec,spec,spec})*sun.energy*visible;
    }
    return radiance;
}

struct Pixel { Vec3 rgb{}; float alpha{}; };
Pixel sample(const Scene& scene,const Rig& rig,Vec3 p,Vec3 dir,std::uint64_t key) {
    Pixel result;
    for (unsigned i=0;i<layers;++i) {
        auto hit=scene.trace(p,dir);
        if (!hit) break;
        p=p+dir*hit.distance;
        if (dot(hit.normal,dir)<0) {
            const float weight=(1-result.alpha)*opacity(hit);
            if (weight>0) result.rgb=result.rgb+shade(scene,rig,hit,p,dir*(-1),key+i)*weight;
            result.alpha+=weight;
            if (result.alpha>=1) break;
        }
        p=offset(p,dir);
    }
    return result;
}
} // namespace

static std::vector<std::uint8_t> beauty(const Lod& lod, const Settings& settings, const Rig& rig,
        unsigned resolution,unsigned samples,float framing_scale,const Frame& frame_data) {
    if (!resolution || resolution>4096 || !samples || samples>1024 ||
        !std::isfinite(framing_scale) || framing_scale<1)
        throw std::invalid_argument("icon requires resolution 1..4096, samples 1..1024 and framing scale >= 1");
    check_cancel(settings);
    const Scene scene(lod,settings,Scene::Mode::IncludeTransparent);
    std::vector<std::uint8_t> rgba(4ull*resolution*resolution);
    const auto byte=[](float x){return static_cast<std::uint8_t>(std::lround(sat(x)*255));};
    parallel_for(resolution,settings,[&](std::size_t y){
        for (unsigned x=0;x<resolution;++x) {
            check_cancel(settings);
            const auto pixel=y*resolution+x;
            auto key=mix64(settings.seed^pixel);
            Pixel sum;
            for (unsigned s=0;s<samples;++s) {
                // Cranley-Patterson rotation of a two-dimensional low discrepancy sequence.
                const float dx=samples==1?.5f:std::fmod(random01(key)+s*.754877666f,1.f);
                const float dy=samples==1?.5f:std::fmod(random01(key^1)+s*.569840296f,1.f);
                const float h=2*(float(x)+dx)/resolution-1;
                const float v=1-2*(float(y)+dy)/resolution;
                const auto& style=rig.style;
                const auto dir=unit(frame_data.forward+frame_data.right*((h-2*style.shift_x)/style.zoom)
                                    +frame_data.up*((v-2*style.shift_y)/style.zoom));
                auto ray=sample(scene,rig,frame_data.origin,dir,mix64(key+s));
                sum.alpha+=ray.alpha;
                sum.rgb=sum.rgb+ray.rgb;
            }
            if (sum.alpha>0) {
                for(int i=0;i<3;++i) {
                    auto channel=srgb(sum.rgb[i]/sum.alpha*rig.style.exposure);
                    if(rig.style.contrast!=1) channel=(channel-.5f)*rig.style.contrast+.5f;
                    rgba[4*pixel+i]=byte(channel);
                }
                rgba[4*pixel+3]=byte(sum.alpha/samples);
            }
        }
    });
    return rgba;
}
std::vector<std::uint8_t> render(const Lod& lod,const Settings& settings,std::string_view preset,
        unsigned resolution,unsigned samples,float framing_scale,const CameraOverride* camera) {
    auto rig=rig_for(preset);
    const auto& style=rig.style=settings.icon;
    auto& key=rig.suns.front();
    if(length(style.sun_direction)>.99f) key.direction=unit(style.sun_direction);
    if(style.sun_radius!=12) key.min_cos=std::cos(style.sun_radius*std::numbers::pi_v<float>/180.f);
    key.energy=key.energy*style.sun_strength;
    const auto view=frame(lod,camera?*camera:rig.camera,framing_scale);
    return beauty(lod,settings,rig,resolution,samples,framing_scale,view);
}

std::vector<std::uint8_t> render_comparison(const Lod& original,const Lod& processed,
        const Settings& settings,std::string_view preset,unsigned samples,float framing_scale,
        const CameraOverride* camera,std::string_view bake_label) {
    const auto rig=rig_for(preset);
    const auto view=frame(original,camera?*camera:rig.camera,framing_scale);
    auto final=beauty(processed,settings,rig,512,samples,framing_scale,view);
    return comparison_sheet(original,processed,view,settings,final,bake_label);
}
} // namespace cop2
