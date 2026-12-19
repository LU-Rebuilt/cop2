#include "cop2/render.h"
#include <algorithm>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <thread>

namespace {
void require(bool ok, const char* reason) {
    if (!ok) throw std::runtime_error(reason);
}
template<class Fn> void rejects(Fn fn) {
    try { fn(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("expected invalid render parameters to be rejected");
}
}

int main() try {
    using namespace lu::brick;
    using cop2::render;

    // A 2:1 card with zero alpha in the opaque vertex channel.
    Lod lod(1);
    auto& card=lod.front();
    for (Vec3 p:{Vec3{-2,-1,0},Vec3{2,-1,0},Vec3{2,1,0},Vec3{-2,1,0}})
        card.vertices.push_back({p,{0,0,1},{.5f,.2f,.1f,0}});
    card.indices={0,1,2,0,2,3};
    cop2::Settings settings;
    settings.threads=1;
    cop2::CameraOverride camera{{0,0,-1},{0,1,0},50};
    {
        Lod box(1);
        auto& cube=box[0];
        for(int k=0;k<8;++k)
            cube.vertices.push_back({{k&1?1.f:-1.f,k&2?1.f:-1.f,k&4?1.f:-1.f},{0,0,1},{1,1,1,0}});
        cube.indices={0,2,1,1,2,3,4,5,6,5,7,6,0,1,4,1,5,4,2,6,3,3,6,7,
                      0,4,2,2,4,6,1,3,5,3,7,5};
        auto original=box;
        auto& interior=original.emplace_back();
        interior.vertices={{{-.6f,.3f,0}},{{.6f,.3f,0}},{{0,-.3f,0}}};
        interior.indices={0,1,2};
        auto sheet=cop2::render_comparison(original,box,settings,"BrickBuild",1,1.25f,&camera);
        require(sheet.size()==1536*512*4,"sheet size");
        int visible=0;
        for(int y=170;y<230;++y) for(int x=245;x<265;++x) {
            auto i=(y*1536+x)*4;
            if(sheet[i]>sheet[i+1] && sheet[i+1]>sheet[i+2]) ++visible;
            require(!sheet[i+512*4],"processed box should be black between edges");
        }
        require(visible>=20,"enclosed triangle must show through closed box");
        auto reference=render(box,settings,"BrickBuild",512,1,1.25f,&camera);
        for(int y=40;y<512;++y)
            require(std::equal(reference.begin()+y*2048,reference.begin()+(y+1)*2048,
                      sheet.begin()+4*(1536*y+1024)),"beauty projection or lighting mismatch");
    }
    auto front=[&] { return render(lod,settings,"BrickBuild",32,16,1.25f,&camera); };
    auto rgba=front();
    constexpr auto center=4*(32*16+16);
    require(rgba.size()==32*32*4 && rgba[center+3]==255,"opaque coverage");
    require(rgba[center]>rgba[center+1] && rgba[center+1]>rgba[center+2],"lit RGB");
    require(rgba[4*(32*9+16)+3]>0 && rgba[4*(32*9+16)+3]<255,"antialiased edge");
    require(rgba[4*(32*8+16)+3]==0 && rgba[4*(32*16+2)+3]==0,"framing margin");
    const auto bench=render(lod,settings,"brickbuild",32,8);
    if (std::thread::hardware_concurrency()>=2) settings.threads=2;
    require(rgba==front(),"thread determinism");
    require(bench==render(lod,settings,"Car",32,8),"shared camera and sun");
    require(bench!=render(lod,settings,"Rocket",32,8),"distinct Rocket preset");
    const auto rocket=cop2::modular_rocket_camera();
    require(rocket.up[1]<0 && rocket.forward[2]*rocket.up[0]-rocket.forward[0]*rocket.up[2]>0,
            "modular rocket nose must project down-right");

    // Face away from the sun. A grazing red surface gets a colored rim even in shadow.
    auto grazing=lod;
    for(auto& v:grazing[0].vertices) {
        v.normal={0,-.98f,.2f};
        v.color={1,0,0,0};
    }
    auto rim=render(grazing,settings,"BrickBuild",32,16,1.25f,&camera);
    require(rim[center]>150 && !rim[center+1] && !rim[center+2],"colored Fresnel in shadow");
    // A black surface with an unobstructed mirror direction has no white environment term.
    for(auto& v:grazing[0].vertices) {
        v.position={v.position[0],0,v.position[1]};
        v.normal={0,-1,0};
        v.color={0,0,0,0};
    }
    cop2::CameraOverride below{{0,1,0},{0,0,1},50};
    auto black=render(grazing,settings,"BrickBuild",32,16,1.25f,&below);
    require(black[center+3]==255 && !black[center] && !black[center+1] && !black[center+2],
            "no ambient reflection");

    for (auto& v:card.vertices) v.glow={0,0,.25f};
    require(front()[center+2]==255,"emission strength");
    card.surface=Surface::Transparent;
    for (auto& v:card.vertices) v.color[3]=.5f;
    auto glass=front();
    require(glass[center+3]==128 && glass[center+2]<255,"transparent Lit alpha and no emission");
    require(glass[center]==rgba[center],"straight RGB");
    std::reverse(card.indices.begin(),card.indices.end());
    auto back=front();
    require(std::all_of(back.begin(),back.end(),[](auto v){return !v;}),"backface culling");

    rejects([&]{ render(lod,settings,"Item"); });
    rejects([&]{ render(lod,settings,"car",0); });
    rejects([&]{ render(lod,settings,"car",4097); });
    rejects([&]{ render(lod,settings,"car",32,0); });
    rejects([&]{ render(lod,settings,"car",32,1025); });
    rejects([&]{ render(lod,settings,"car",32,8,std::numeric_limits<float>::infinity()); });
    rejects([&]{ render({},settings); });
    camera.lens_mm=0;
    rejects(front);
    camera.lens_mm=50;
    camera.up=camera.forward;
    rejects(front);
    std::stop_source cancel;
    settings.cancel=cancel.get_token();
    cancel.request_stop();
    try { render(lod,settings); }
    catch (const std::runtime_error&) { return 0; }
    throw std::runtime_error("cancellation ignored");
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
