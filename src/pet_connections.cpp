#include "pet.h"
#include "common/xml/xml_doc.h"
#include "lego/lxfml/lxf_archive.h"
#include "lego/lxfml/lxfml_reader.h"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <sstream>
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

struct Connector {
    int type;
    Vec3 position,axis;
    float length;
    int part=-1;
};

std::vector<Connector> connectors(std::span<const uint8_t> xml) {
    std::vector<Connector> out;
    auto doc=lu::assets::xml_parse(xml);
    auto group=doc.root()?doc.root()->child("Connectivity"):nullptr;
    if(!group) return out;
    for(auto c:group->elements()) {
        if(c->name!="Axel" && c->name!="Custom2DField") continue;
        auto number=[&](const char* key){return std::stof(c->attr_value(key).value_or("0"));};
        int type=std::stoi(c->attr_value("type").value_or("-1"));
        Vec3 a{number("ax"),number("ay"),number("az")},p{number("tx"),number("ty"),number("tz")};
        float angle=number("angle")*std::numbers::pi_v<float>/180;
        auto rotate=[&](Vec3 v) {
            Vec3 r{};
            for(int i=0;i<3;++i) {
                int j=(i+1)%3,k=(i+2)%3;
                r[i]=std::cos(angle)*v[i]+std::sin(angle)*(a[j]*v[k]-a[k]*v[j])
                    +(1-std::cos(angle))*dot(a,v)*a[i];
            }
            return r;
        };
        auto axis=rotate({0,1,0});
        if(c->name=="Axel") {
            if(type==6 || type==7) out.push_back({type,p,axis,number("length")});
            continue;
        }
        // The client stores the stud and receiver fields on a half-stud grid.
        int width=std::stoi(c->attr_value("width").value_or("0"))+1;
        if(width<=0) continue;
        std::istringstream cells(c->text());
        std::string cell;
        for(int i=0;std::getline(cells,cell,',');++i) {
            int code;
            if(!(std::istringstream(cell)>>code)) continue;
            bool stud=type==23 && code>=0 && code<=3;
            bool receiver=type==22 && (code==5 || code==7 || code==9 || code==15 || code==17);
            if(stud || receiver)
                out.push_back({type,add(p,rotate({.4f*(i%width),0,.4f*(i/width)})),axis,0});
        }
    }
    return out;
}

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
                it->second=connectors(lu::assets::read_brick_archive_entry(database,name,limits.max_input_bytes));
            } catch(const std::runtime_error& e) {
                return reject("cannot infer attachments from "+name+": "+e.what());
            }
        }
        if(it->second.size()>remaining) return reject("pet connector limit exceeded");
        remaining-=it->second.size();
        const auto& t=part.bones.front().transform;
        auto local=[&](Vec3 v,bool point) {
            Vec3 d{},r{};
            for(int i=0;i<3;++i) {
                if(point) d[i]=t[9+i]-frame[9+i];
                for(int j=0;j<3;++j) d[i]+=t[j*3+i]*v[j];
            }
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
