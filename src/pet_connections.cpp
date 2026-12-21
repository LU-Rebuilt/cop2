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

    std::map<int,std::set<int>> edges;
    for(int id:graph.parts) edges.try_emplace(id);
    pet.bone={{upper,0},{lower,0}};
    std::set<int> occupied;
    for(const auto& edge:graph.edges) {
        if(edge.kind!=ConnectionKind::Attachment) continue;
        auto* bar=&graph.sites[edge.first];
        auto* clip=&graph.sites[edge.second];
        if(bar->site.family==ConnectorFamily::Axel && bar->site.type==6) std::swap(bar,clip);
        // Only the two 2540 bars define pet sockets. All other attachments
        // stay within the branch, including internal joints.
        if(bar->site.family!=ConnectorFamily::Axel || bar->site.type!=7 || clip->site.type!=6 ||
           (bar->part!=upper && bar->part!=lower)) {
            edges.at(bar->part).insert(clip->part);
            edges.at(clip->part).insert(bar->part);
            continue;
        }
        const auto& site=bar->site;
        BrickVector midpoint{};
        for(int i=0;i<3;++i) {
            float offset=site.position[i]+site.axis[i]*site.length*.5f-pet.frame[9+i];
            for(int j=0;j<3;++j) midpoint[j]+=pet.frame[j*3+i]*offset;
        }
        int slot=pet_socket(midpoint);
        if(!slot || !occupied.insert(slot).second || !pet.bone.emplace(clip->part,slot).second)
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
