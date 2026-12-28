// Synthetic DXC fixture tests/core_b5_base.hlsl built with /DCAST=1 only.
#include "core_draw_log.hpp"
#pragma comment(lib,"d3dcompiler.lib")
#include <iostream>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define TEST(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(0)
int main(int argc,char** argv)try{
    TEST(argc==3);
    std::ifstream input(argv[1],std::ios::binary);TEST(input);
    std::string code(std::istreambuf_iterator<char>(input),{});
    reshade::api::shader_desc vs{};vs.code=code.data();vs.code_size=code.size();
    corevs::Info info;info.vs=corevs::targetVS;corevs::reflect(vs,info);
    TEST(info.usage.address && info.usage.address->loads==12);
    info.weightLayout=true;
    auto life=std::make_shared<int>(0);
    coretables::View view{{{5},256,3072},3328,2,life};
    coreworld::SkinOffsets offsets{0,{0x705,0,0,0},true};
    corebones::Source source{8070,4,{1ull<<4,1ull<<8,1ull<<11,1ull<<13}};
    unsigned other=0x701,fields=0,reads=0;
    auto field=[&](unsigned n,unsigned& word){TEST(n==1-unsigned(offsets.instance));++fields;word=other;return true;};
    auto read=[&](uint64_t at,coreworld::Packed& m){
        TEST(at+48<=256+view.range.size && at==256+(7+corebones::wanted[reads%4])*48);++reads;
        m={1,0,0,4,0,1,0,6,0,0,1,3};return true;
    };
    auto probe=[&]{return corecompare::compare(info,source,8070,0x2910,view,Camera{},offsets,field,read);};
    {
        unsigned fetched=0;
        corebones::Source trainer{1010,7,{corecompare::trainerMask,0,0,0}};
        auto one=[&](uint64_t at,coreworld::Packed& m){
            TEST(at==256+(7+13)*48);++fetched;
            m={1,0,0,4,0,1,0,6,0,0,1,3};return true;
        };
        auto checkTrainer=[&](bool enabled){
            return corecompare::compare(info,trainer,1010,corecompare::trainerMask,view,Camera{},offsets,field,one,enabled);
        };
        TEST(!checkTrainer(false).pose.world && !fetched);
        auto result=checkTrainer(true);
        TEST(result.pose.world && result.pose.matches==8 && result.pose.slots[3].index==20 && fetched==1);
        trainer.lanes[0]&=~(1ull<<13);
        TEST(!checkTrainer(true).pose.world && fetched==1);
        TEST(!corecompare::compare(info,source,8070,0x2910,view,Camera{},offsets,field,read,true).pose.world && !reads);
        fields=0;
    }
    auto r=probe();
    std::cout<<"first="<<r.state<<" reads="<<reads<<" fields="<<fields<<"\n";
    TEST(std::string_view(r.state)=="same-references" && r.tested==4 && reads==4 && fields==1);
    TEST(r.pose.world && r.pose.slots[1].index==15 && r.pose.slots[1].pose.position.y==6);
    other=0x805;r=probe();
    TEST(std::string_view(r.state)=="different-references" && r.cases[1].index[8]==16 && reads==8);
    offsets.instance=1;r=probe();
    TEST(std::string_view(r.state)=="different-references" && r.cases[1].index[8]==15 && reads==12);
    CoreIdentity id;
    id.observe(64,303728,44,64,0,2,0,82758,0);id.observe(64,1665808,36,64,0,2,832656,240,0);
    corelog::weightRecords[0]={64,source};
    coreskin::Audit audit;audit.frame=42;audit.model=8070;audit.probe=4;
    audit.branches=std::make_shared<corecompare::Result>(r);
    std::filesystem::path folder(argv[2]);
    TEST(std::filesystem::create_directories(folder));
    corelog::recordHypothesis(folder.wstring()+L"/",id,42,1,audit,nullptr);
    ++corelog::weightRecords[0].source.ticket;
    corelog::recordHypothesis(folder.wstring()+L"/",id,42,2,audit,nullptr);
    std::ifstream file(folder/"core-b5-hypothesis.tsv");unsigned lines=0;
    for(std::string line;std::getline(file,line);){
        TEST(std::count(line.begin(),line.end(),'\t')==41);
        if(lines++) TEST(line.find("\t1\t1\tdifferent-references\t")!=line.npos);
    }
    TEST(lines==5 && !std::filesystem::exists(folder/"core-b5.tsv"));
    other=0x3300;r=probe();
    TEST(std::string_view(r.state)=="other-unresolved" && reads==16);
    offsets.fields[0]=0x3300;r=probe();TEST(!r.pose.world && reads==16);
    offsets.fields[0]=0x705;view.range.size=256;r=probe();TEST(!r.pose.world && reads==16);
    view.range.size=3072;info.truncated=true;r=probe();TEST(!r.pose.world && reads==16);
    info.truncated=false;
    auto bad=std::make_shared<corevs::b5::Address>(*info.usage.address);
    for(unsigned i=1;i<=bad->count;++i) if(bad->terms[i].kind==corevs::b5::Math::word) bad->rows[0]=i;
    info.usage.address=bad;
    TEST(std::string_view(probe().state)=="not-selector-only" && reads==16);
    std::cout<<"same/different refs, b10 0+1, alternate out of range, selected out of range, direct path refusal, TSV OK\n";
}catch(const std::exception& ex){std::cerr<<ex.what()<<"\n";return 1;}
