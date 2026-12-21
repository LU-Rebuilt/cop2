#include "pet.h"
#include "lego/lxfml/lxfml_reader.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <zlib.h>

namespace cop2 {
using namespace lu::brick;
namespace {
using Bytes=std::vector<uint8_t>;
using lu::assets::LxfmlRigid;
using lu::assets::lxfml_parse;
Vec3 local(const float* t,Vec3 v,bool point=true) {
    if(point) for(int i=0;i<3;++i) v[i]-=t[9+i];
    Vec3 r{};
    for(int i=0;i<3;++i) for(int j=0;j<3;++j) r[i]+=v[j]*t[i*3+j];
    return r;
}
bool near(Vec3 v,Vec3 goal) {
    float d=0;
    for(int i=0;i<3;++i) d+=std::pow(v[i]-goal[i],2.f);
    return d<.02f*.02f;
}
}
// Indices in the client rig palette. Left is +X in the upper bar frame.
int pet_socket(Vec3 p) {
    auto [x,y,z]=p;
    bool front=z>0;
    if(std::hypot(y-(front?.248f:-.072f),z-(front?.8f:-.8f))>.002f) return 0;
    if(x>=-.402f && x<=-.048f) return front?4:9;
    if(x>=.168f && x<=.632f) return front?1:6;
    if(x>=.848f && x<=1.202f) return front?2:7;
    return 0;
}
std::optional<Pet> recognize_pet(std::span<const uint8_t> xml,std::string& reason,const Request& request) {
    auto reject=[&](std::string why)->std::optional<Pet> {
        reason=std::move(why);
        return std::nullopt;
    };
    auto file=lxfml_parse(xml);
    std::vector<const lu::assets::LxfmlPart*> bars;
    for(auto& b:file.bricks) for(auto& p:b.parts)
        if(p.design_id==2540 && p.bones.size()==1 && p.bones.front().has_transformation)
            bars.push_back(&p);
    if(bars.size()>256) return reject("too many bars");
    Pet pet;
    const lu::assets::LxfmlPart *upper=nullptr,*lower=nullptr;
    for(auto u:bars) for(auto l:bars) {
        auto t=u->bones.front().transform, s=l->bones.front().transform;
        if(!near(local(t,{s[9],s[10],s[11]}),{.8f,-.32f,0}) ||
           !near(local(t,{s[0],s[1],s[2]},false),{-1,0,0}) ||
           !near(local(t,{s[3],s[4],s[5]},false),{0,1,0}) ||
           !near(local(t,{s[6],s[7],s[8]},false),{0,0,-1})) continue;
        if(upper) return reject("multiple chassis");
        upper=u;
        lower=l;
        std::copy_n(t,12,pet.frame.begin());
    }
    if(!upper) return reject("no opposed 2540 chassis");

    // Brick mode can collapse any number of branches into the torso. In that
    // case rebuild the entire graph, never combining it with partial joints.
    auto infer=[&]()->std::optional<Pet> {
        if(request.client.empty()) return reject("incomplete joints, supply a client to infer attachments");
        auto db=read_brick_database(request.client,request.limits);
        pet.bone.clear();
        if(!connect_pet(pet,file,upper->ref_id,lower->ref_id,db,request.limits,reason)) return {};
        return pet;
    };
    std::map<int,int> owner;
    std::map<int,const LxfmlRigid*> groups;
    for(auto& system:file.rigid_systems) for(auto& r:system.rigids) {
        if(!groups.emplace(r.ref_id,&r).second) return reject("duplicate rigid group ID");
        for(int b:r.bone_refs) if(!owner.emplace(b,r.ref_id).second) return reject("bone belongs to multiple rigid groups");
    }
    auto a0=owner.find(upper->bones.front().ref_id),b0=owner.find(lower->bones.front().ref_id);
    if(a0==owner.end() || b0==owner.end() || a0->second!=b0->second) return infer();
    const int torso=a0->second;
    const auto& body=*groups.at(torso);
    if(!body.has_transformation) return reject("missing chassis transform");
    std::map<int,std::vector<int>> links;
    std::map<int,int> role{{torso,0}};
    std::set<int> occupied;
    for(auto& system:file.rigid_systems) for(auto& j:system.joints) {
        if(j.rigid_refs.size()!=2) return reject("joint needs two rigid references");
        auto a=&j.rigid_refs[0],b=&j.rigid_refs[1];
        if(b->rigid_ref==torso) std::swap(a,b);
        int i=a->rigid_ref,k=b->rigid_ref;
        if(!groups.contains(i)||!groups.contains(k)) return reject("unknown rigid group");
        if(i!=torso) {
            links[i].push_back(k);
            links[k].push_back(i);
            continue;
        }
        Vec3 p{};
        const auto t=body.transformation;
        Vec3 anchor=a->has_vec3_form?Vec3{a->t[0],a->t[1],a->t[2]}:Vec3{a->tx,a->ty,a->tz};
        for(int n=0;n<3;++n) p[n]=t[n+9]+t[n]*anchor[0]+t[n+3]*anchor[1]+t[n+6]*anchor[2];
        int slot=pet_socket(local(pet.frame.data(),p));
        if(slot && !occupied.insert(slot).second) return reject("duplicate attachment socket");
        if(!role.emplace(k,slot).second && role.at(k)!=slot) return reject("conflicting attachment roles");
    }
    for(int limb:{2,4,7,9}) if(!occupied.contains(limb)) return infer();
    std::vector<std::pair<int,int>> todo(role.begin(),role.end());
    while(!todo.empty()) {
        auto [id,r]=todo.back(); todo.pop_back();
        for(int k:links[id]) {
            if(role.emplace(k,r).second) todo.emplace_back(k,r);
            else if(role.at(k)!=r) return reject("pet branches share a rigid group");
        }
    }
    for(auto& b:file.bricks) for(auto& p:b.parts) {
        for(auto& bone:p.bones) {
            if(!owner.contains(bone.ref_id)||!role.contains(owner.at(bone.ref_id)))
                return reject("unconnected pet part "+std::to_string(p.ref_id));
            unsigned r=role.at(owner.at(bone.ref_id));
            if(!pet.bone.emplace(p.ref_id,r).second && pet.bone.at(p.ref_id)!=r)
                return reject("pet part spans multiple limbs");
        }
    }
    return pet;
}

// Stock bind frame derived from the cat's upper bar and neck pivot.
Vec3 Pet::place(Vec3 p,bool point) const {
    auto [x,y,z]=local(frame.data(),p,point);
    Vec3 v{x,.9809553f*y-.1942333f*z,.1942333f*y+.9809553f*z};
    if(point) {v[0]-=.4f;v[1]+=1.0975144f;v[2]-=.0268215f;}
    return v;
}

PetMeasurements Pet::measure(const Lod& lod) const {
    constexpr float stud=.8f;
    constexpr std::array<unsigned,4> limbs{2,4,7,9};
    PetMeasurements m;
    // place(p) = R p + t. The inverse of the rigid bind transform is
    // R transpose and -R transpose t. Keep it separate from icon framing.
    const auto t=place({},true);
    for(int axis=0;axis<3;++axis) {
        Vec3 unit{};
        unit[axis]=1;
        const auto column=place(unit,false);
        for(int i=0;i<3;++i) {
            m.rig_to_model[3*i+axis]=column[i];
            m.rig_to_model[9+axis]-=column[i]*t[i];
        }
    }
    m.foot_y_studs.fill(std::numeric_limits<float>::infinity());
    Vec3 lo{},hi{};
    bool first=true;
    for(const auto& mesh:lod) {
        const auto limb=std::find(limbs.begin(),limbs.end(),bone.at(mesh.part));
        for(const auto& v:mesh.vertices) {
            const auto p=place(v.position,true);
            if(first) { lo=hi=p; first=false; }
            for(int i=0;i<3;++i) {
                lo[i]=std::min(lo[i],p[i]);
                hi[i]=std::max(hi[i],p[i]);
            }
            if(limb!=limbs.end()) {
                auto& foot=m.foot_y_studs[limb-limbs.begin()];
                foot=std::min(foot,p[1]/stud);
            }
        }
    }
    for(int i=0;i<3;++i) m.size_studs[i]=(hi[i]-lo[i])/stud;
    return m;
}

std::string PetMeasurements::rejection() const {
    constexpr Vec3 limit{12,10,15};
    for(int i=0;i<3;++i)
        if(!(size_studs[i]<=limit[i])) return "pet exceeds 12 x 10 x 15 studs";
    for(float y:foot_y_studs) {
        if(!std::isfinite(y)) return "missing limb geometry";
        if(std::abs(y)>.2f) return "foot outside +/-0.2 studs of ground";
    }
    return {};
}

void Pet::align(Model& model) const {
    for(auto& lod:model.lods) for(auto& m:lod) {
        if(!bone.contains(m.part)) throw std::runtime_error("missing pet bone assignment");
        for(auto& v:m.vertices) {
            v.position=place(v.position,true);
            v.normal=place(v.normal,false);
        }
    }
}

namespace {
// The offsets and palette below apply only to the verified 1.10.64 client pair.
// Refuse other layouts before accessing a single block.
Bytes resource(std::filesystem::path client,const char* path,size_t size,uint32_t crc) {
    if(std::filesystem::is_directory(client/"res")) client/="res";
    std::ifstream f(client/path,std::ios::binary);
    Bytes data(size);
    if(!f.read(reinterpret_cast<char*>(data.data()),size)||f.peek()!=EOF||
       crc32_z(0,data.data(),size)!=crc)
        throw std::runtime_error(std::string("missing or incompatible 1.10.64 pet template: ")+path);
    return data;
}
struct Buffer:Bytes {
    template<class T> void put(T value) {
        auto p=reinterpret_cast<const uint8_t*>(&value);
        insert(end(),p,p+sizeof(T));
    }
    void word(size_t n) {put(uint16_t(n));}
    void byte(unsigned n) {put(uint8_t(n));}
    void bounds(const std::vector<Vec3>& points) {
        Vec3 center{};
        float radius=0;
        if(!points.empty()) {
            auto lo=points.front(),hi=lo;
            for(auto p:points) for(int i=0;i<3;++i) {
                lo[i]=std::min(lo[i],p[i]); hi[i]=std::max(hi[i],p[i]);
            }
            for(int i=0;i<3;++i) center[i]=(lo[i]+hi[i])*.5f;
            for(auto p:points) radius=std::max(radius,std::hypot(p[0]-center[0],p[1]-center[1],p[2]-center[2]));
        }
        put(center);put(radius+.00001f);
    }
};
}
NifResult Pet::skin(const Lod& lod,const std::filesystem::path& client,bool embed_idle,bool bend_knees) const {
    auto src=resource(client,"mesh/pets/quadruped/pq_goat.nif",214681,3052009713u);
    std::vector<Vec3> pos;
    Buffer normals,colors,indices,weights;
    constexpr unsigned palette=11;
    std::array<std::vector<Vec3>,palette> points;
    constexpr size_t skin=133073;
    std::array<std::array<float,13>,palette> binds;
    std::array<float,palette> pivot_y{};
    for(unsigned i=0;i<palette;++i) {
        auto& b=binds[i];
        std::memcpy(b.data(),src.data()+skin+57+70*i,sizeof(float)*b.size());
        // Invert the stock unit-scale skin transform to get the joint in bind space.
        pivot_y[i]=-(b[1]*b[9]+b[4]*b[10]+b[7]*b[11]);
    }
    for(auto& m:lod) {
        if(m.indices.empty()) continue;
        if(pos.size()+m.vertices.size()>65535 || indices.size()/2+m.indices.size()>3*65535)
            throw std::runtime_error("pet exceeds single skin partition limit");
        const unsigned upper=bone.at(m.part);
        const float joint=upper+1<palette ? pivot_y[upper+1] : 0.f;
        for(auto index:m.indices) indices.word(index+pos.size());
        for(auto& v:m.vertices) {
            pos.push_back(v.position);normals.put(v.normal);colors.put(v.color);
            const auto j=pet_vertex_bone(upper,v.position[1],joint,bend_knees);
            const auto& bind=binds[j];
            weights.put(uint32_t(j));
            Vec3 p{};
            for(int k=0;k<3;++k) {
                p[k]=bind[9+k];
                for(int i=0;i<3;++i) p[k]+=bind[k*3+i]*v.position[i];
            }
            points[j].push_back(p);
        }
    }
    const auto nv=pos.size(),nt=indices.size()/6;
    if(!nt) throw std::runtime_error("empty pet");
    Buffer shape,data,partition;
    shape.put(0u);shape.word(nv);shape.byte(0);shape.byte(0);shape.byte(1);
    for(auto p:pos) shape.put(p);
    shape.word(0);shape.byte(1);
    shape.insert(shape.end(),normals.begin(),normals.end());
    shape.bounds(pos);shape.byte(1);
    shape.insert(shape.end(),colors.begin(),colors.end());
    shape.word(0x4000);shape.put(-1);shape.word(nt);shape.put(uint32_t(nt*3));shape.byte(1);
    shape.insert(shape.end(),indices.begin(),indices.end());shape.word(0);
    data.insert(data.end(),src.begin()+skin,src.begin()+skin+57);
    for(unsigned j=0;j<palette;++j) {
        auto start=src.begin()+skin+57+j*70;
        data.insert(data.end(),start,start+52);
        data.bounds(points[j]); data.word(points[j].size());
    }
    partition.put(1u);partition.word(nv);partition.word(nt);partition.word(palette);
    partition.word(0);partition.word(4);
    for(unsigned i=0;i<palette;++i) partition.word(i);
    partition.byte(1);
    for(size_t i=0;i<nv;++i) partition.word(i);
    partition.byte(1);
    for(size_t i=0;i<nv;++i) partition.put(Color{1,0,0,0});
    partition.byte(1);partition.insert(partition.end(),indices.begin(),indices.end());
    partition.byte(1);partition.insert(partition.end(),weights.begin(),weights.end());
    // Update block sizes and splice in descending order to keep original offsets valid.
    auto replace=[&](unsigned block,size_t offset,size_t old,const Buffer& bytes) {
        uint32_t size=uint32_t(bytes.size());
        std::memcpy(src.data()+667+block*4,&size,4);
        src.erase(src.begin()+offset,src.begin()+offset+old);
        src.insert(src.begin()+offset,bytes.begin(),bytes.end());
    };
    if(embed_idle) {
        // Both layouts are fixed by the resource CRCs. Track pairs 3/4 through
        // 37/38 are the 18 shared bones, excluding accumulation and IK helpers.
        auto clip=resource(client,"animations/pets/quadrupeds/animations/pq_m_idle-01.kf",18130,3012041297u);
        auto offsets=[](const Bytes& bytes,size_t table,size_t start,size_t count) {
            std::vector<size_t> offsets{start};
            for(size_t i=0;i<count;++i) {
                uint32_t length;
                std::memcpy(&length,bytes.data()+table+4*i,4);
                offsets.push_back(offsets.back()+length);
            }
            return offsets;
        };
        const auto k=offsets(clip,246,806,50),n=offsets(src,667,1825,135);
        constexpr unsigned controllers[]={21,25,29,34,38,42,47,55,59,64,72,77,81,85,90,98,102,107};
        for(int i=17;i>=0;--i) {
            unsigned b=controllers[i], track=3+2*i;
            // Use the sequence's start/stop times and interpolator defaults,
            // preserving the NIF's target, interpolator and data references.
            std::memcpy(src.data()+n[b]+14,clip.data()+k[0]+12+24*28+16,8);
            std::memcpy(src.data()+n[b+1],clip.data()+k[track],32);
            Buffer keys;
            keys.insert(keys.end(),clip.begin()+k[track+1],clip.begin()+k[track+2]);
            replace(b+2,n[b+2],n[b+3]-n[b+2],keys);
        }
    }
    replace(19,133900,72918,partition);
    replace(18,skin,827,data);
    replace(16,2925,130088,shape);
    return {0,std::move(src),{1,0,0}};
}

Bytes pet_header(const std::filesystem::path& client,std::string stem) {
    // The stock cat and goat use identical sequence IDs. Match the CRLF header
    // used by Cat and the working lab pets. Never change the enum entries.
    auto raw=resource(client,"animations/pets/quadrupeds/pq_cat_anim.h",3200,1412318902u);
    std::string header(raw.begin(),raw.end());
    if(stem.empty()) throw std::invalid_argument("empty pet KFM stem");
    for(char& c:stem)
        if(!(c>='A' && c<='Z') && !(c>='a' && c<='z') && !(c>='0' && c<='9')) c='_';
    if(stem.front()>='0' && stem.front()<='9') stem.insert(0,"_");
    header.replace(header.find("pq_cat_Anim"),6,stem);
    for(char& c:stem) if(c>='a' && c<='z') c-='a'-'A';
    for(size_t i=0;(i=header.find("PQ_CAT_ANIM_H__",i))!=std::string::npos;i+=stem.size())
        header.replace(i,6,stem);
    return {header.begin(),header.end()};
}

Bytes pet_kfm(const std::filesystem::path& client,const std::string& name) {
    if(name.empty() || name.find_first_of("\\/:")!=std::string::npos || name.size()>240)
        throw std::runtime_error("expected pet NIF filename");
    auto raw=resource(client,"animations/pets/quadrupeds/pq_goat.kfm",45536,3857122466u);
    std::string k(raw.begin(),raw.end());
    // KFM is installed at animations/newcontent/pets/quadrupeds.
    auto paths=[&](std::string from,std::string to,int expected) {
        size_t start=0;
        while((start=k.find(from,start))!=std::string::npos) {
            uint32_t n;
            std::memcpy(&n,k.data()+start-4,4);
            n=uint32_t(n-from.size()+to.size());
            std::memcpy(k.data()+start-4,&n,4);
            k.replace(start,from.size(),to);
            start+=to.size(); --expected;
        }
        if(expected) throw std::runtime_error("unexpected KFM references");
    };
    // Match the stock KFM convention even for references outside this directory.
    paths(".\\animations\\",".\\..\\..\\..\\pets\\quadrupeds\\animations\\",73);
    paths(".\\..\\..\\..\\mesh\\pets\\quadruped\\pq_goat.nif",
          ".\\..\\..\\..\\..\\mesh\\newcontent\\pets\\quadruped\\"+name,1);
    return {k.begin(),k.end()};
}
}
