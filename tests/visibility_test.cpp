#include "cop2/visibility.h"
#include "trace.h"
#include "exterior.h"
#include <iostream>
using namespace cop2;

void require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
int main() try {
    Settings single;
    single.threads=1;
    {
        Lod underside(1);
        underside[0].vertices={{{0,0,0}},{{1,0,0}},{{0,0,1}}};
        underside[0].indices={0,1,2};
        Mask mask;
        mask.hidden={{1}};
        mask.removed=1;
        Visibility floor;
        floor.ground=0;
        protect_exterior(underside,mask,single,floor);
        require(mask.removed==1 && mask.hidden[0][0],"exterior guard respects ground");
        protect_exterior(underside,mask,single,{});
        require(!mask.removed && mask.restored==1 && !mask.hidden[0][0],"restore exposed underside");
    }
    for(float bottom:{-9.f,0.f,7.f}) for(float mirror:{1.f,-1.f}) {
        lu::brick::Model asset;
        auto& base=asset.lods[0].emplace_back();
        base.vertices={{{0,bottom,0}},{{mirror,bottom,0}},{{0,bottom,1}},{{0,bottom-5,0}}};
        base.indices={0,1,2,0,2,1};
        if(mirror<0) std::swap_ranges(base.indices.begin(),base.indices.begin()+3,base.indices.begin()+3);
        asset.lods[1]=asset.lods[0];
        asset.lods[1][0].vertices[0].position[1]-=2;
        Visibility ground;
        ground.ground=ground_height(asset);
        require(*ground.ground==bottom,"transformed LOD0 minimum");
        auto faces=asset.lods[0];
        require(classify(faces,{},single).removed==0,"disabled ground");
        auto solid=classify(faces,{},single,ground);
        require(solid.hidden[0]==std::vector<std::uint8_t>{1,0},"contact and upward escape");
        ground.protected_spaces={{{-2,bottom+.0001f,-2},{2,bottom+.0009f,2}}};
        for(auto& v:faces[0].vertices) v.position[1]+=.001f;
        require(!classify(faces,{},single,ground).removed,"visible gap above ground");
        ground.protected_spaces.clear();
        require(classify(faces,{},single,ground).hidden==solid.hidden,"elevated downward rays");
        Lod slab(1);
        slab[0].vertices={{{-100,bottom,-100}},{{100,bottom,-100}},{{100,bottom,100}},{{-100,bottom,100}}};
        slab[0].indices={0,1,2,0,2,3};
        Visibility direct;
        direct.bounces=0;
        require(classify(faces,slab,single,direct).hidden==solid.hidden,"absorbing slab reference");
    }
    Lod targets(1), walls(1);
    auto& m=targets[0];
    m.vertices={{{-.5f,0,-.5f}},{{0,0,.5f}},{{.5f,0,-.5f}},{{2,0,0}}};
    m.indices={0,1,2,0,1,3};
    auto& w=walls[0];
    for(int i=0;i<8;++i) w.vertices.push_back({{i&1?1.f:-1.f,i&2?1.f:-1.f,i&4?1.f:-1.f}});
    w.indices={0,1,2,1,3,2,4,5,6,5,7,6,0,2,4,4,2,6,1,3,5,3,5,7,2,3,6,3,6,7};
    Settings s;
    s.threads=1;
    Visibility v;
    v.bounces=0;
    v.density=32;
    auto primary=classify(targets,walls,s,v);
    require(primary.removed==1 && primary.hidden[0][0],"primary enclosed and tip");
    v.bounces=4;
    require(!classify(targets,walls,s,v).removed,"bounce out bottom");
    // Close the bottom with a larger plate below the walls. Rays must
    // bounce off the ceiling, travel down the shaft, then exit sideways.
    auto bend=walls;
    auto& floor=bend.emplace_back();
    floor.vertices={{{-4,-1.5f,-4}},{{4,-1.5f,-4}},{{4,-1.5f,4}},{{-4,-1.5f,4}}};
    floor.indices={0,1,2,2,3,0};
    require(!classify(targets,bend,s,v).removed,"bent passage");
    for(auto& vertex:floor.vertices) vertex.position[1]=-1.025f;
    auto slit=v;
    slit.paths=256;
    slit.bounces=8;
    require(!classify(targets,bend,s,slit).removed,"narrow slit");
    v.ground=-1;
    require(classify(targets,walls,s,v).removed==1,"ground");
    v.ground.reset();
    w.indices.insert(w.indices.end(),{0,1,4,1,4,5});
    auto full=classify(targets,walls,s,v);
    require(full.removed==1 && full.points>=17 && full.rays>=16*8*5,"closed shell or density");
    s.threads=std::min(2u,std::max(1u,std::thread::hardware_concurrency()));
    auto repeated=targets;
    repeated.resize(10,m);
    for(auto& row:classify(repeated,walls,s,v).hidden) require(row==full.hidden.front(),"mask");
    v.protected_spaces={{{-2,1.01f,-2},{2,2,2}}};
    require(classify(targets,walls,s,v).removed==1,"box behind ceiling");
    v.protected_spaces={{{-1,.1f,-1},{1,.9f,1}}};
    require(!classify(targets,walls,s,v).removed,"visible interior");
    v.protected_spaces.clear();
    w.surface=Surface::Transparent;
    require(!classify(targets,walls,s,v).removed,"transparent blocker");
    w.surface=Surface::Plastic;
    m.surface=Surface::Transparent;
    require(!classify(targets,walls,s,v).points,"transparent target");
    filter(targets,full);
    require(m.indices.size()==3 && m.vertices.size()==3 && m.vertices.back().position[0]==2,"remap");
} catch(const std::exception& e) {std::cerr<<e.what();return 1;}
