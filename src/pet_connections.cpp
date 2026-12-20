#include "pet.h"
#include "lego/brick_assembly/brick_definition.h"
#include "lego/lxfml/lxfml_reader.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace cop2 {
namespace {
using lu::brick::Vec3;
Vec3 add(Vec3 a,Vec3 b,float scale=1) {
    for(int i=0;i<3;++i) a[i]+=b[i]*scale;
    return a;
}
float dot(Vec3 a,Vec3 b) { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
constexpr float tolerance=.02f;
bool close(Vec3 a,Vec3 b) {
    auto d=add(a,b,-1);
    return dot(d,d)<tolerance*tolerance;
}

struct Connector : lu::assets::BrickConnector {
    int part=-1;
};

bool engages(const Connector& clip,const Connector& bar) {
    float sign=dot(clip.axis,bar.axis)>0?1.f:-1.f;
    if(!close(clip.axis,add({},bar.axis,sign))) return false;
    float start=dot(add(clip.position,bar.position,-1),bar.axis);
    if(!close(clip.position,add(bar.position,bar.axis,start))) return false;
    float end=start+sign*clip.length;
    return std::min(bar.length,std::max(start,end))-std::max(0.f,std::min(start,end))>tolerance;
}
}

bool connect_pet(Pet& pet,const lu::assets::LxfmlFile& file,int upper,int lower,
                 std::span<const uint8_t> database,const lu::brick::Limits& limits,std::string& reason) {
    auto reject=[&](std::string why) {reason=std::move(why);return false;};
    std::map<int,std::vector<Connector>> designs;
    std::map<int,std::set<int>> edges;
    std::vector<Connector> studs,receivers,clips,bars;
    size_t remaining=limits.max_vertices;
    const auto& frame=pet.frame;
    for(auto& brick:file.bricks) for(auto& part:brick.parts) {
        if(limits.cancel.stop_requested()) throw std::runtime_error("canceled");
        if(!edges.try_emplace(part.ref_id).second || part.bones.size()!=1 || !part.bones.front().has_transformation)
            return reject("expected distinct rigid parts with transforms");
        auto [it,fresh]=designs.try_emplace(part.design_id);
        if(fresh) {
            auto name="Primitives/"+std::to_string(part.design_id)+".xml";
            try {
                auto xmlBytes=lu::assets::brick_definition(database,part.design_id,limits.max_input_bytes);
                for(auto site:lu::assets::brick_connectors(xmlBytes)) it->second.push_back({site});
            } catch(const std::runtime_error& e) {
                return reject("cannot infer attachments from "+name+": "+e.what());
            }
        }
        if(it->second.size()>remaining) return reject("pet connector limit exceeded");
        remaining-=it->second.size();
        auto t=lu::assets::bone_transform(part.bones.front());
        auto local=[&](Vec3 v,bool point) {
            Vec3 d=point?t.point(v):t.direction(v),r{};
            if(point) for(int i=0;i<3;++i) d[i]-=frame[9+i];
            for(int i=0;i<3;++i) for(int j=0;j<3;++j) r[i]+=frame[i*3+j]*d[j];
            return r;
        };
        for(auto c:it->second) {
            c.part=part.ref_id;
            c.position=local(c.position,true);
            c.axis=local(c.axis,false);
            (c.type==23?studs:c.type==22?receivers:c.type==6?clips:bars).push_back(c);
        }
    }
    // Bound pair tests on arbitrary builds that happen to contain a chassis.
    auto budget=limits.max_vertices;
    auto reserve=[&](size_t a,size_t b) {
        if(a && b>budget/a) return false;
        budget-=a*b;
        return true;
    };
    if(!reserve(clips.size(),bars.size()) || !reserve(studs.size(),receivers.size()))
        return reject("pet connectivity work limit exceeded");
    auto link=[&](int a,int b){edges[a].insert(b);edges[b].insert(a);};
    for(auto& s:studs) for(auto& r:receivers)
        if(s.part!=r.part && close(s.position,r.position) && close(s.axis,r.axis)) link(s.part,r.part);

    // Cut the six chassis hinges. Each remaining connected component must
    // belong to exactly one role, including the torso and its decorations.
    pet.bone={{upper,0},{lower,0}};
    std::set<int> occupied;
    for(auto& b:bars) for(auto& c:clips) {
        if(b.part==c.part || !engages(c,b)) continue;
        if(b.part!=upper && b.part!=lower) {
            link(b.part,c.part);
            continue;
        }
        int slot=pet_socket(add(b.position,b.axis,b.length*.5f));
        if(!slot || !occupied.insert(slot).second || !pet.bone.emplace(c.part,slot).second)
            return reject("ambiguous chassis attachment");
    }
    for(int limb:{2,4,7,9}) if(!occupied.contains(limb)) return reject("missing limb attachment");
    std::vector<std::pair<int,unsigned>> pending(pet.bone.begin(),pet.bone.end());
    while(!pending.empty()) {
        auto [id,role]=pending.back();
        pending.pop_back();
        for(auto next:edges.at(id)) {
            auto [it,fresh]=pet.bone.emplace(next,role);
            if(fresh) pending.emplace_back(next,role);
            else if(it->second!=role) return reject("connected across pet branches");
        }
    }
    for(auto& [id,_]:edges) if(!pet.bone.contains(id)) return reject("unconnected pet part "+std::to_string(id));
    return true;
}
}
