#pragma once
#include "cop2/job.h"

namespace lu::assets { struct LxfmlFile; }

namespace cop2 {
struct Pet {
    std::map<int,unsigned> bone;
    std::array<float,12> frame{};
    lu::brick::Vec3 place(lu::brick::Vec3 p,bool point) const;
    PetMeasurements measure(const lu::brick::Lod&) const;
    void align(lu::brick::Model&) const;
    lu::brick::NifResult skin(const lu::brick::Lod&,const std::filesystem::path&,bool embed_idle) const;
};
std::optional<Pet> recognize_pet(std::span<const uint8_t>,std::string& reason,const Request&);
bool connect_pet(Pet&,const lu::assets::LxfmlFile&,int upper,int lower,
                 std::span<const uint8_t> database,const lu::brick::Limits&,std::string& reason);
int pet_socket(lu::brick::Vec3 p);
std::vector<uint8_t> pet_header(const std::filesystem::path&,std::string);
std::vector<uint8_t> pet_kfm(const std::filesystem::path&,const std::string&);
}
