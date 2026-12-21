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
    save(res/"BRICKDB.ZIP",zip("materials.xml",R"(<Materials>
        <Material MatID="330" Red="25" Green="75" Blue="255" Alpha="150" MaterialType="shinyPlastic"/>
        <Material MatID="294" Red="254" Green="252" Blue="213" Alpha="150" MaterialType="shinyPlastic"/>
        <Material MatID="21" Red="255" Green="0" Blue="0" Alpha="255" MaterialType="shinyPlastic"/>
    </Materials>)"));
    for (int lod=0;lod<3;++lod) {
        const auto dir=res/(lod==1?"Bricks_ldd":"")/"BrickPrimitives"/("LoD"+std::to_string(lod));
        save(dir/"2.G",triangle());
        save(dir/"2.g1",triangle());
        save(dir/"75535.g",triangle());
    }
    const auto model=assemble(xml,root);
    for (const auto& lod:model.lods) {
        require(lod.size()==2,"missing subpart");
        const auto& m=lod[1];
        require(m.brick==4 && m.part==7 && m.design==2 && m.subpart==1 && m.material==330,"lost identity");
        require(m.surface==Surface::Transparent && m.vertices[0].color[3]==150.f/255,"wrong opacity");
        require(m.indices[1]==2 && m.vertices[1].position==Vec3{2,4,5},"mirrored transform");
    }
    auto load=[&](std::string source) {
        return assemble(read_xml(zip("IMAGE100.LXFML",source)),root);
    };
    const auto phosphor=load(std::string(raw).replace(raw.find("330"),3,"294"));
    for (const auto& lod:phosphor.lods) {
        const auto& m=lod.at(0);
        require(m.surface==Surface::Glow && m.vertices.at(0).color[3]==1.f &&
                m.vertices.at(0).glow[0]>.9f,"phosphorescent white treated as glass");
    }
    auto annotated=[&](std::string type) {
        return load(std::string(raw).insert(raw.find("<Part ")+6,"partType='"+type+"' "));
    };
    require(annotated("rigid").lods[0].size()==2,"annotated rigid part");
    rejects([&]{annotated("flex");},"unsupported partType");
    auto grouped=[&](std::string tx) {
        return load(std::string(raw).insert(raw.find("</LXFML>"),
            "<GroupSystems><BrickGroupSystem><Group transformation='1,0,0,0,1,0,0,0,1,"+tx+
            ",0,0' brickRefs='4'/></BrickGroupSystem></GroupSystems>"));
    };
    require(grouped("0").lods[0].size()==2,"static membership");
    rejects([&]{grouped("3");},"unsupported BrickGroupSystem");
    auto app=raw;
    app.insert(app.find("<Bricks>"),"<Meta><Application versionMajor='2.22.3'/></Meta>"
        "<Cameras><Camera orthographic='False'/></Cameras>");
    require(load(app).lods[0].size()==2,"application version must not block geometry");
    auto scene=[](std::string overrides) {
        return R"(<LXFML versionMajor="4"><Scene><Model><Group tx="3" angle="90" ax="0" ay="0" az="1"><Part refID="5" designID="2" materialID="330" assemblyID="7" tx="2">)"
            +overrides+"</Part></Group></Model></Scene></LXFML>";
    };
    const auto old=load(scene(R"(<SubMaterial surfaceID="1" materialID="21"/>)"));
    for(const auto& lod:old.lods) {
        require(lod.size()==2 && lod[0].material==330 && lod[1].material==21,"legacy surface override");
        require(lod[1].vertices[1].position==Vec3{3,3,0},"legacy group pose");
    }
    rejects([&]{load(scene(R"(<SubMaterial surfaceID="2" materialID="21"/>)"));},"missing material surface");
    rejects([&]{load(scene(R"(<SubMaterial surfaceID="1"/><SubMaterial surfaceID="1"/>)"));},"duplicate surface");
    const auto marked=load(scene(R"(<SubMaterial surfaceID="1" materialID="21"/><Decoration decorationID="1"/><Decoration decorationID="2"/>)"));
    require(marked.warnings.size()==1 && marked.warnings[0].find("1,2 on part 5")!=std::string::npos,
            "legacy decal diagnostics");
    require(write_nif(marked).bytes==write_nif(old).bytes,"legacy decals changed material or geometry");
    const auto v2=load(R"(<LXFML majorVersion="2" minorVersion="1"><Models><Model x="1">
        <Brick brickID="2" brickRefID="1" materialID="21"/>
        <Group y="1"><Group angle="90" az="1" rotPivX="1">
        <Brick brickID="2" brickRefID="2" x="2"><SubBrick surfaceID="0" materialID="330"/>
        <SubBrick surfaceID="1" materialID="21"/></Brick>
        </Group></Group></Model></Models></LXFML>)");
    for(const auto& lod:v2.lods) {
        require(lod.size()==4 && lod[0].part==2 && lod[2].part==1,"v2 part placement");
        require(lod[0].material==330 && lod[1].material==21 && lod[2].material==21,"v2 surfaces");
        require(lod[0].vertices[0].position==Vec3{2,2,0} && lod[2].vertices[0].position==Vec3{1,0,0},
                "nested v2 rotation pivot");
    }
    auto assembly=[](int color,std::string offset="-1.6") {
        return std::string(R"(<LXFML majorVersion="2" minorVersion="1"><Models><Model><Group z="5">
            <Brick brickRefID="7" assemblyID="75535" assemblyRefID="5" brickID="6220" materialID="21"/>
            <Brick brickRefID="8" assemblyID="75535" assemblyRefID="5" brickID="6221"
               angle="180" ay="1" z=")")+offset+R"(" materialID=")"+
            std::to_string(color)+R"("/></Group></Model></Models></LXFML>)";
    };
    const auto rigid=load(assembly(21));
    require(!rigid.warnings.empty(),"missing assembly diagnostic");
    for(const auto& lod:rigid.lods)
        require(lod.size()==1 && lod[0].design==75535 && lod[0].part==7 &&
                lod[0].vertices.front().position==Vec3{0,0,5},"assembly fallback");
    rejects([&]{load(assembly(330));},"missing designs");
    rejects([&]{load(assembly(21,"-1.5"));},"missing designs");
    rejects([&]{load(R"(<LXFML majorVersion="2"><Models><Model><Brick brickID="2"/></Model></Models></LXFML>)");},
            "missing base material");
    Limits low;
    low.max_vertices=17;
    rejects([&]{assemble(xml,res,low);},"budget");
    auto changed=[&](std::string from,std::string to){
        auto s=raw;
        s.replace(s.find(from),from.size(),to);
        return Buffer(s.begin(),s.end());
    };
    rejects([&]{assemble(changed("330,0","55,0"),res);},"unknown material");
    const auto printed=assemble(changed("decoration=\"0,0","decoration=\"4,0"),res);
    require(printed.warnings.size()==1 && printed.warnings[0].find("4,0 on part 7")!=std::string::npos,
            "one decal warning for all LODs");
    const auto unprinted=assemble(xml,res);
    require(unprinted.warnings.empty() && write_nif(printed).bytes==write_nif(unprinted).bytes,
            "zero slots are empty and prints cannot change NIF bytes");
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
