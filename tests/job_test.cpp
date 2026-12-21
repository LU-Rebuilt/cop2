#include "cop2/job.h"
#include "../src/pet.h"
#include "source_fixture.h"
#include "lego/brick_assembly/connectivity.h"
#include <cmath>

static void bar_tip_legs() {
    using namespace lu::assets;
    cop2::Pet pet;
    pet.frame={1,0,0,0,1,0,0,0,1,0,0,0};
    BrickGraph graph;
    graph.parts={2,3,7,8,9,10};
    // Saved build with three studs seated at the tips and one sliding socket.
    auto leg=[&](int part,int body,BrickVector position,bool sliding=false) {
        BrickConnector bar,foot;
        bar.position=foot.position=position;
        bar.type=22; bar.cell=9; foot.type=23; foot.cell=1;
        if(sliding) {
            bar.family=foot.family=ConnectorFamily::Axel;
            bar.type=7; foot.type=6;
            bar.axis=foot.axis={1,0,0};
            bar.length=.35f; foot.length=.32f;
        }
        auto i=graph.sites.size();
        graph.sites.push_back({part,foot});
        graph.sites.push_back({body,bar});
        graph.edges.push_back({i,i+1,connection_kind(foot,bar)});
    };
    leg(7,3,{-.4f,.248f,.8f});
    leg(8,2,{-.4f,-.072f,-.8f},true);
    leg(9,2,{1.2f,-.072f,-.8f});
    leg(10,3,{1.2f,.248f,.8f});
    std::string reason;
    require(cop2::assign_pet_branches(pet,graph,3,2,reason),"mixed bar and stud legs");
    require(pet.bone.at(7)==4 && pet.bone.at(8)==9 && pet.bone.at(9)==7 && pet.bone.at(10)==2,
            "bar tip limb roles");
    graph.sites[7].site.position={0,0,0};
    graph.sites[6].site.position={0,0,0};
    require(!cop2::assign_pet_branches(pet,graph,3,2,reason) && reason=="missing limb attachment",
            "ordinary torso stud cannot supply a leg");
}

