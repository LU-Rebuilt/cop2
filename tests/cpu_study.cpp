// Optional benchmark. The probes below are measurements, never production masks.
#include "trace.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <embree4/rtcore.h>

namespace {
using namespace cop2;
using Clock=std::chrono::steady_clock;
double ms(Clock::time_point start) { return std::chrono::duration<double,std::milli>(Clock::now()-start).count(); }

void probes(const Lod& lod,const Settings& s) {
    auto start=Clock::now();
    Scene scene(lod,s);
    std::cout<<"setup "<<ms(start)<<"ms\n";
    for(bool edges:{false,true}) {
        std::atomic_size_t rays{},kept{};
        start=Clock::now();
        parallel_for(lod.size(),s,[&](std::size_t i){
            const auto& m=lod[i];
            if(m.surface==Surface::Transparent) return;
            std::map<std::pair<unsigned,unsigned>,bool> visible;
            unsigned count=0;
            for(std::size_t j=0;j<m.indices.size();j+=3) {
                bool any=false;
                for(int k=0;k<3;++k) {
                    unsigned a=m.indices[j+k],b=edges?m.indices[j+(k+1)%3]:a;
                    if(a>b) std::swap(a,b);
                    auto [iter,added]=visible.emplace(std::pair{a,b},false);
                    if(added) {
                        auto& u=m.vertices[a];
                        auto& v=m.vertices[b];
                        auto n=unit(u.normal+v.normal);
                        auto p=(u.position+v.position)*.5f;
                        iter->second=length(n)>0 && !scene.occluded(offset(p,n),n);
                    }
                    any|=iter->second;
                }
                count+=any;
            }
            kept+=count;
            rays+=visible.size();
        });
        std::cout<<(edges?"edges ":"vertices ")<<rays<<" unique probes "<<kept<<" candidate keeps "<<ms(start)<<"ms\n";
    }
}

void attach(RTCDevice device,RTCScene scene,const Mesh& m) {
    auto g=rtcNewGeometry(device,RTC_GEOMETRY_TYPE_TRIANGLE);
    rtcSetSharedGeometryBuffer(g,RTC_BUFFER_TYPE_VERTEX,0,RTC_FORMAT_FLOAT3,m.vertices.data(),0,sizeof(Vertex),m.vertices.size());
    rtcSetSharedGeometryBuffer(g,RTC_BUFFER_TYPE_INDEX,0,RTC_FORMAT_UINT3,m.indices.data(),0,12,m.indices.size()/3);
    rtcCommitGeometry(g);
    rtcAttachGeometry(scene,g);
    rtcReleaseGeometry(g);
}
void instances(const Mesh& base) {
    // Compare the same 32 x 32 tiled geometry at identical transforms.
    Vec3 lo{far_ray,far_ray,far_ray},hi=lo*(-1);
    for(auto& v:base.vertices) for(int k=0;k<3;++k) {
        lo[k]=std::min(lo[k],v.position[k]);
        hi[k]=std::max(hi[k],v.position[k]);
    }
    auto spacing=length(hi-lo);
    auto device=rtcNewDevice("threads=4");
    if(!device || !(spacing>0)) throw std::runtime_error("invalid instance test");
    for(bool instanced:{false,true}) {
        Lod expanded;
        auto start=Clock::now();
        auto scene=rtcNewScene(device);
        auto child=rtcNewScene(device);
        if(instanced) {
            attach(device,child,base);
            rtcCommitScene(child);
        }
        for(int i=0;i<1024;++i) {
            float x=(i%32)*spacing,z=(i/32)*spacing;
            if(instanced) {
                auto g=rtcNewGeometry(device,RTC_GEOMETRY_TYPE_INSTANCE);
                rtcSetGeometryInstancedScene(g,child);
                float matrix[]={1,0,0,x,0,1,0,0,0,0,1,z};
                rtcSetGeometryTransform(g,0,RTC_FORMAT_FLOAT3X4_ROW_MAJOR,matrix);
                rtcCommitGeometry(g);
                rtcAttachGeometry(scene,g);
                rtcReleaseGeometry(g);
            } else {
                auto& copy=expanded.emplace_back(base);
                for(auto& v:copy.vertices) v.position=v.position+Vec3{x,0,z};
                attach(device,scene,copy);
            }
        }
        rtcCommitScene(scene);
        if(rtcGetDeviceError(device)!=RTC_ERROR_NONE) throw std::runtime_error("instance setup failed");
        auto setup=ms(start);
        start=Clock::now();
        unsigned hits=0;
        for(unsigned i=0;i<1000000;++i) {
            RTCRay r{};
            r.org_x=lo[0]+spacing*32*random01(i);
            r.org_y=hi[1]+spacing;
            r.org_z=lo[2]+spacing*32*random01(i+1000000);
            r.dir_y=-1;
            r.mask=~0u; r.tfar=far_ray;
            rtcOccluded1(scene,&r);
            hits+=r.tfar<0;
        }
        std::cout<<(instanced?"instanced ":"expanded ")<<setup<<"ms setup "<<ms(start)<<"ms trace "<<hits<<" hits\n";
        rtcReleaseScene(scene);
        rtcReleaseScene(child);
    }
    rtcReleaseDevice(device);
}
}
int main(int argc,char** argv) try {
    if(argc!=3) throw std::invalid_argument("expected CLIENT SOURCE");
    std::ifstream file(argv[2],std::ios::binary);
    auto data=lu::brick::read_xml(std::vector<std::uint8_t>(std::istreambuf_iterator<char>(file),{}));
    auto model=lu::brick::assemble(data,argv[1]);
    Settings s;
    s.threads=std::min(4u,workers(s));
    auto& lod=model.lods[0];
    probes(lod,s);
    std::map<int,unsigned> counts;
    for(auto& m:lod) ++counts[m.design];
    if(counts.empty()) throw std::runtime_error("no LOD0 meshes for instance test");
    auto most=std::max_element(counts.begin(),counts.end(),[](auto a,auto b){return a.second<b.second;});
    auto it=std::find_if(lod.begin(),lod.end(),[&](auto& m){return m.design==most->first;});
    if(it==lod.end()) return 1;
    std::cout<<"tiled design "<<it->design<<'\n';
    instances(*it);
} catch(const std::exception& e) {std::cerr<<e.what();return 1;}
