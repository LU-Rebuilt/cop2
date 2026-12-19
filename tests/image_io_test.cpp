#include "cop2/image_io.h"
#include "netdevil/modular/modular.h"
#include "gamebryo/nif/nif_reader.h"
#include "gamebryo/nif/nif_writer.h"
#include <zlib.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace lu::brick;
using Bytes = std::vector<std::uint8_t>;
void check(bool ok, const char* msg) { if (!ok) throw std::runtime_error(msg); }
std::uint32_t be(const std::uint8_t* p) {
    return (std::uint32_t(p[0])<<24) | (p[1]<<16) | (p[2]<<8) | p[3];
}

void images() {
    const Bytes rgba{255,0,0,255, 0,0,255,64, 0,0,255,0, 255,0,0,128};
    auto png = cop2::encode_png(2,2,rgba);
    check(png.size() > 57 && png[0]==137 && be(&png[16])==2 && be(&png[20])==2 &&
          png[24]==8 && png[25]==6, "PNG header");
    std::size_t pos = 8;
    for (const char* type : {"IHDR","IDAT","IEND"}) {
        const auto len = be(&png[pos]);
        check(len <= png.size()-pos-12 && std::memcmp(&png[pos+4],type,4)==0,"PNG chunk");
        check(crc32(0,&png[pos+4],4+len)==be(&png[pos+8+len]),"PNG checksum");
        pos += len+12;
    }
    check(pos==png.size(),"PNG length");
    Bytes pixels(18);
    uLongf n = static_cast<uLongf>(pixels.size());
    check(uncompress(pixels.data(),&n,&png[41],be(&png[33]))==Z_OK && n==pixels.size(),"PNG stream");
    for (int row=0; row<2; ++row) {
        check(pixels[9*row]==0 && std::equal(rgba.begin()+8*row,rgba.begin()+8*row+8,
              pixels.begin()+9*row+1),"PNG pixels");
    }
    const auto dds = cop2::encode_dds(2,2,rgba);
    check(dds.size()==144 && std::memcmp(dds.data(),"DDS ",4)==0 && dds[4]==124 &&
          dds[12]==2 && dds[16]==2 && dds[20]==16 && std::memcmp(&dds[84],"DXT5",4)==0,"DDS header");
    check(dds[128]==255 && dds[129]==0 && dds[136]==0 && dds[137]==248 &&
          dds[138]==31 && dds[139]==0,"BC3 endpoints");
    std::uint64_t alpha = 0;
    for (int i=0; i<6; ++i) alpha |= std::uint64_t(dds[130+i]) << (8*i);
    for (unsigned i=0; i<16; ++i) {
        const auto a = (alpha >> (3*i)) & 7;
        const auto c = (dds[140+i/4] >> (2*(i%4))) & 3;
        const unsigned src = (i>=4 ? 2 : 0) + (i%4 != 0);
        const int decoded = a == 0 ? 255 : a == 1 ? 0 : int(255*(8-a)/7);
        check(std::abs(decoded-rgba[src*4+3])<=19,"BC3 alpha");
        check(c==(rgba[src*4]==255 ? 0 : 1),"BC3 RGB and edge padding");
    }
    check(cop2::encode_dds(5,7,Bytes(140,255)).size()==192,"DDS block count");
    for (auto encoder : {cop2::encode_dds,cop2::encode_png}) {
        try { encoder(3,3,rgba); }
        catch (const std::runtime_error&) { continue; }
        throw std::runtime_error("accepted wrong image dimensions");
    }
}

void geometry() {
    Model input;
    for (unsigned i=0; i<3; ++i) {
        Mesh m;
        m.surface = i==0 ? Surface::SuperEmissive : Surface::Metal;
        m.has_uv = true;
        for (Vec3 p : {Vec3{0,0,0}, Vec3{1,0,0}, Vec3{0,1,0}})
            m.vertices.push_back(Vertex{p,{0,0,1},{1,0,0,.25f},{.1f,.2f}});
        m.indices = {0,1,2};
        input.lods[i].push_back(m);
    }
    auto file = lu::assets::nif_parse(write_nif(input).bytes);
    // Authored root translation replaced by LU placement. Root scale
    // remains and scales a child translation and 90-degree Z rotation.
    auto put = [&](int id, int offset, float value) {
        auto& block = file.block_data.at(id);
        std::memcpy(&block.at(offset),&value,4);
    };
    put(file.roots[0],14,12);
    put(file.roots[0],62,2);
    for (auto& node : file.nodes) if (node.type_name=="NiTriShape") {
        put(node.block_index,18,3);
        put(node.block_index,26,0);
        put(node.block_index,30,-1);
        put(node.block_index,38,1);
        put(node.block_index,42,0);
    }
    std::vector<std::string> warnings;
    auto lod = cop2::read_nif_lod(lu::assets::nif_write(file),warnings);
    check(lod.size()==1 && lod.front().indices.size()==3,"LOD selection");
    auto& v = lod.front().vertices.at(1);
    check(lod.front().surface==Surface::SuperEmissive && v.glow[0]==.25f &&
          v.uv[1]==.2f && !warnings.empty(),"glow and UV");
    check(std::abs(v.position[0])<.0001f && std::abs(v.position[1]-8)<.0001f,"world pose");
    lu::modular::Assembly assembly;
    assembly.rotation={0,2,0,0};
    assembly.build_type=3;
    for(int i=0;i<3;++i) assembly.parts.emplace_back().nif=lu::assets::nif_parse(lu::assets::nif_write(file));
    assembly.parts.back().offset={1,0,3};
    auto assembled=cop2::module_geometry(assembly,{},warnings);
    check(assembled.size()==3,"module count");
    auto tip=assembled[2].vertices.at(1);
    check(std::abs(tip.position[0]+1)<.0001f && std::abs(tip.position[1]-8)<.0001f &&
          std::abs(tip.position[2]+3)<.0001f && tip.normal[2]<-.999f,"chain and placement rotation");
    auto fails=[&](Limits limits) {
        try { cop2::module_geometry(assembly,limits,warnings); }
        catch(const std::runtime_error&) { return; }
        throw std::runtime_error("accepted invalid modular input");
    };
    Limits limits;
    limits.max_triangles=2;
    fails(limits);
    check(lu::modular::parse_lots("0:1:4713+1:4714+1:4715").back()==4715,"inventory LDF");
    for(auto bad:{"1:1+1:2","1:1+1:1+1:2","1:2+1:3+1:0","1:2+1:3+1:4+","1:4+1:3+1:2147483648"}) {
        try { lu::modular::parse_lots(bad); }
        catch(const std::runtime_error&) { continue; }
        throw std::runtime_error("invalid LDF accepted");
    }
}

void inspect(const char* path) {
    std::ifstream f(path,std::ios::binary);
    Bytes b(std::istreambuf_iterator<char>(f),{});
    std::vector<std::string> warnings;
    auto lod = cop2::read_nif_lod(b,warnings);
    std::size_t count = 0;
    for (auto& mesh : lod) count += mesh.indices.size()/3;
    std::cout << lod.size() << " shapes, " << count << " triangles\n";
    for (const auto& warning : warnings) std::cout << warning << '\n';
}
}

int main(int argc, char** argv) {
    try {
        images();
        geometry();
        for (int i=1;i<argc;++i) inspect(argv[i]);
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
