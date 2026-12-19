#include "lu/brick/model.h"
#include <zlib.h>
#include <bit>
#include <fstream>
#include <iostream>
#include <random>
#include <stdexcept>

using namespace lu::brick;
namespace fs=std::filesystem;
using Buffer=std::vector<std::uint8_t>;

static void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}
static void rejects(auto run, const std::string& fragment) {
    try { run(); }
    catch (const std::runtime_error& e) {
        if (std::string(e.what()).find(fragment)!=std::string::npos) return;
        throw;
    }
    throw std::runtime_error("expected rejection: "+fragment);
}
static void put(Buffer& b, std::uint32_t n, int size=4) {
    for (int i=0;i<size;++i) b.push_back(static_cast<std::uint8_t>(n>>(8*i)));
}
static Buffer zip(const std::string& name,const std::string& xml,bool duplicate=false,bool compress=false) {
    Buffer b;
    const auto n=static_cast<std::uint32_t>(xml.size());
    const auto width=static_cast<std::uint32_t>(name.size());
    Buffer payload(xml.begin(),xml.end());
    if (compress) {
        Buffer compressed(compressBound(n));
        uLongf len=compressed.size();
        require(compress2(compressed.data(),&len,payload.data(),n,6)==Z_OK,"fixture compression failed");
        // Remove the zlib header and Adler checksum for a raw ZIP deflate stream.
        payload.assign(compressed.begin()+2,compressed.begin()+len-4);
    }
    auto header=[&]{
        put(b,20,2); put(b,0,2); put(b,compress?8:0,2); put(b,0);
        put(b,crc32(0,reinterpret_cast<const Bytef*>(xml.data()),n));
        put(b,static_cast<std::uint32_t>(payload.size())); put(b,n); put(b,width);
    };
    put(b,0x04034b50); header();
    b.insert(b.end(),name.begin(),name.end());
    b.insert(b.end(),payload.begin(),payload.end());
    const auto start=static_cast<std::uint32_t>(b.size());
    const auto count=duplicate?2:1;
    for (int i=0;i<count;++i) {
        put(b,0x02014b50); put(b,20,2); header();
        put(b,0); put(b,0,2); put(b,0); put(b,0);
        b.insert(b.end(),name.begin(),name.end());
    }
    const auto end=static_cast<std::uint32_t>(b.size());
    put(b,0x06054b50); put(b,0); put(b,count,2); put(b,count,2);
    put(b,end-start); put(b,start); put(b,0,2);
    return b;
}
static Buffer triangle() {
    Buffer b;
    put(b,0x42473031); put(b,3); put(b,3); put(b,2);
    for (float v : {0.f,0.f,0.f, 1.f,0.f,0.f, 0.f,1.f,0.f,
                    0.f,0.f,1.f, 0.f,0.f,1.f, 0.f,0.f,1.f}) put(b,std::bit_cast<std::uint32_t>(v));
    put(b,0); put(b,1); put(b,2);
    return b;
}
static void save(const fs::path& path,const Buffer& data) {
    fs::create_directories(path.parent_path());
    std::ofstream out(path,std::ios::binary);
    out.write(reinterpret_cast<const char*>(data.data()),data.size());
    require(bool(out),"fixture write failed");
}

int main() try {
    const std::string raw=R"(<LXFML versionMajor="5"><Bricks><Brick refID="4" designID="2"><Part refID="7" designID="2" materials="330,0" decoration="0,0"><Bone refID="1" transformation="-1,0,0,0,1,0,0,0,1,3,4,5"/></Part></Brick></Bricks></LXFML>)";
    const auto archive=zip("image100.lxfml",raw);
    const auto xml=read_xml(archive);
    require(xml==Buffer(raw.begin(),raw.end()),"archive content mismatch");
    require(read_xml(xml)==xml,"raw mismatch");
    auto deflated=zip("IMAGE100.LXFML",raw,false,true);
    require(read_xml(deflated)==xml,"deflate mismatch");
    const auto large=zip("IMAGE100.LXFML",std::string(4096,'a'),false,true);
    rejects([&]{read_xml(large,Limits{large.size()});},"ZIP output size");
    std::string nested;
    for (int i=0;i<129;++i) nested+="<n a='>/>'>";
    rejects([&]{read_xml(Buffer(nested.begin(),nested.end()));},"nesting limit");
    auto corrupt=archive;
    corrupt[45]^=1;
    rejects([&]{read_xml(corrupt);},"CRC");
    rejects([&]{read_xml(zip("IMAGE100.LXFML",raw,true));},"ambiguous");
    rejects([&]{read_xml(zip("../IMAGE100.LXFML",raw));},"missing");
    rejects([&]{read_xml(xml,Limits{1});},"size");

    const auto root=fs::temp_directory_path()/("cop2-source-"+std::to_string(std::random_device{}()));
    require(fs::create_directory(root),"cannot create test directory");
    struct Cleanup {
        fs::path root;
        ~Cleanup(){std::error_code ec; fs::remove_all(root,ec);}
    } cleanup{root};
    auto res=root/"ReS";
    save(res/"BRICKDB.ZIP",zip("materials.xml",R"(<Materials><Material MatID="330" Red="25" Green="75" Blue="255" Alpha="150" MaterialType="shinyPlastic"/></Materials>)"));
    for (int lod=0;lod<3;++lod) {
        const auto dir=res/(lod==1?"Bricks_ldd":"")/"BrickPrimitives"/("LoD"+std::to_string(lod));
        save(dir/"2.G",triangle());
        save(dir/"2.g1",triangle());
    }
    const auto model=assemble(xml,root);
    for (const auto& lod:model.lods) {
        require(lod.size()==2,"missing subpart");
        const auto& m=lod[1];
        require(m.brick==4 && m.part==7 && m.design==2 && m.subpart==1 && m.material==330,"lost identity");
        require(m.surface==Surface::Transparent && m.vertices[0].color[3]==150.f/255,"wrong opacity");
        require(m.indices[1]==2 && m.vertices[1].position==Vec3{2,4,5},"mirrored transform");
    }
    Limits low;
    low.max_vertices=17;
    rejects([&]{assemble(xml,res,low);},"budget");
    auto changed=[&](std::string from,std::string to){
        auto s=raw;
        s.replace(s.find(from),from.size(),to);
        return Buffer(s.begin(),s.end());
    };
    rejects([&]{assemble(changed("330,0","55,0"),res);},"unknown material");
    rejects([&]{assemble(changed("decoration=\"0,0","decoration=\"4,0"),res);},"unsupported decoration");
    const auto dir=res/"BrickPrimitives"/"LoD2";
    save(res/"Bricks_ldd"/"BrickPrimitives"/"LoD2"/"2.g",triangle());
    rejects([&]{assemble(xml,res);},"conflicting primary");
    fs::remove(res/"Bricks_ldd"/"BrickPrimitives"/"LoD2"/"2.g");
    auto invalid=triangle();
    invalid.back()=1;
    save(dir/"2.G",invalid);
    rejects([&]{assemble(xml,res);},"invalid triangle");
    fs::remove(dir/"2.G");
    rejects([&]{assemble(xml,res);},"gap");
    fs::remove(dir/"2.g1");
    rejects([&]{assemble(xml,res);},"LOD2 missing");
    return 0;
} catch(const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
