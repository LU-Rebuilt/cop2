#pragma once
#include "cop2/job.h"

namespace lu::assets { struct LxfmlFile; struct BrickGraph; }

namespace cop2 {
// The goat palette pairs each shoulder/hip with the following elbow/knee.
constexpr unsigned pet_vertex_bone(unsigned bone,float y,float joint_y,bool bend) {
    const bool limb=bone==2 || bone==4 || bone==7 || bone==9;
    return bend && limb && y<joint_y ? bone+1 : bone;
}
struct Pet {
    std::map<int,unsigned> bone;
    std::array<float,12> frame{};
    lu::brick::Vec3 place(lu::brick::Vec3 p,bool point) const;
    PetMeasurements measure(const lu::brick::Lod&) const;
    void align(lu::brick::Model&) const;
    lu::brick::NifResult skin(const lu::brick::Lod&,const std::filesystem::path&,bool embed_idle,bool bend_knees) const;
};
std::optional<Pet> recognize_pet(std::span<const uint8_t>,std::string& reason,const Request&);
bool connect_pet(Pet&,const lu::assets::LxfmlFile&,int upper,int lower,
                 std::span<const uint8_t> database,const lu::brick::Limits&,std::string& reason);
int pet_socket(lu::brick::Vec3 p);
bool assign_pet_branches(Pet&,const lu::assets::BrickGraph&,int upper,int lower,std::string& reason);
std::vector<uint8_t> pet_header(const std::filesystem::path&,std::string);
std::vector<uint8_t> pet_kfm(const std::filesystem::path&,const std::string&);
}