int main(int argc,char** argv) try {
    bar_tip_legs();
    std::string raw=R"(<LXFML versionMajor="5"><Bricks><Brick refID="4" designID="2"><Part refID="7" designID="2" materials="330" decoration="0"><Bone refID="1" transformation="1,0,0,0,1,0,0,0,1,3,-4,5"/></Part></Brick></Bricks></LXFML>)";
    for(unsigned b=0;b<11;++b) {
        const bool upper=b==2 || b==4 || b==7 || b==9;
        require(cop2::pet_vertex_bone(b,0,.8f,true)==b+unsigned(upper),"lower limb palette");
        require(cop2::pet_vertex_bone(b,.8f,.8f,true)==b,"joint boundary");
        require(cop2::pet_vertex_bone(b,1,.8f,true)==b,"above joint");
        require(cop2::pet_vertex_bone(b,0,.8f,false)==b,"rigid default");
    }
    auto data=zip("IMAGE100.LXFML",raw);
    auto dir=argc>1 ? fs::path(argv[1]) : fs::temp_directory_path()/("cop2-api-"+std::to_string(std::random_device{}()));
    require(fs::create_directory(dir),"test directory");
    struct Cleanup {
        fs::path path;
        ~Cleanup(){ if(!path.empty()) {std::error_code ec; fs::remove_all(path,ec);} }
    } cleanup{argc>1 ? fs::path{} : dir};
    save(dir/"res/brickdb.zip",zip("Materials.xml",R"(<Materials><Material MatID="330" Red="25" Green="75" Blue="255" Alpha="255" MaterialType="shinyPlastic"/></Materials>)"));
    for(int i=0;i<3;++i) save(dir/"res/BrickPrimitives"/("LOD"+std::to_string(i))/"2.g",triangle());
    cop2::Request q;
    q.client=dir;
    q.settings.threads=1;
    ResourceCache cache;
    auto plain=cop2::run_job(q,data,&cache);
    require(plain.nif.bytes==write_nif(assemble(read_xml(data),dir)).bytes,"plain job differs");
    require(plain.inventory.parts==1 && plain.original.size()==3,"inventory");
    auto detect=q;
    detect.type=cop2::ModelType::Automatic;
    auto fallback=cop2::run_job(detect,data,&cache);
    require(fallback.model_type=="brick-build" && fallback.nif.bytes==plain.nif.bytes &&
            fallback.kfm.empty(),"automatic preserves static builds");
    detect.bend_pet_knees=true;
    detect.embed_pet_idle=true;
    auto ordinary=cop2::run_job(detect,data,&cache);
    require(ordinary.nif.bytes==plain.nif.bytes && ordinary.kfm.empty() && ordinary.animation_header.empty(),
            "embedded idle must not require pet assets for a regular build");
    detect.embed_pet_idle=false;
    detect.type=cop2::ModelType::QuadrupedPet;
    bool rejected=false;
    try { cop2::run_job(detect,data,&cache); }
    catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"explicit pet requires a chassis");
    // Minimal four-way chassis, without head and tail. No game resources required.
    auto chassis=[](int legs,bool loose=false,float footY=-1.12f,float reach=0) {
        std::string bricks,groups,joints;
        const char* anchors[]={"1,.248,.8","-.2,.248,.8","1,-.072,-.8","-.2,-.072,-.8"};
        for(int i=0;i<2+legs+int(loose);++i) {
            auto id=std::to_string(i);
            std::string design=i<2?"2540":"2555";
            std::string transform=i==1?"-1,0,0,0,1,0,0,0,-1,.8,-.32,0":"1,0,0,0,1,0,0,0,1,0,0,0";
            if(i>=2) transform="1,0,0,0,1,0,0,0,1,"+std::to_string(i==2?reach:0)+","+
                std::to_string(i==2?footY:-1.12f)+",0";
            bricks+="<Brick refID='"+id+"' designID='"+design+"'><Part refID='"+id+"' designID='"+design+
                "' materials='330'><Bone refID='"+id+"' transformation='"+transform+"'/></Part></Brick>";
            if(i<2) continue;
            groups+="<Rigid refID='"+id+"' transformation='"+transform+"' boneRefs='"+id+"'/>";
            if(i<2+legs) joints+="<Joint type='hinge'><RigidRef rigidRef='0' a='1,0,0' t='"+
                std::string(anchors[i-2])+"'/><RigidRef rigidRef='"+id+"' a='1,0,0' t='0,0,0'/></Joint>";
        }
        return zip("IMAGE100.LXFML","<LXFML versionMajor='5'><Bricks>"+bricks+
            "</Bricks><RigidSystems><RigidSystem><Rigid refID='0' transformation='1,0,0,0,1,0,0,0,1,0,0,0' boneRefs='0,1'/>"+
            groups+joints+"</RigidSystem></RigidSystems></LXFML>");
    };
    detect.operation=cop2::Operation::Inspect;
    detect.client.clear();
    require(cop2::run_job(detect,chassis(4)).model_type=="quadruped-pet","head and tail are optional");
    rejected=false;
    try { cop2::run_job(detect,chassis(3)); }
    catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"missing leg");
    rejected=false;
    try { cop2::run_job(detect,chassis(4,true)); }
    catch(const std::invalid_argument&) { rejected=true; }
    require(rejected,"disconnected pet");
    detect.type=cop2::ModelType::Automatic;
    require(cop2::run_job(detect,chassis(3)).model_type=="brick-build","three legs must stay static");
    require(cop2::run_job(detect,chassis(4,true)).model_type=="brick-build","loose parts fall back");
    for(int i=0;i<3;++i) for(auto name:{"2540.g","2555.g"})
        save(dir/"res/BrickPrimitives"/("LOD"+std::to_string(i))/name,triangle());
    detect.client=dir;
    auto valid=cop2::run_job(detect,chassis(4));
    require(valid.model_type=="quadruped-pet" && valid.pet_measurements,"four grounded feet");
    // The upper bar in this fixture is at the origin. Its rig-space anchor
    // must map back to the origin, even though the stock rig is pitched.
    const auto& pose=valid.pet_measurements->rig_to_model;
    for(int i=0;i<3;++i)
        require(std::abs(pose[9+i]-.4f*pose[i]+1.0975144f*pose[3+i]-.0268215f*pose[6+i])<1e-5f,
                "pet placement recovers authored bar");
    require(std::abs(pose[0]-1)<1e-5f && std::abs(pose[5]+.1942333f)<1e-5f,"inverse bind rotation");
    for(auto input:{chassis(4,false,-1.4f),chassis(4,false,-.7f),chassis(4,false,-1.12f,11)}) {
        auto check=detect;
        check.operation=cop2::Operation::Build;
        auto ordinary=cop2::run_job(check,input);
        require(ordinary.model_type=="brick-build" && ordinary.image_preset=="BrickBuild" &&
                !ordinary.pet_rejection.empty() && ordinary.kfm.empty() && ordinary.animation_header.empty() &&
                ordinary.nif.bytes==cop2::run_job(q,input).nif.bytes,"reject without transforming the model");
        check.operation=cop2::Operation::Inspect;
        check.type=cop2::ModelType::QuadrupedPet;
        require(cop2::run_job(check,input).model_type=="quadruped-pet","explicit authoring override");
    }
    cop2::PetMeasurements limit{{12,10,15},{-.2f,.2f,0,0}};
    require(limit.rejection().empty(),"inclusive pet limits");
    for(int axis=0;axis<3;++axis) {
        auto large=limit;
        large.size_studs[axis]+=.001f;
        require(!large.rejection().empty(),"oversized pet");
    }
    for(int leg=0;leg<4;++leg) for(float y:{-.201f,.201f}) {
        auto bad=limit;
        bad.foot_y_studs[leg]=y;
        require(!bad.rejection().empty(),"check every foot independently");
    }
    auto decal=raw;
    decal.replace(decal.find("decoration="),14,"decoration=\"25,0\"");
    auto printed=zip("IMAGE100.LXFML",decal);
    auto bare=cop2::run_job(q,printed,&cache);
    require(bare.inventory.decorated_parts==1 && bare.warnings.size()==1 &&
            bare.warnings.front().find("Ignored decal slots 25,0 on part 7")!=std::string::npos &&
            bare.nif.bytes==plain.nif.bytes,"decal omission must preserve plain geometry");
    std::string legacy=R"(<LXFML versionMajor="4"><Scene><Model><Group><Part refID="7" designID="2" materialID="330"><Decoration decorationID="42"/></Part></Group></Model></Scene></LXFML>)";
    auto old=cop2::run_job(q,zip("image100.lxfml",legacy),&cache);
    require(old.inventory.decorated_parts==1 && old.warnings.size()==1 &&
            old.warnings[0].find("Ignored decal IDs 42 on part 7")!=std::string::npos,"legacy decal warning");
#ifdef COP2_TRACING
    q.optimize=true;
    q.automatic_ground=true;
    q.include_mask=true;
    q.image=cop2::Image::Png;
    q.max_rays=10000000;
    auto result=cop2::run_job(q,data,&cache);
    auto second=cop2::run_job(q,data,&cache);
    auto opt=cop2::run_job(q,printed,&cache);
    require(opt.nif.bytes==result.nif.bytes && opt.image==result.image &&
            opt.warnings.size()==result.warnings.size()+1,"optimization changed after decal omission");
    require(result.ground==-4 && result.masks.size()==3 && result.bakes.size()==3,"passes");
    require(result.nif.bytes==second.nif.bytes && !result.image.empty() && result.image==second.image,"reuse");
    if(argc>1) {
        save(dir/"fixture.lxf",data);
        save(dir/"api.nif",result.nif.bytes);
        save(dir/"api.png",result.image);
    }
    q.max_rays=1;
    rejects([&]{cop2::run_job(q,data);},"ray budget");
#endif
    std::stop_source stop;
    q.settings.cancel=stop.get_token();
    stop.request_stop();
    rejects([&]{cop2::run_job(q,data);},"canceled");
} catch(const std::exception& e) {std::cerr<<e.what();return 1;}
