// Standalone synthetic DXIL checks. Never pass game shaders to this program.
#include "core_shader_info.hpp"
#include "core_b5_pose.hpp"
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <thread>
using namespace ac6::corevs;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
int main(int argc,char** argv){
    try{
        b5::Signature sig{1,3,0};
        auto serial=[](const char* end){
            return std::string("define void @main() {\n"
                "  %1 = call %dx.types.Handle @dx.op.createHandle(i32 57, i8 2, i32 0, i32 5, i1 false)\n"
                "  %2 = call i32 @dx.op.loadInput.i32(i32 4, i32 1, i32 0, i8 0, i32 undef)\n"
                "  %3 = mul i32 %2, 3\n"
                "  %4 = call %dx.types.CBufRet.f32 @dx.op.cbufferLoadLegacy.f32(i32 59, %dx.types.Handle %1, i32 ")+end+")\n}";
        };
        auto u=b5::inspect(serial("%3"),sig);
        REQUIRE(u.dynamic==1 && u.bone==1 && u.times3==1 && !u.uncertain);
        u=b5::inspect(serial("4"),sig);
        REQUIRE(u.fixed==1 && u.maxFixed==4 && !u.dynamic && !u.bone);
        REQUIRE(b5::inspect(serial("%99"),sig).uncertain==1);
        REQUIRE(!b5::inspect(serial("%3"),{1,3,1}).loads);
        REQUIRE(!b5::inspect(serial("%3"),{}).loads);
        Info filter;
        filter.vs=targetVS;
        filter.signature=sig;
        filter.buffers.push_back({"cbObjMatrix",5,0,96,
            {{"VC_aObjMatrix",0,96,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,3,2}}});
        REQUIRE(!skipB5(filter));
        for(unsigned k=0;k<8;++k){
            auto other=filter;
            if(k==0) other.vs="P[Other]_Gbuf_Skin@fixture";
            if(k==1) other.signature.bones=b5::absent;
            if(k==2) other.signature.range=b5::absent;
            if(k==3) other.buffers[0].size=3072;
            if(k==4) other.skinTruncated=true;
            if(k==5) other.truncated=true;
            if(k==6) other.buffers.push_back(filter.buffers.front());
            if(k==7) other.buffers[0].fields.front().elements=64;
            REQUIRE(skipB5(other));
        }
        b5::Cache cache;
        std::atomic<unsigned> calls{};
        auto sample=[&](unsigned char key,bool target=false){
            return cache.query({{key},sig},target,[&](){++calls;return b5::inspect(serial("%3"),sig);});
        };
        REQUIRE(!sample(0).serial && !calls);
        std::array<std::thread,8> workers;
        for(auto& w:workers) w=std::thread([&](){for(unsigned k=0;k<32;++k) sample(1);});
        for(auto& w:workers) w.join();
        REQUIRE(calls==1 && cache.counts().reused==255);
        for(unsigned i=2;i<=12;++i) REQUIRE(sample(static_cast<unsigned char>(i)).serial==i);
        REQUIRE(!sample(13).serial && calls==12);
        for(unsigned i=13;i<=16;++i) REQUIRE(sample(static_cast<unsigned char>(i),true).serial==i);
        REQUIRE(!sample(17,true).serial && calls==16);
        auto reused=sample(16,true);
        REQUIRE(reused.serial==16 && reused.reused && reused.usage.bone==1 && calls==16);
        auto c=cache.counts();
        REQUIRE(c.eligible==274 && c.reused==256 && c.unique==16 && c.limited==2);
        std::cout<<"cache eligible="<<c.eligible<<" unique="<<c.unique<<" reused="<<c.reused
                 <<" limited="<<c.limited<<"\n";
        for(int i=1;i<argc;++i){
            std::ifstream in(argv[i],std::ios::binary);
            REQUIRE(in);
            std::string code(std::istreambuf_iterator<char>(in),{});
            api::shader_desc vs{};
            vs.code=code.data();vs.code_size=code.size();
            Info info;
            info.vs=targetVS;
            reflect(vs,info);
            auto a=info.usage;
            std::cout<<info.status<<" "<<a.state<<" range="<<info.signature.range<<" bones="<<info.signature.bones
                     <<" loads="<<a.loads<<" dynamic="<<a.dynamic<<" blend="<<a.bone<<" t25="<<a.t25
                     <<" b10="<<a.b10<<" times3="<<a.times3<<" unknown="<<a.uncertain<<"\n";
            auto name=std::string_view(argv[i]);
            auto& t=a.trace;
            auto& p=a.proof;
            std::cout<<"tags="<<t.tags<<" addr="<<t.address<<" row="<<t.rowMask<<" col="<<t.columns
                     <<" fields="<<t.fieldBits<<" intrinsic="<<t.intrinsic<<" inputs="<<t.inputs
                     <<" proven="<<p.count<<" lanes="<<p.lanes<<" field="<<p.base.field
                     <<" shift="<<p.base.shift<<" mask="<<p.base.mask<<"\n";
            if(name.find("base-")!=name.npos){
                auto field=name.find("-cm.")!=name.npos?1u:0u;
                bool cast=name.find("-cast.")!=name.npos;
                REQUIRE(a.loads==12 && a.b4==12 && a.bone==12 && t.fieldBits==(1u<<field) &&
                        t.rowMask==16 && t.columns==(1u<<field) && (cast || t.intrinsic==40));
                if(cast || name.find("indirect")!=name.npos){
                    REQUIRE(a.address && a.address->loads==12 && a.address->laneMask==15);
                    auto read=[](unsigned offset,unsigned& x)->const char*{x=0;return offset?"offset":nullptr;};
                    for(unsigned bone:{4,8,11,13}) for(unsigned lane:{1,2,4,8,15}){
                        unsigned slot{},byte{};
                        REQUIRE(!a.address->evaluate(bone,lane,0,{0x705,0,0,0},read,slot,byte));
                        REQUIRE(slot==bone+7 && byte==64);
                    }
                    std::cout<<"scalar lanes 15, +7, byte64 casts="<<a.address->casts<<"\n";
                    if(cast){
                        using namespace ac6;
                        using namespace ac6::corebones;
                        REQUIRE(t.tags==0x248 && t.address==0x10 && a.uncertain==12);
                        REQUIRE(info.offsetMask==15 && info.signature.raw!=b5::absent);
                        info.weightLayout=true;
                        auto life=std::make_shared<int>(0);
                        coretables::View view{{{5},256,3072},3328,unsigned(api::memory_heap::upload),life};
                        IndexWord word;
                        word.view={{{25},128,16},144,unsigned(api::memory_heap::upload),life,0,true};
                        coreworld::SkinOffsets offsets{0,{0x705,0xff7fffff,0xff7fffff,0x3f800000},true};
                        Source source{8070,4,{1ull<<4,1ull<<8,1ull<<11,1ull<<13}};
                        unsigned words=0,maps=0,raw=0;
                        auto fetch=[&](uint64_t at,unsigned& value){REQUIRE(at==128);++words;value=raw;return true;};
                        auto get=[&](unsigned at,unsigned& x){return word.fetch(at,x,fetch);};
                        auto packed=[&](uint64_t at,coreworld::Packed& m){
                            REQUIRE(at==256+(7+wanted[maps])*48);
                            m={1,0,0,4,0,1,0,6,0,0,1,3};++maps;return true;
                        };
                        Survey s;
                        auto probe=[&](){
                            word.at=UINT32_MAX;
                            measure(s,info,source,8070,0x2910,view,Camera{},packed,&offsets,get);
                            return std::string_view(s.reason);
                        };
                        REQUIRE(probe()=="diagnostic" && s.base==7 && s.scalar && s.matches==15);
                        REQUIRE(words==1 && maps==4 && s.slots[1].index==15);
                        unsigned dummy{};
                        REQUIRE(std::string_view(get(4,dummy))=="multiple-t25-addresses");
                        REQUIRE(std::string_view(get(16,dummy))=="outside-t25");
                        raw=1;REQUIRE(probe()=="b4-selector-mismatch");raw=0;
                        offsets.fields[0]=0x3300;REQUIRE(probe()=="outside-cbv");
                        word.view.heap=0;REQUIRE(probe()=="t25-not-upload");
                        word.view.raw=false;REQUIRE(probe()=="missing-t25-view");
                        info.truncated=true;REQUIRE(probe()=="partial-reflection");
                        REQUIRE(words==3 && maps==4);
                        std::cout<<"DXC -> t25 single word -> b4 -> four b5 transforms, reject paths OK\n";
                        continue;
                    }
                }
                if(name.find("indirect")!=name.npos) REQUIRE(!p.count && (t.address&b5::IndexBuffer));
                else if(name.find("-clamp.")!=name.npos) REQUIRE(!p.count && t.clamp==3);
                else REQUIRE(p.count==12 && p.lanes==15 && p.base.field==field && t.clamp==63 &&
                             p.base.shift==8 && p.base.mask==255 && !p.conflict);
                continue;
            }
            const bool direct=name.find("direct.dxil")!=name.npos;
            REQUIRE(a.loads==6 && a.dynamic==6 && a.bone==6 && a.t25==(direct?0:3) &&
                    a.b10==(direct?0:3) && a.times3==6 && !a.uncertain);
            REQUIRE(a.direct==(direct?6:3) && a.lanes==(direct?3:2) && a.rows==(direct?63:56));
            std::cout<<"direct="<<a.direct<<" rows="<<a.rows<<" lanes="<<a.lanes<<"\n";
            REQUIRE(info.b5Serial);
            const auto before=b5Cache.counts();
            for(unsigned n=0;n<32;++n){
                Info duplicate;
                duplicate.vs=targetVS;
                duplicate.ps=std::to_string(n);
                reflect(vs,duplicate);
                REQUIRE(duplicate.b5Reused && duplicate.b5Serial==info.b5Serial && duplicate.usage.bone==6);
            }
            auto after=b5Cache.counts();
            REQUIRE(after.unique==before.unique && after.reused==before.reused+32);
            std::cout<<"DXC serial="<<info.b5Serial<<" unique="<<after.unique<<" reused="<<after.reused<<"\n";
        }
        std::cout<<"B5 dependency summaries OK\n";
    }catch(const std::exception& error){std::cerr<<error.what()<<"\n";return 1;}
}
