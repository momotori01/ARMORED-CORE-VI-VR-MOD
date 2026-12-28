// Standalone CPU test of the AC TEST observer. Never registers an add-on or creates a device.
#include "hud_draw_probe.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
namespace ervr { void Log(LogLevel,const char*,...){} }
using namespace ac6::passes::hudtrace;
namespace fs=std::filesystem;
#define EXPECT(x) do{if(!(x)) throw std::runtime_error(#x);}while(false)
static std::vector<std::string> fields(std::string line){
    std::vector<std::string> result;
    size_t pos=0;
    for(;;){
        size_t end=line.find('\t',pos);
        result.push_back(line.substr(pos,end-pos));
        if(end==line.npos) return result;
        pos=end+1;
    }
}
struct ArrayReader {
    api::device* dev{};
    std::array<unsigned char,128> v{},i{};
    bool canVB=true,canIB=true,fail=false,mutate=false;
    unsigned maps{};
    ac6::passes::hudgeo::Memory info(Id id){
        return {128,2,id==1?canVB:canIB};
    }
    template<class Fn> bool read(Id id,ac6::passes::hudgeo::Range range,Fn fn){
        ++maps;
        EXPECT(range.begin<range.end && range.end<=128);
        if(fail) return false;
        if(id==1 && mutate) i[6]=99;
        fn((id==1?v:i).data()+range.begin);
        return true;
    }
};
static void declarationChecks(){
    // Synthetic DXBC headers and SM4/5 DCL_CONSTANT_BUFFER declarations.
    unsigned vs[]={0x43425844,0,0,0,0,1,68,1,36,0x52444853,24,
                   0x10050,6,0x04000859,0x00208e46,0,7};
    unsigned ps[]={0x43425844,0,0,0,0,1,80,1,36,0x58454853,36,
                   0x51,9,0x07000059,0x00308e46,0,1,1,2,0};
    auto vertex=declarations(vs,sizeof vs,true),pixel=declarations(ps,sizeof ps,false);
    EXPECT(vertex.bytes[0]==112 && !vertex.bytes[1] && pixel.bytes[1]==32 && !pixel.bytes[0]);
    EXPECT(!declarations(vs,sizeof vs,false).bytes[0]);
    for(unsigned i=0;i<sizeof vs;++i) EXPECT(!declarations(vs,i,true).bytes[0]);
    ps[19]=1;EXPECT(!declarations(ps,sizeof ps,false).bytes[1]);
    ps[19]=0;ps[17]=2;EXPECT(!declarations(ps,sizeof ps,false).bytes[1]);
    vs[16]=4097;EXPECT(!declarations(vs,sizeof vs,true).bytes[0]);
    vs[13]=0x05000059;EXPECT(!declarations(vs,sizeof vs,true).bytes[0]);
    ArrayReader reader;
    auto shader=std::make_shared<Shader>();shader->vertex=vertex;shader->pixel=pixel;
    auto layout=std::make_shared<Layout>();
    layout->cbCount=2;layout->cb[0]={{0,0,0,0},0,true,true};layout->cb[1]={{1,0,1,0},0,false,true};
    State st;st.shader=shader;st.layout=layout;
    st.constants[0].direct={{1},0,UINT64_MAX};st.constants[1].direct={{2},0,UINT64_MAX};
    auto read=[&](){
        reader.maps=0;
        ac6::passes::hudgeo::Summary out{};
        inspectConstants(st,reader,out);return out.constants;
    };
    auto result=read();
    EXPECT(reader.maps==2 && result[0].bytes==64 && result[1].bytes==32);
    layout->cb[1].pixel=false;shader->pixel.bytes[0]=32;
    result=read();
    EXPECT(!reader.maps && !std::strcmp(result[0].status,"conflict") && !std::strcmp(result[1].status,"unbounded"));
    shader->pixel=pixel;st.constants[0].direct.size=32;
    EXPECT(!std::strcmp(read()[0].status,"range") && !reader.maps);
    st.constants[0].direct.size=UINT64_MAX;st.constants[0].direct.offset=256;
    EXPECT(!std::strcmp(read()[0].status,"range") && !reader.maps);
    st.constants[0].direct.offset=0;reader.canVB=false;
    EXPECT(!std::strcmp(read()[0].status,"not-upload") && !reader.maps);
    std::cout<<"PASS stripped SM5/5.1 declarations, stage, space, CB bounds, conflict, upload only, 64-byte limit\n";
}
static ac6::passes::hudgeo::Summary geometryChecks(){
    namespace geo=ac6::passes::hudgeo;
    ArrayReader reader;
    auto expect=[](const geo::Result& r,const char* status){
        EXPECT(!std::strcmp(r.status,status));
        if(std::strcmp(status,"input-xy")) EXPECT(!r.samples);
    };
    float points[][2]={{-900,-900},{-2,3},{300,500},{2.5f,0},{0,-1}};
    for(unsigned j=0;j<5;++j) std::memcpy(reader.v.data()+8+16*j,points[j],8);
    uint16_t idx[]={2,4,5,5,4,2};
    std::memcpy(reader.i.data()+6,idx,sizeof(idx));
    Buffer vb{1,8,16},ib{2,2,2};
    auto sample=[&](){return geo::measure(reader,vb,ib,true,2,6,-1);};
    auto r=sample();
    expect(r,"input-xy");
    EXPECT(r.vertices.begin==24 && r.vertices.end==88 && r.indices.begin==6 && r.indices.end==18);
    EXPECT(r.low==1 && r.high==4 && r.left==-2 && r.right==2.5f && r.top==-1 && r.bottom==3 && r.samples==6);
    auto direct=geo::measure(reader,vb,{},false,1,2,0);
    expect(direct,"input-xy");
    EXPECT(direct.vertices.begin==24 && direct.vertices.end==56 && direct.right==300 && direct.bottom==500);
    uint32_t wide[]={0,2,3};
    std::memcpy(reader.i.data()+28,wide,sizeof(wide));
    expect(geo::measure(reader,vb,{2,24,4},true,1,3,1),"input-xy");
    expect(geo::measure(reader,vb,ib,true,2,6,-3),"index-invalid");
    expect(geo::measure(reader,vb,ib,true,UINT32_MAX,6,0),"ib-range");
    expect(geo::measure(reader,vb,{2,1,2},true,2,6,0),"ib-format");
    expect(geo::measure(reader,{1,UINT64_MAX-3,8},ib,false,1,3,0),"vb-range");
    expect(geo::measure(reader,vb,ib,false,UINT32_MAX,2,0),"index-invalid");
    expect(geo::measure(reader,vb,ib,false,0,geo::maxIndices+1,0),"unsupported");
    reader.maps=0;reader.canIB=false;expect(sample(),"ib-not-upload");EXPECT(!reader.maps);
    reader.canIB=true;reader.canVB=false;expect(sample(),"vb-not-upload");EXPECT(reader.maps==1);
    reader.canVB=true;reader.fail=true;expect(sample(),"ib-map");
    reader.fail=false;reader.mutate=true;expect(sample(),"index-changed");
    reader.mutate=false;reader.i[6]=2;
    float nan=NAN;std::memcpy(reader.v.data()+24,&nan,4);expect(sample(),"nonfinite");
    geo::Constant a{},b{};
    geo::digest(a,reader.v.data(),128);
    reader.v[33]^=1;
    geo::digest(b,reader.v.data(),128);
    EXPECT(a.bytes==64 && b.bytes==64 && a.changes[2]!=b.changes[2]);
    for(unsigned j:{0,1,3}) EXPECT(a.changes[j]==b.changes[j]);
    api::descriptor_range cb{};
    cb.binding=3;cb.dx_register_index=9;cb.count=2;cb.visibility=api::shader_stage::vertex;
    cb.type=api::descriptor_type::constant_buffer;
    api::pipeline_layout_param table(1,&cb);
    auto layout=describe(1,&table);
    EXPECT(layout.cbCount==2 && layout.cb[1].slot.reg==10 && layout.cb[1].slot.binding==4 && layout.cb[1].vertex);
    cb.count=90;
    EXPECT(describe(1,&table).cbPartial && describe(1,&table).cbCount==geo::maxCB);
    State st;
    width=1920;height=1080;
    st.target={1,1920,1080,28};st.views=1;st.topology=4;
    auto shader=std::make_shared<Shader>();st.shader=shader;
    EXPECT(!uiInput(st));shader->xy=true;EXPECT(uiInput(st));
    st.target.format=24;EXPECT(!uiInput(st));
    std::cout<<"PASS referenced XY bounds, unreferenced outlier, 16/32-bit indices, direct, signed base, limits, unavailable GPU, changed indices, constants\n";
    geo::Summary summary{};summary.geometry=r;summary.count=1;summary.constants[0]=a;
    return summary;
}
static void stencilChecks(){
    using Op=api::stencil_op;
    using D=api::dynamic_state;
    stencil::Pipeline p;
    EXPECT(p.compareRead()==-1 && p.opWrite()==-1 && p.colorMask==-1);
    api::depth_stencil_desc ds{};
    ds.stencil_enable=true;ds.depth_enable=false;
    p.depth(ds);
    EXPECT(!p.opWrite() && !p.compareRead() && p.back.writeMask==255);
    ds.front_stencil_func=api::compare_op::equal;
    ds.back_stencil_func=api::compare_op::never;
    p.depth(ds);EXPECT(!p.opWrite() && p.compareRead()==1);
    ds.front_stencil_read_mask=0;
    for(unsigned op=0;op<=7;++op){
        for(auto field:{&api::depth_stencil_desc::front_stencil_fail_op,&api::depth_stencil_desc::front_stencil_depth_fail_op,
                        &api::depth_stencil_desc::front_stencil_pass_op,&api::depth_stencil_desc::back_stencil_fail_op,
                        &api::depth_stencil_desc::back_stencil_depth_fail_op,&api::depth_stencil_desc::back_stencil_pass_op}){
            auto test=ds;test.*field=Op(op);p.depth(test);
            EXPECT(p.opWrite()==int(op!=0) && !p.compareRead());
            test.front_stencil_write_mask=test.back_stencil_write_mask=0;p.depth(test);
            EXPECT(!p.opWrite());
            test.front_stencil_write_mask=test.back_stencil_write_mask=255;test.stencil_enable=false;
            p.depth(test);EXPECT(!p.opWrite());
        }
    }
    api::blend_desc blend{};
    for(unsigned mask=0;mask<=16;++mask){
        blend.render_target_write_mask[0]=uint8_t(mask);p.blend(blend);
        EXPECT(p.colorMask==(mask<=15?int(mask):-1));
    }
    stencil::References refs;
    D states[]={D::front_stencil_reference_value,D::primitive_topology,D::back_stencil_reference_value};
    uint32_t values[]={9,4,121};
    refs.observe(3,states,values);EXPECT(refs.front==9 && refs.back==121);
    refs.observe(1,states+1,values+1);EXPECT(refs.front==9 && refs.back==121);
    refs.observe(1,states,values);EXPECT(refs.front==9 && refs.back==-1);
    refs.observe(1,states+2,values+2);EXPECT(refs.front==-1 && refs.back==121);
    values[2]=256;refs.observe(3,states,values);EXPECT(refs.front==9 && refs.back==-1);
    refs.observe(3,states,nullptr);EXPECT(refs.front==-1 && refs.back==-1);
    std::cout<<"PASS separate stencil references, all 48 face/op cases, mask suppression, comparison, RGBA masks\n";
}
static void distanceChecks(){
    constexpr auto probe=huddelta::Mode::distanceProbe;
    std::vector<Record> rows(130);
    auto layout=std::make_shared<Layout>();
    layout->readOnlyRanges=true;layout->count=4;layout->slots[0]={2,0,0,0};
    for(unsigned i=0;i<130;++i){
        auto& r=rows[i];
        r.target={209,1920,1080,28};r.list=13;r.ordinal=i+1;
        if(i<109 || i>111)continue;
        const bool text=i==110;
        r.layout=layout;r.depth=17;r.views=r.instances=1;r.topology=4;r.kind="indexed";
        r.count=i==109?114:text?24:102;
        r.observed={1,0,0,0,0};r.vb[0]={4,0,text?20u:16u};r.ib={5,0,2};
        r.pushed[0]={{216,2048,2048,61},1};
        auto shader=std::make_shared<Shader>();r.shader=shader;
        shader->xy=true;shader->id=text?3086:3323;
        shader->inputs=text?"SV_Position0@0:0:16;COLOR0@0:8:28;TEXCOORD0@0:12:16":
                            "SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28";
        shader->vertex={"sm4-5",{text?64u:1536u,0}};shader->pixel={"sm4-5",{0,0}};
        shader->output.colorMask=15;shader->depthWrite=shader->output.depthEnable=shader->output.enable=0;
        auto summary=std::make_shared<ac6::passes::hudgeo::Summary>();r.summary=summary;
        summary->count=1;
        auto& cb=summary->constants[0];
        cb.buffer=212;cb.bytes=64;cb.status="observed";
        static constexpr std::array<unsigned,4> profile[]{
            {0x69691905u,0x8a2ccd36u,0x4e176b8du,0x8867cab7u},
            {0x69691905u,0x8a97f865u,0x89c826d7u,0xa7ed6f29u},
            {0xbdda7618u,0x69691905u,0xf047c725u,0x91819477u}};
        cb.changes=profile[i-109];
        EXPECT(deltaBoundary(r,i+1,probe));
        EXPECT(!deltaBoundary(r,i+1,huddelta::Mode::group));
        cb.changes[3]^=1;EXPECT(!deltaBoundary(r,i+1,probe));cb.changes[3]^=1;
    }
    EXPECT(validatedPair(rows,probe) && !validatedPair(rows));
    {
        auto sample=rows;
        distanceTailEnabled=true;
        EXPECT(!validatedPair(sample,probe));
        auto& close=sample[112];close=sample[111];close.ordinal=113;
        close.count=60;close.vb[0].stride=12;
        auto ps=std::make_shared<Shader>(*close.shader);close.shader=ps;
        ps->id=3313;ps->blend=1;ps->inputs="SV_Position0@0:0:16;COLOR0@0:8:28";
        auto cb=std::make_shared<ac6::passes::hudgeo::Summary>(*close.summary);close.summary=cb;
        cb->constants[0].changes={0x431f7594u,0x59c5a208u,0xc7eb2cf1u,0x03eb17f5u};
        EXPECT(validatedPair(sample,probe,9847));
        for(auto& row:sample)row.ordinal+=5;
        EXPECT(validatedPair(sample,probe));
        cb->constants[0].changes[2]^=1;EXPECT(!validatedPair(sample,probe));cb->constants[0].changes[2]^=1;
        ++close.ordinal;EXPECT(!validatedPair(sample,probe));--close.ordinal;
        auto blocked=std::make_shared<ac6::passes::hudgeo::Summary>(*sample[111].summary);
        blocked->constants[0].status="range";blocked->constants[0].bytes=0;blocked->constants[0].offset=64256;
        blocked->b0Capacity=65536;blocked->b0Bound=UINT64_MAX;blocked->b0Declared=1536;blocked->b0Effective=1536;
        sample[111].summary=blocked;
        EXPECT(!validatedPair(sample,probe,10056));
        distanceTailEnabled=false;
        EXPECT(!validatedPair(sample,probe) && !deltaBoundary(close,113,probe));
        std::puts("PASS #112 dual end, shifted ordinal, missing b0 and invalid #113");
    }
    auto change=[&](unsigned rank,unsigned block,unsigned v){
        auto& r=rows[rank-1];
        auto summary=std::make_shared<ac6::passes::hudgeo::Summary>(*r.summary);
        summary->constants[0].changes[block]=v;r.summary=summary;
    };
    change(110,2,0x743c0a4bu);EXPECT(!validatedPair(rows,probe));
    change(111,2,0xc8b29e13u);EXPECT(!validatedPair(rows,probe));
    change(112,2,0xd6f029a0u);EXPECT(validatedPair(rows,probe));
    change(110,3,0xf7b4d277u);EXPECT(!validatedPair(rows,probe));
    change(111,3,0x6b939809u);EXPECT(validatedPair(rows,probe));
    change(111,3,0x8cf7f589u);EXPECT(!validatedPair(rows,probe));
    change(110,3,0x2c0b8bf7u);EXPECT(validatedPair(rows,probe));
    change(110,2,0x00910548u);change(111,2,0x3a06d8b2u);
    EXPECT(!validatedPair(rows,probe));
    change(112,2,0xf047c725u);EXPECT(validatedPair(rows,probe));
    std::cout<<"PASS F9740 and prior CB variants; cross-draw mixtures rejected\n";
    for(auto& r:rows)r.ordinal+=18;
    EXPECT(validatedPair(rows,probe));
    auto r=rows[110];
    rows[110].ordinal++;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[110].pushed[0].surface.format=28;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[110].observed.pass=1;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[110].count=18;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[110].list=20;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[110].depth++;EXPECT(!validatedPair(rows,probe));rows[110]=r;
    rows[109]=r;EXPECT(!validatedPair(rows,probe));
    std::cout<<"PASS relative distance ranks, negative command/atlas/CB witnesses\n";
}
static void soloChecks(const std::vector<Record>& full,huddelta::Mode mode){
    unsigned observed=0;
    EXPECT(validatedPair(full,mode,0,nullptr,0,&observed) && observed==130);
    auto rows=full;
    rows.resize(112);
    EXPECT(!validatedPair(rows,mode,0,nullptr,0,&observed) && !observed);
    constexpr unsigned counts[]{30,60,6,87,2760,6,87,360,6,6,108,6,6,6,6,6,6,6,6};
    constexpr unsigned strides[]{16,12,12,8,16,12,8,16,20,20,16,12,20,20,12,12,20,20,12};
    for(unsigned i=0;i<19;++i){
        auto& r=rows[i+93];r.depth=17;r.topology=4;r.views=1;r.instances=i?1:4;
        r.kind=(i==2 || i==5 || i==11 || i==14 || i==15 || i==18)?"draw":"indexed";
        r.count=counts[i];r.vb[0]={4,0,strides[i]};
        auto s=std::make_shared<Shader>();r.shader=s;
        s->xy=true;s->depthWrite=s->output.depthEnable=0;
        s->output.enable=(i>=2 && i<=7);s->blend=i!=3 && i!=6;
        s->output.colorMask=i==2 || i==3 || i==5 || i==6?0:15;
        if(i>1)continue;
        s->inputs=i?"SV_Position0@0:0:16;COLOR0@0:8:28":"SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28";
        s->vertex={"sm4-5",{1536,0}};
        auto summary=std::make_shared<ac6::passes::hudgeo::Summary>();r.summary=summary;
        summary->count=1;
        auto& cb=summary->constants[0];cb.status="observed";cb.buffer=212;cb.bytes=64;cb.offset=50688+i*1024;
        if(i)cb.changes={0x431f7594u,0x59c5a208u,0xc7eb2cf1u,0x03eb17f5u};
        else cb.changes={0x69691905u,0x8f225226u,0x1554e33fu,0x89774e0du};
    }
    EXPECT(validatedPair(rows,mode,0,nullptr,0,&observed) && observed==112);
    EXPECT(validatedPair(rows,mode,0,nullptr,0,nullptr,112));
    EXPECT(!validatedPair(rows,mode,0,nullptr,0,nullptr,130));
    EXPECT(!validatedPair(full,mode,0,nullptr,0,nullptr,112));
    EXPECT(!validatedPair(rows) && !validatedPair(rows,huddelta::Mode::distanceProbe) &&
           !validatedPair(rows,huddelta::Mode::group));
    for(unsigned i=93;i<112;++i){
        ++rows[i].count;EXPECT(!validatedPair(rows,mode));--rows[i].count;
        ++rows[i].ordinal;EXPECT(!validatedPair(rows,mode));--rows[i].ordinal;
        if(i>94)continue;
        auto copy=std::make_shared<ac6::passes::hudgeo::Summary>(*rows[i].summary);
        copy->constants[0].changes[2]^=1;rows[i].summary=copy;EXPECT(!validatedPair(rows,mode));
        copy->constants[0].changes[2]^=1;
    }
    rows.pop_back();EXPECT(!validatedPair(rows,mode));
}
static std::vector<Record> gaugeChecks(){
    constexpr auto probe=huddelta::Mode::gaugeText;
    std::vector<Record> rows(130);
    auto layout=std::make_shared<Layout>();
    layout->readOnlyRanges=true;layout->count=4;layout->slots[0]={2,0,0,0};
    for(unsigned i=0;i<130;++i){
        auto& r=rows[i];
        r.target={209,1920,1080,28};r.list=13;r.ordinal=i+1;
        if(i<30 || i>32)continue;
        const bool text=i<32;
        r.layout=layout;r.depth=17;r.views=r.instances=1;r.topology=4;r.kind="indexed";
        r.count=text?30:312;
        r.observed={1,0,0,0,0};r.vb[0]={4,0,text?20u:16u};r.ib={5,0,2};
        if(text)r.pushed[0]={{216,2048,2048,61},1};
        else r.pushed[0]={{240,128,160,28},1};
        auto shader=std::make_shared<Shader>();r.shader=shader;
        shader->xy=true;shader->id=text?3086:3323;
        shader->inputs=text?"SV_Position0@0:0:16;COLOR0@0:8:28;TEXCOORD0@0:12:16":
                            "SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28";
        shader->vertex={"sm4-5",{text?64u:1536u,0}};shader->pixel={"sm4-5",{0,0}};
        shader->output.colorMask=15;shader->depthWrite=shader->output.depthEnable=shader->output.enable=0;
        auto summary=std::make_shared<ac6::passes::hudgeo::Summary>();r.summary=summary;
        summary->count=1;
        auto& cb=summary->constants[0];
        cb.buffer=212;cb.bytes=64;cb.status="observed";
        cb.offset=16384+(i-30)*512;
        cb.changes={0x69691905u,text?0x09f95e25u:0x1be9ece7u,0x3eb0a35du,0x40c1b7d2u};
        EXPECT(deltaBoundary(r,i+1,probe));
        EXPECT(!deltaBoundary(r,i==30?32:31,probe));
        cb.offset+=256;EXPECT(!deltaBoundary(r,i+1,probe));cb.offset-=256;
        cb.changes[3]^=1;EXPECT(deltaBoundary(r,i+1,probe)==!text);cb.changes[3]^=1;
    }
    EXPECT(validatedPair(rows,probe) && !validatedPair(rows) && !validatedPair(rows,huddelta::Mode::distanceProbe));
    for(auto& r:rows)r.ordinal+=18;
    EXPECT(validatedPair(rows,probe));
    soloChecks(rows,probe);
    auto r=rows[31];
    rows[31].pushed[0].surface.handle++;EXPECT(!validatedPair(rows,probe));rows[31]=r;
    rows[31].ordinal++;EXPECT(!validatedPair(rows,probe));rows[31]=r;
    rows[31].instances=2;EXPECT(!validatedPair(rows,probe));rows[31]=r;
    auto cb=std::make_shared<ac6::passes::hudgeo::Summary>(*r.summary);
    rows[31].summary=cb;cb->constants[0].buffer++;EXPECT(!validatedPair(rows,probe));rows[31]=r;
    rows[32].count=306;EXPECT(!validatedPair(rows,probe));rows[32].count=312;
    auto save=rows[29];rows[29]=r;EXPECT(!validatedPair(rows,probe));rows[29]=save;
    std::cout<<"PASS gauge text candidates: separate offsets, same font and buffer, closing batch, duplicate rejection\n";
    return rows;
}
static void bandChecks(const std::vector<Record>& digits){
    constexpr auto mode=huddelta::Mode::gaugeBands;
    std::vector<Record> rows(130);
    auto layout=std::make_shared<Layout>();
    layout->readOnlyRanges=true;layout->count=4;layout->slots[0]={2,0,0,0};
    for(unsigned i=0;i<rows.size();++i){
        auto& r=rows[i];r.target={209,1920,1080,28};r.list=13;r.ordinal=i+11;
        if(i<22 || i>30)continue;
        const unsigned rank=i+1;
        const bool text=rank==26 || rank==27 || rank==31;
        const bool direct=rank==24 || rank==25 || rank==29 || rank==30;
        r.layout=layout;r.depth=17;r.views=r.instances=1;r.topology=4;r.kind=direct?"draw":"indexed";
        r.count=direct?6:text && rank!=31?12:30;
        r.observed={1,0,0,0,0};r.vb[0]={4,0,text?20u:direct?12u:16u};r.ib={5,0,2};
        if(text)r.pushed[0]={{216,2048,2048,61},1};
        else r.pushed[0]={{rank<=24?220u:rank==25?221u:rank<=29?222u:223u,
                           rank<=25?640u:rank<=29?384u:480u,64,28},1};
        auto shader=std::make_shared<Shader>();r.shader=shader;
        shader->xy=true;shader->id=text?3086:direct?3352:3308;shader->blend=1;
        shader->inputs=text?"SV_Position0@0:0:16;COLOR0@0:8:28;TEXCOORD0@0:12:16":
                       direct?"SV_Position0@0:0:16;COLOR1@0:8:30":"SV_Position0@0:0:16;COLOR0@0:8:28;COLOR1@0:12:28";
        shader->vertex={"sm4-5",{direct?2304u:64u,0}};shader->pixel={"sm4-5",{0,0}};
        shader->output.colorMask=15;shader->depthWrite=shader->output.depthEnable=shader->output.enable=0;
        auto summary=std::make_shared<ac6::passes::hudgeo::Summary>();r.summary=summary;
        summary->count=1;
        auto& cb=summary->constants[0];cb.buffer=212;cb.bytes=64;cb.status="observed";
        cb.offset=12288+(rank-23)*512;
        constexpr std::array<unsigned,4> keys[]{
            {0x69691905u,0x0973924bu,0xe30f7d5bu,0xeb42da8bu},
            {0x69691905u,0x8a97f865u,0xba77ddadu,0xc748a693u},
            {0x69691905u,0x09d90a7au,0xba89e920u,0x6bce3416u},
            {0x69691905u,0x09f95e25u,0x1e03b6b7u,0x488931f0u},
            {0x69691905u,0x09f95e25u,0x1e03b6b7u,0x488931f0u},
            {0x69691905u,0x895ac3e5u,0x0ec1ccd7u,0x1769a409u},
            {0x69691905u,0x09d90a7au,0xd0a7d959u,0xdbafcb91u},
            {0x69691905u,0x8a97f865u,0xb744c9f9u,0xef987c9du},
            {0x69691905u,0x09f95e25u,0x3eb0a35du,0x40c1b7d2u}};
        cb.changes=keys[rank-23];
        EXPECT(deltaBoundary(r,rank,mode));
        cb.changes[3]^=1;EXPECT(!deltaBoundary(r,rank,mode));cb.changes[3]^=1;
    }
    EXPECT(validatedPair(rows,mode) && !validatedPair(rows,huddelta::Mode::gaugeText));
    soloChecks(rows,mode);
    std::cout<<"PASS solo 112-command gauge modes, all 19 tail counts, stamps, changed profile rejected\n";
    for(unsigned i=22;i<=30;++i){
        auto save=rows[i];
        rows[i].ordinal++;EXPECT(!validatedPair(rows,mode));rows[i]=save;
        rows[i].observed.pass=1;EXPECT(!validatedPair(rows,mode));rows[i]=save;
        rows[i].pushed[0].surface.width=956;EXPECT(!validatedPair(rows,mode));rows[i]=save;
        rows[i].kind="indirect";EXPECT(!validatedPair(rows,mode));rows[i]=save;
    }
    gaugeJointEnabled=true;
    EXPECT(!validatedPair(rows,mode));
    for(unsigned i=31;i<=32;++i){
        rows[i]=digits[i];
        rows[i].ordinal=i+11;
    }
    EXPECT(validatedPair(rows,mode));
    soloChecks(rows,mode);
    for(unsigned i=22;i<=32;++i){
        auto old=rows[i];
        rows[i].ordinal++;EXPECT(!validatedPair(rows,mode));rows[i]=old;
        rows[i].list++;EXPECT(!validatedPair(rows,mode));rows[i]=old;
        rows[i].observed.pass=1;EXPECT(!validatedPair(rows,mode));rows[i]=old;
    }
    rows[31].pushed[0].surface.handle++;
    EXPECT(!validatedPair(rows,mode));
    gaugeJointEnabled=false;
    EXPECT(validatedPair(rows,mode));
    std::cout<<"PASS joint gauge mode: 11 commands, both profiles, wrong lists and cross-font rejection\n";
    rows[21]=rows[26];EXPECT(!validatedPair(rows,mode));
    std::cout<<"PASS gauge bands: nine commands, intervening draw, missing state and CB changes rejected\n";
}
static void statusChecks(){
    auto shader=std::make_shared<Shader>();shader->id=45;shader->vertex={"sm4-5",{64,0}};
    auto layout=std::make_shared<Layout>();layout->cbCount=1;layout->cb[0]={{0,0,0,0},0,true,true};
    State st;st.shader=shader;st.layout=layout;st.vb[0].stride=16;st.epoch=61;
    st.constants[0].direct={{1},0,UINT64_MAX};
    ArrayReader reader;
    const float transform[]{1.f/960,0,0,0,0,-1.f/540,0,-.5f};
    std::memcpy(reader.v.data()+32,transform,sizeof transform);
    auto read=[&](){
        reader.maps=0;
        auto s=std::make_shared<ac6::passes::hudgeo::Summary>();
        inspectConstants(st,reader,*s);
        return s;
    };
    auto base=read();EXPECT(reader.maps==1 && !base->geometry.originCount);
    gaugeOrigins=true;
    auto s=read();EXPECT(reader.maps==1 && s->geometry.originCount==1 && s->constants[0].changes==base->constants[0].changes);
    auto h=s->geometry.origins[0];EXPECT(h.offset==32 && h.x==960 && h.y==810);
    st.epoch=60;EXPECT(!read()->geometry.originCount);
    st.epoch=62;EXPECT(read()->geometry.originCount==1);
    reader.canVB=false;EXPECT(!read()->geometry.originCount && reader.maps==0);
    reader.canVB=true;layout->cbPartial=true;EXPECT(!read()->geometry.originCount);
    layout->cbPartial=false;reader.fail=true;EXPECT(!read()->geometry.originCount);
    reader.fail=false;st.constants[0].direct.size=32;EXPECT(!read()->geometry.originCount && !reader.maps);
    std::vector<Record> data(1);auto& r=data[0];
    r.target={17,1920,1080,28};r.views=1;r.shader=shader;r.vb[0].stride=16;
    r.summary=s;r.list=12;r.ordinal=23;r.count=30;
    auto path=fs::current_path()/(L"status-check-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    EXPECT(fs::create_directory(path));auto dir=path.wstring()+L"\\";
    EXPECT(saveGaugeOrigins(dir,17,123,true,data) && !saveGaugeOrigins(dir,17,123,true,data));
    std::ifstream f(path/L"gauge-origins-17.tsv");std::string line;
    EXPECT(std::getline(f,line) && line=="# coreFrame=17\tqpc=123\tmatched=1\trows=1");
    EXPECT(std::getline(f,line) && fields(line).size()==11);
    EXPECT(std::getline(f,line) && fields(line)[7]=="960" && fields(line)[8]=="810");
    EXPECT(!std::getline(f,line));
    {std::ofstream stop(path/L"inspect.stop");}
    EXPECT(!saveGaugeOrigins(dir,18,124,false,data) && !fs::exists(path/L"gauge-origins-18.tsv"));
    gaugeOrigins=false;
    std::puts("PASS status origin hypothesis, no new maps, unchanged digest, bounds, immutable output and stop");
}
int main() try{
    statusChecks();
    bandChecks(gaugeChecks());
    distanceChecks();
    BlendEvidence evidence;
    EXPECT(evidence.rgbOp==-1 && evidence.atoc==-1);
    api::blend_desc desc{};
    desc.source_color_blend_factor[0]=api::blend_factor::source_alpha;
    desc.dest_color_blend_factor[0]=api::blend_factor::one;
    desc.dest_alpha_blend_factor[0]=api::blend_factor::one_minus_source_alpha;
    desc.alpha_blend_op[0]=api::blend_op::max;
    desc.logic_op_enable[1]=true;
    evidence.record(desc);
    EXPECT(evidence.rgbSrc==6 && evidence.rgbDst==1 && evidence.rgbOp==0);
    EXPECT(evidence.alphaSrc==1 && evidence.alphaDst==7 && evidence.alphaOp==4);
    EXPECT(evidence.logic==-1 && evidence.atoc==0);
    desc.logic_op_enable[0]=desc.alpha_to_coverage_enable=true;
    evidence.record(desc);
    EXPECT(evidence.logic==int(desc.logic_op[0]) && evidence.atoc==1);
    observation::Events events;
    EXPECT(!events.allowed());events.reset();EXPECT(events.allowed());
    observation::Query query{1,api::query_type::occlusion,7};
    events.query(true,query);EXPECT(!events.allowed());events.query(false,query);
    events.query(false,{1,api::query_type::timestamp,1});EXPECT(events.allowed());
    api::resource outputs[]={{0},{5}},counters[]={{3},{0}},empty[]={{0},{0}};
    events.streams(1,2,outputs,counters);EXPECT(events.outputs==6 && !events.allowed());
    events.streams(1,2,empty,nullptr);EXPECT(events.allowed());
    events.beginPass();EXPECT(!events.allowed());events.endPass();EXPECT(events.allowed());
    events.query(false,query);EXPECT(events.bad);events.reset();events.bundle();EXPECT(!events.allowed());
    events.reset();
    api::descriptor_range probeRange{};probeRange.type=api::descriptor_type::constant_buffer;probeRange.count=1;
    api::pipeline_layout_param probeTable(1,&probeRange);
    EXPECT(describe(1,&probeTable).readOnlyRanges);
    probeRange.type=api::descriptor_type::buffer_unordered_access_view;
    EXPECT(!describe(1,&probeTable).readOnlyRanges);
    std::cout<<"PASS passive query, SO counters, render pass, secondary, layout and UAV checks\n";
    stencilChecks();
    declarationChecks();
    {
        EXPECT(!prefixEpoch(61));
        prefixAudit=gaugeOrigins=deltaEnabled=gaugeStagesEnabled=true;
        EXPECT(!prefixEpoch(61));
        gaugeJointEnabled=true;
        EXPECT(prefixEpoch(61) && prefixEpoch(62) && !prefixEpoch(60) && !prefixEpoch(0x80000001u));
        prefixAudit=gaugeOrigins=deltaEnabled=gaugeStagesEnabled=gaugeJointEnabled=false;
        PrefixOrder tracker;
        tracker.clear(321,90,true,true);
        tracker.clear(123,80,true,true);
        tracker.bind(123,80);
        tracker.clear(123,81,false,true);
        tracker.first(123,false,false);
        tracker.clear(123,80,true,true);
        PrefixOrder::Evidence report{};
        tracker.append(report,12);
        EXPECT(report.list==12 && report.candidates==1 && report.clearCount==2 &&
               report.full==1 && report.zero==1 && report.sameView==1 &&
               report.beforeBind==1 && report.afterBind==1 && !report.overflow && !report.badHistory);
        tracker.append(report,13);
        EXPECT(report.candidates==2);
        tracker={};
        for(unsigned i=0;i<9;++i)tracker.clear(123,80,true,false);
        tracker.first(123,true,true);
        EXPECT(tracker.evidence.overflow && tracker.evidence.badHistory && tracker.evidence.pass &&
               !tracker.evidence.zero && !tracker.evidence.beforeBind);
        State seen{};
        seen.prefix=tracker;seen.clear(62);
        EXPECT(!seen.prefix.target && !seen.prefix.used);
        std::cout<<"PASS opt-in prefix order, partial clear, ambiguous view, overflow, epochs\n";
    }
    auto summary=geometryChecks();
    static_assert(MaxList<MaxRows);
    constexpr Surface hud{0x123456789aULL,1920,1080,28};
    constexpr Surface back{0x3333333333ULL,1920,1080,24};
    constexpr Surface atlas{0x7733112200ULL,256,512,28};
    EXPECT(nextSample(3,true)==4 && nextSample(59,true)==60 && nextSample(60,true)==61);
    EXPECT(!nextSample(3,false) && !nextSample(61,true));
    EXPECT(!draw(nullptr,3,1,0,0) && !indexed(nullptr,6,1,0,0,0));
    EXPECT(!whole(nullptr,{1},{2}) && !indirect(nullptr,api::indirect_command::dispatch,{3},0,1,0));
    api::descriptor_range range{};
    range.binding=4;range.dx_register_index=8;range.count=2;range.dx_register_space=3;
    range.visibility=api::shader_stage::pixel;range.type=api::descriptor_type::shader_resource_view;
    api::pipeline_layout_param root(1,&range);
    auto slots=describe(1,&root);
    EXPECT(slots.count==2 && slots.slots[1].reg==9 && slots.slots[1].binding==5 && !slots.partial);
    range.visibility=api::shader_stage::vertex;
    EXPECT(!describe(1,&root).count);
    range.visibility=api::shader_stage::pixel;range.count=UINT32_MAX;
    EXPECT(describe(1,&root).partial && describe(1,&root).count==MaxSlots);
    cache.view(1,atlas);cache.view(2,hud);
    cache.write({7,1},cache.lookup(1));cache.write({7,2},cache.lookup(2));
    cache.copy({9,18},{7,1},2);
    cache.views.erase(1);
    EXPECT(cache.lookup({9,18}).surface.handle==atlas.handle);
    cache.copy({9,19},{9,18},2);
    EXPECT(!cache.lookup({9,19}).surface.handle);
    cache.copy({9,19},{7,2},1);
    EXPECT(cache.lookup({9,19}).surface.handle==hud.handle);
    std::cout<<"PASS layout bounds, shader visibility, SRV copy, overlap invalidation\n";
    State s{};
    s.clear(4);width=1920;height=1080;
    s.target=hud;s.views=1;s.layout=std::make_shared<Layout>(slots);
    s.tables[0]={9,14};s.vb[0]={7,300,24};s.ib={8,10,2};s.topology=4;
    auto ui=std::make_shared<Shader>();
    ui->xy=true;ui->vertex={"sm4-5",{112,0}};ui->pixel={"sm51",{0,32}};ui->depthWrite=0;ui->stencilWrite=1;
    ui->inputs="POSITION0@0:0:16;TEXCOORD0@0:8:16";ui->id=19;ui->blend=1;
    s.shader=ui;
    api::depth_stencil_desc ds{};
    ds.depth_enable=false;ds.stencil_enable=true;
    ds.front_stencil_func=api::compare_op::equal;ds.back_stencil_func=api::compare_op::greater;
    ds.front_stencil_fail_op=api::stencil_op::zero;ds.front_stencil_depth_fail_op=api::stencil_op::replace;
    ds.front_stencil_pass_op=api::stencil_op::increment_saturate;
    ds.back_stencil_fail_op=api::stencil_op::decrement_saturate;ds.back_stencil_depth_fail_op=api::stencil_op::invert;
    ds.back_stencil_pass_op=api::stencil_op::increment;
    ds.front_stencil_read_mask=5;ds.front_stencil_write_mask=6;
    ds.back_stencil_read_mask=10;ds.back_stencil_write_mask=11;
    ds.front_stencil_reference_value=33;ds.back_stencil_reference_value=44;
    ui->output.depth(ds);api::blend_desc color{};color.render_target_write_mask[0]=7;ui->output.blend(color);
    EXPECT(!note(&s,"indexed",12,1,4,-2,0));
    api::dynamic_state states[]={api::dynamic_state::front_stencil_reference_value,api::dynamic_state::back_stencil_reference_value};
    uint32_t values[]={117,118};s.refs.observe(2,states,values);
    EXPECT(!note(&s,"indexed",6,1,16,0,0));
    values[0]=9;s.refs.observe(1,states,values);
    s.target=back;
    auto blend=std::make_shared<Shader>();blend->id=20;blend->ps="GXSimple_BlendUI_SDR2SDR_F";
    s.shader=blend;
    EXPECT(!note(&s,"draw",3,1,0,0,0));
    EXPECT(s.rows.size()==3 && s.rows[0].shader->id==19 && s.rows[2].shader->id==20);
    s.rows[0].summary=std::make_shared<ac6::passes::hudgeo::Summary>(summary);
    auto blocked=summary;blocked.geometry={};blocked.geometry.status="ib-not-upload";
    s.rows[1].summary=std::make_shared<ac6::passes::hudgeo::Summary>(blocked);
    collect(s);
    EXPECT(frame.size()==3 && frame[0].pushed[0].surface.handle==atlas.handle);
    EXPECT(frame[2].pushed[1].surface.handle==hud.handle);
    cache.live.erase(atlas.handle);
    cache.view(3,atlas);
    EXPECT(!cache.lookup({9,18}).surface.handle);
    EXPECT(frame[0].pushed[0].surface.handle==atlas.handle);
    auto dir=fs::current_path()/(L"hud-observer-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    fs::create_directory(dir);
    auto folder=dir.wstring()+L"\\";
    EXPECT(save(folder,4,700,123,back.handle,false,frame,0));
    EXPECT(!save(folder,4,700,123,back.handle,false,frame,0));
    std::ifstream f(dir/L"hud-passes-700.tsv");
    std::string line;
    EXPECT(std::getline(f,line) && line.find("coreFrame=700")!=line.npos && line.find("rows=3")!=line.npos);
    EXPECT(std::getline(f,line));auto header=fields(line);
    std::array<std::vector<std::string>,3> data;
    for(auto& row:data){
        EXPECT(std::getline(f,line) && line.find("123456789a")==line.npos);
        row=fields(line);
        EXPECT(row.size()==header.size());
    }
    auto field=[&](unsigned row,const char* name){
        return data[row].at(size_t(std::find(header.begin(),header.end(),name)-header.begin()));
    };
    EXPECT(field(0,"geometry")=="input-xy" && field(0,"minX")=="-2" && field(0,"maxY")=="3");
    EXPECT(field(0,"vsCB01")=="sm4-5:112:0" && field(0,"psCB01")=="sm51:0:32");
    EXPECT(field(0,"psoDepthWrite")=="0" && field(0,"psoStencilMaskWrite")=="1" && field(2,"vsCB01").empty());
    EXPECT(field(1,"geometry")=="ib-not-upload" && field(1,"minX").empty() && field(2,"geometry").empty());
    EXPECT(data[0][3]==data[1][3] && data[0][3]!=data[2][3]);
    EXPECT(data[0][4]=="56789a" && data[0][7]=="28" && data[2][8]=="1");
    EXPECT(data[0][19]=="24" && data[0][25]=="2" && data[0][29]=="-2");
    EXPECT(header.size()==81 && header[60]=="boundPixelSRVs");
    EXPECT(field(2,"boundPixelSRVs").find("t9.3="+data[0][3]+":1920x1080:28")!=line.npos);
    EXPECT(field(0,"frontRef")=="-1" && field(0,"backRef")=="-1" && field(2,"frontRef").empty());
    EXPECT(field(1,"frontRef")=="117" && field(1,"backRef")=="118");
    EXPECT(field(1,"stencilEnable")=="1" && field(1,"depthEnable")=="0" && field(1,"depthFunc")=="1");
    EXPECT(field(1,"rt0WriteMask")=="7" && field(1,"psoStencilOpWrite")=="1" && field(1,"psoStencilCompareRead")=="1");
    EXPECT(field(1,"frontFunc")=="2" && field(1,"frontFail")=="1" && field(1,"frontDepthFail")=="2" && field(1,"frontPass")=="3");
    EXPECT(field(1,"backFunc")=="4" && field(1,"backFail")=="4" && field(1,"backDepthFail")=="5" && field(1,"backPass")=="6");
    EXPECT(field(1,"frontReadMask")=="5" && field(1,"frontWriteMask")=="6" && field(1,"backReadMask")=="10" && field(1,"backWriteMask")=="11");
    std::cout<<"PASS individual draws, VB/IB offsets, full-screen composite reads HUD target, TSV, immutable publication\n";
    s.clear(60);EXPECT(!s.layout && !s.shader && !s.vb[0].id && !s.tables[0].heap && s.rows.empty());
    EXPECT(s.refs.front==-1 && s.refs.back==-1);
    s.target={123,32,32,10};s.views=1;s.depth=42;
    EXPECT(!note(&s,"draw",3,1,0,0,0) && s.rows.empty());
    s.target=hud;
    for(unsigned j=0;j<MaxList+11;++j) note(&s,"draw",3,1,j,0,0);
    frame.clear();lists=dropped=overwritten=0;
    collect(s);
    EXPECT(frame.size()==MaxList && dropped==11 && frame.front().first==11 && frame.back().first==MaxList+10);
    collect(s);collect(s);
    EXPECT(frame.size()==MaxRows && dropped==3*(MaxList+11)-MaxRows);
    EXPECT(frame[(overwritten+MaxRows-1)%MaxRows].first==MaxList+10);
    std::cout<<"PASS reset, exclusions, bounded list and frame retain the latest compositor\n";
    auto used=reserved.load();
    {
        State limited;
        reserved=Budget;
        EXPECT(!limited.append("draw") && limited.dropped==1 && limited.rows.empty());
        reserved=used;
    }
    EXPECT(reserved==used);
    std::cout<<"PASS 8 MiB command-list record budget, record size="<<sizeof(Record)<<"\n";
    // Paused operation uses the original learning pass exactly once and
    // cannot arm slot 61 until a separate, confirmed seat Present.
    watching=true;epoch=0;dropped=overwritten=0;frame.clear();
    present(folder,88,back.handle,1920,1080,710,110,59,true,false,true,true);
    EXPECT(epoch==60);
    Record warm{};warm.target=hud;warm.kind="draw";warm.views=1;
    frame.push_back(warm);
    present(folder,88,back.handle,1920,1080,711,111,60,true,false,true,true);
    EXPECT(watching && !epoch && !matchedCore && fs::exists(dir/L"hud-passes-711.tsv"));
    present(folder,88,back.handle,1920,1080,779,202,60,true,false,true);
    EXPECT(watching && epoch==61 && !fs::exists(dir/L"hud-passes-779.tsv"));
    present(folder,88,back.handle,1920,1080,780,203,61,false,false,false);
    EXPECT(!epoch && !watching && !matchedCore && !fs::exists(dir/L"hud-passes-780.tsv"));
    watching=true;
    present(folder,88,back.handle,1920,1080,781,204,59,true,false,true,true);
    present(folder,88,back.handle,1920,1080,782,205,60,true,false,true,true);
    EXPECT(!watching && !epoch);
    std::cout<<"PASS delayed arm after learning, no stale epoch, absent warmup and interrupted seat rejected\n";
    watching=true;
    present(folder,88,back.handle,1920,1080,800,101,59,true,false,true);
    EXPECT(epoch==60);
    present(folder,88,back.handle,1920,1080,801,102,60,true,false,false);
    EXPECT(!epoch && !watching && !fs::exists(dir/L"hud-passes-801.tsv"));
    watching=true;
    present(folder,88,back.handle,1920,1080,802,103,59,true,false,true);
    EXPECT(epoch==60);
    {std::ofstream stopFile(dir/L"inspect.stop");}
    present(folder,88,back.handle,1920,1080,803,104,60,true,false,true);
    EXPECT(!epoch && !watching && !fs::exists(dir/L"hud-passes-803.tsv"));
    auto follow=dir/L"follow";fs::create_directory(follow);
    auto run=[&](unsigned core,unsigned seq,bool match=false){
        present(follow.wstring()+L"\\",88,back.handle,1920,1080,core,core,seq,false,match,true);
    };
    watching=true;observation::enabled=true;epoch=61;queueId=88;frame.clear();lists=dropped=overwritten=0;
    Record sample{};sample.target=hud;sample.shader=ui;sample.layout=s.layout;sample.views=1;
    sample.topology=4;sample.instances=1;sample.observed.capture(&events);
    frame.push_back(sample);run(900,61,true);
    EXPECT(watching && !epoch && matchedCore==900 && fs::exists(follow/L"hud-passes-900.tsv"));
    run(901,62);EXPECT(!epoch && watching);
    {std::ofstream partial(follow/L"display.partial");}
    run(902,63);EXPECT(!epoch && watching);
    {std::ofstream done(follow/L"display.ac6hud");done<<"original";}
    run(903,64);EXPECT(epoch==62);
    events.query(true,query);events.streams(1,2,outputs,counters);sample.observed.capture(&events);
    frame.push_back(sample);run(904,64);
    EXPECT(!epoch && !watching && !observation::enabled && fs::file_size(follow/L"display.ac6hud")==8);
    EXPECT(!fs::exists(follow/L"hud-passes-904.tsv"));
    std::ifstream followFile(follow/L"hud-eligibility-904.tsv");
    EXPECT(std::getline(followFile,line) && line.find("matched=0")!=line.npos);
    EXPECT(std::getline(followFile,line));auto labels=fields(line);
    EXPECT(labels.size()==92 && std::equal(header.begin(),header.end(),labels.begin()));
    EXPECT(std::getline(followFile,line));auto row=fields(line);
    EXPECT(row.size()==92 && row[84]=="1" && row[85]=="6" && row[90]=="0");
    EXPECT(row[91].find("|query|stream-output")!=line.npos && row[91].find("predication-unknown")!=line.npos);
    std::cout<<"PASS separate post-save diagnostic, original 81 columns retained, 92 fields, blockers and never replay\n";
    std::cout<<"PASS cancellation prevents publish\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"FAIL "<<e.what()<<'\n';return 1;}
