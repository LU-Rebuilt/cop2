#include "pet.h"
#include "lego/brick_assembly/connectivity.h"
#include <set>
#include <stdexcept>

namespace cop2 {

bool connect_pet(Pet& pet,const lu::assets::LxfmlFile& file,int upper,int lower,
                 std::span<const uint8_t> database,const lu::brick::Limits& limits,std::string& reason) {
    using namespace lu::assets;
    auto reject=[&](std::string why) {reason=std::move(why);return false;};
    BrickGraph graph;
    try {
        graph=brick_graph(file,[&](int design) {
            auto xml=brick_definition(database,design,limits.max_input_bytes);
            return brick_connectors(xml);
        },{limits.max_vertices,limits.max_vertices,limits.cancel});
    } catch(const std::runtime_error& error) {
        if(limits.cancel.stop_requested()) throw;
        return reject(std::string("cannot infer attachments: ")+error.what());
    }

    return assign_pet_branches(pet,graph,upper,lower,reason);
}

bool assign_pet_branches(Pet& pet,const lu::assets::BrickGraph& graph,int upper,int lower,std::string& reason) {
    using namespace lu::assets;
    auto reject=[&](std::string why) {reason=std::move(why);return false;};
    std::map<int,std::set<int>> edges;
    for(int id:graph.parts) edges.try_emplace(id);
    pet.bone={{upper,0},{lower,0}};
    std::set<int> occupied;
    for(const auto& edge:graph.edges) {
        if(edge.kind!=ConnectionKind::Attachment) continue;
        auto* bar=&graph.sites[edge.first];
        auto* clip=&graph.sites[edge.second];
        if(clip->part==upper || clip->part==lower) std::swap(bar,clip);
        const auto& site=bar->site;
        // LU can attach a stud to the receiver at a bar tip without
        // overlapping the bar. Only fields at a pet socket define a branch.
        const bool shaft=site.family==ConnectorFamily::Axel && site.type==7 && clip->site.type==6;
        const bool receiver=site.family==ConnectorFamily::Field && site.type==22 && clip->site.type==23;
        int slot=0;
        if((bar->part==upper || bar->part==lower) && (shaft || receiver)) {
            BrickVector anchor{};
            for(int i=0;i<3;++i) {
                float offset=site.position[i]-pet.frame[9+i];
                if(shaft) offset+=site.axis[i]*site.length*.5f;
                for(int j=0;j<3;++j) anchor[j]+=pet.frame[j*3+i]*offset;
            }
            slot=pet_socket(anchor);
            if(shaft && !slot) return reject("ambiguous chassis attachment");
        }
        if(!slot) {
            edges.at(bar->part).insert(clip->part);
            edges.at(clip->part).insert(bar->part);
            continue;
        }
        if(!occupied.insert(slot).second || !pet.bone.emplace(clip->part,slot).second)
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
