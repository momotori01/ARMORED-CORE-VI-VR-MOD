// CPU-only synthetic test. Pass a scratch folder (no real game files).
#include "core_draw_log.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

int main(int argc,char** argv){
    try {
        REQUIRE(argc==2);
        auto folder=std::filesystem::path(argv[1]);
        std::filesystem::create_directories(folder);
        auto path=folder/L"core-skin.tsv";
        REQUIRE(!std::filesystem::exists(path));
        using namespace coreskin;
        REQUIRE(matrixName("g_BoneMatrices") && !matrixName("PrevSkinMatrices"));
        REQUIRE(!matrixName("ViewMatrixCamera") && !matrixName("Color"));
        Resources ranges{};
        ranges.add(0,1,2,0,4);
        ranges.add(1,1,2,0,1);
        const char* why="";
        std::array<api::descriptor_table,2> tables{};
        for(unsigned flag=0;flag<3;++flag){
            corevs::Info shader{};
            shader.truncated=flag==0;
            shader.skinTruncated=flag==1;
            Resources layout{};
            layout.partial=flag==2;
            Audit truncated{};
            sample(truncated,shader,layout,tables,nullptr,{},{},{});
            REQUIRE(std::string_view(truncated.reason)=="partial-reflection" && !truncated.candidate);
        }
        REQUIRE(!ranges.find(nullptr,tables,2,0,why).range.buffer.handle);
        REQUIRE(std::string_view(why)=="multi-srv-table");
        ranges.add(1,3,5,0,UINT32_MAX);
        REQUIRE(ranges.partial);
        coretables::Cache source,copy;
        coretables::View v{{{1},0,48*242},48*242,unsigned(api::memory_heap::upload),{},48};
        source.create({42,0},v);
        copy.write({43,12},source.find({42,0}));
        source.entries.erase({42,0});
        REQUIRE(copy.find({43,12}).stride==48);
        source.live.erase(1);
        source.create({42,0},v);
        REQUIRE(!copy.find({43,12}).range.buffer.handle);

        const rig::Joints j{{0,6,0},{0,6.2f,0},{0,8,0},{0,8.2f,0},{-1.5f,7.9f,.2f},{1.5f,7.9f,.2f}};
        auto fit=rig::place(8070,j);
        REQUIRE(fit);
        rig::Palette palette{242,true,{3,8,67,68,71,104},{}};
        Camera world{{0,0,1},{0,1,0},{-1,0,0},{3,12,9}};
        unsigned calls{};
        bool differential=true;
        auto read=[&](uint64_t at,coreworld::Packed& m){
            REQUIRE(at%48==0 && at+48<=v.range.size);
            ++calls;
            m={1,0,0,0,0,1,0,differential && at/48!=3?1.f:0.f,0,0,1,0};
            return true;
        };
        Audit::Pose p{};
        auto test=[&](unsigned start){return std::string_view(attempt(start,v,palette,world,*fit,read,p));};
        REQUIRE(test(0)=="candidate" && calls==6);
        REQUIRE(p.points[1].y==19.2f && p.points[2].y==21.f && p.forward.x==1);
        REQUIRE(p.points[4].z>p.points[5].z);
        v.stride=16;
        REQUIRE(test(0)=="candidate" && calls==12);
        REQUIRE(test(1)=="outside-view" && test(UINT32_MAX)=="outside-view" && calls==12);
        v.stride=32;REQUIRE(test(0)=="stride");v.stride=48;
        palette.slot[1]=3;REQUIRE(test(0)=="duplicate-slot");palette.slot[1]=8;
        palette.depth[2]=1;REQUIRE(test(0)=="indirect-joint");palette.depth[2]=0;
        differential=false;REQUIRE(test(0)=="no-differential-motion");
        auto bad=[](uint64_t,coreworld::Packed&){return false;};
        REQUIRE(std::string_view(attempt(0,v,palette,world,*fit,bad,p))=="map-failed");
        auto zero=[](uint64_t,coreworld::Packed& m){m={};return true;};
        REQUIRE(std::string_view(attempt(0,v,palette,world,*fit,zero,p))=="zero");

        auto audit=std::make_shared<Audit>();
        audit->model=8070;audit->frame=42;audit->palette=palette;audit->candidate=p;
        audit->reason="cm-candidate";audit->offsets.valid=true;
        CoreIdentity id;
        id.observe(64,303728,44,64,0,2,0,82758,0);
        id.observe(64,1665808,36,64,0,2,832656,240,0);
        REQUIRE(id.model()==8070);
        auto write=[&](unsigned k){corelog::recordSkin(folder.wstring()+L"/",id,k,k,nullptr);};
        corelog::size=1;auto& d=corelog::rows[0].d;
        d.vb[0].buffer=64;d.probe.skinPass=true;d.probe.audit=audit;
        corelog::trainingUploads.observe(64,8070);
        write(42);write(43);
        corelog::rows[1].d=d;corelog::size=2;write(44);
        corelog::size=1;d.probe.audit.reset();write(45);
        d.probe.skinPass=false;write(46);
        corelog::trainingUploads.forget(64);
        d.probe.skinPass=true;d.probe.audit=audit;audit->frame=47;write(47);
        write(601);
        std::ifstream log(path);
        std::string line;
        for(std::string_view token:{"reason","cm-candidate","stale-or-mismatched","multiple-skin-passes",
                                    "unsampled-list","no-skin-pass","missing-current-upload"}){
            REQUIRE(std::getline(log,line) && line.find(token)!=line.npos);
            REQUIRE(std::count(line.begin(),line.end(),'\t')==54);
        }
        REQUIRE(!std::getline(log,line));
        std::cout<<"Synthetic skin transforms, limits, expiry, mixed frames and 55 TSV fields OK\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
