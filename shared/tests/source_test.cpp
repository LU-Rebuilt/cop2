#include "source_fixture.h"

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
