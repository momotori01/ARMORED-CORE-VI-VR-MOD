// Synthetic CPU-only replay. Supply a new scratch folder.
#include "core_draw_log.hpp"
#include <iostream>
#include <stdexcept>
namespace ervr {void Log(LogLevel,const char*,...){}}
using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
int main(int argc,char** argv){
    try{
        REQUIRE(argc==2);
        auto dir=std::filesystem::path(argv[1]);
        std::filesystem::create_directories(dir);
        REQUIRE(!std::filesystem::exists(dir/"core-b5.tsv"));
        using namespace corebones;
        {
            using namespace coretables;
            coreskin::Resources layout;
            layout.add(5,2,20,1,10); // wrong space
            layout.add(4,1,0,0,25);  // ends before t25
            Selection empty;
            REQUIRE(!coretables::select(layout,empty));
            layout.add(6,12,20,0,6);
            Selection chosen;
            REQUIRE(coretables::select(layout,chosen) && chosen.root==6 && chosen.binding==17);
            layout.add(9,0,25,0,1);
            Selection duplicate;
            REQUIRE(!coretables::select(layout,duplicate));
            D3D12_DESCRIPTOR_HEAP_DESC desc{D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,18,
                                            D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE,0};
            api::resource_view handle{};
            REQUIRE(cpuSlot(desc,1024,32,17,handle) && handle.handle==1568);
            REQUIRE(!cpuSlot(desc,1024,32,18,handle) && !cpuSlot(desc,UINT64_MAX,32,1,handle));
            desc.Type=D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER;
            REQUIRE(!cpuSlot(desc,1024,32,0,handle));
            api::resource_desc resource{};
            resource.type=api::resource_type::buffer;resource.buffer.size=256;
            resource.heap=api::memory_heap::upload;
            api::resource_view_desc srv{api::format::r32_typeless,64,192};
            auto token=std::make_shared<int>(1);
            auto view=fromMetadata({10},resource,srv,token);
            REQUIRE(view.raw && view.range.offset==64 && view.range.size==192 && sameView(view,view));
            REQUIRE(!present(fromMetadata({0},resource,srv,token)));
            REQUIRE(!sameView(view,fromMetadata({10},resource,srv,std::make_shared<int>(2))));
            srv.buffer.size=196;
            REQUIRE(!present(fromMetadata({10},resource,srv,token)));
            REQUIRE(explicitNull({},api::resource_usage::shader_resource,srv));
            REQUIRE(!explicitNull({10},api::resource_usage::shader_resource,srv));
            srv.format=api::format::unknown;
            REQUIRE(!explicitNull({},api::resource_usage::shader_resource,srv));
            Cache from,to;
            View nullView{};nullView.raw=true;nullView.nullRaw=true;
            from.create({9,0},nullView);to.write({8,17},from.find({9,0}));
            unsigned n=5;
            IndexWord raw{to.find({8,17})};
            auto never=[](uint64_t,unsigned&)->bool{throw std::runtime_error("unexpected map");};
            REQUIRE(!raw.fetch(0,n,never) && n==0);
            to.write({8,17},{});REQUIRE(!present(to.find({8,17})));
            from.clear();REQUIRE(std::string_view(raw.fetch(0,n,never))=="expired-t25");
            IndexWord missing{};
            REQUIRE(std::string_view(missing.fetch(0,n,never))=="missing-t25-view");
            std::cout<<"t25 space/range/CPU slot, explicit null, overwrite, metadata and lifetime OK\n";
            coreskin::Resources batch7;
            batch7.add(4,0,20,0,46);
            Selection at;
            REQUIRE(coretables::select(batch7,at) && at.root==4 && at.binding==5);
            constexpr Index cpu{11,107},middle{12,205},gpu{13,305};
            watch.request(cpu);
            REQUIRE(watch.contains({11,102},6) && !watch.contains({11,102},5) &&
                    !watch.contains({12,102},6) && !watch.contains({11,108},6));
            desc={D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV,108,D3D12_DESCRIPTOR_HEAP_FLAG_NONE,0};
            REQUIRE(sourceSlot(desc,1024,32,107,handle) && handle.handle==4448);
            REQUIRE(!sourceSlot(desc,1024,32,108,handle) && !sourceSlot(desc,UINT64_MAX,32,1,handle));
            desc.Flags=D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
            REQUIRE(!sourceSlot(desc,1024,32,0,handle));
            SourceCheck check{handle,{10},{api::format::r32_typeless,64,192}};
            direct(cpu,true,handle.handle); // update precedes init
            transfer(cpu,gpu,true);
            REQUIRE(!present(srvTables.find(gpu)) && history.get(gpu).status==Write::copiedUnknown &&
                    history.get(gpu).trace.source==cpu && history.get(gpu).trace.write==Write::srvUnknown);
            srvViews.create({handle.handle,0},view);
            transfer(cpu,middle,true,&check);
            transfer(middle,gpu,true);
            auto copied=srvTables.find(gpu);
            REQUIRE(copied.fromSource && copied.raw && copied.copies==2 && copied.range.offset==64);
            REQUIRE(history.get(gpu).trace.source==cpu && history.get(gpu).trace.depth==2 &&
                    history.get(gpu).trace.matched);
            IndexWord recovered{copied};unsigned nr=0;
            auto one=[&](uint64_t pos,unsigned& value){REQUIRE(pos==68);++nr;value=1;return true;};
            REQUIRE(!recovered.fetch(4,n,one) && n==1 && !recovered.fetch(4,n,one) && nr==1);
            transfer(cpu,gpu,true);
            REQUIRE(watch.matches==1 && srvTables.find(gpu).fromSource);
            invalidate(cpu); // simulate a fresh update with no matching init
            for(unsigned j=0;j<6;++j){
                auto bad=check;
                if(j==0) bad.resource.handle=0;
                if(j==1) bad.resource.handle=11;
                if(j==2) bad.desc.buffer.size=188;
                if(j==3) bad.desc.buffer.offset=60;
                if(j==4) bad.desc.format=api::format::unknown;
                if(j==5) bad.handle.handle=0;
                transfer(cpu,gpu,true,&bad);
                REQUIRE(!present(srvTables.find(gpu)));
            }
            direct(cpu,true,handle.handle);
            srvTables.entries.clear(); // rotating GPU cache loses a still-live direct descriptor
            transfer(cpu,gpu,true);
            REQUIRE(srvTables.find(gpu).fromSource);
            direct(cpu,false,0);
            transfer(cpu,gpu,true,&check);
            REQUIRE(!present(srvTables.find(gpu)));
            direct(cpu,true,handle.handle);
            srvViews.live.erase(10);
            transfer(cpu,gpu,true,&check);
            REQUIRE(!present(srvTables.find(gpu)) && history.get(gpu).trace.expired);
            REQUIRE(std::string_view(recovered.fetch(4,n,never))=="expired-t25");
            srvViews.create({handle.handle,0},nullView);
            transfer(cpu,gpu,false,&check);
            REQUIRE(!present(srvTables.find(gpu)));
            direct(cpu,true,handle.handle);
            transfer(cpu,gpu,true);
            REQUIRE(srvTables.find(gpu).nullRaw);
            clear();
            REQUIRE(!present(srvTables.find(gpu)) && !watch.key.heap);
            std::cout<<"batch 7 t25 copy source, nonzero word, chaining, overwrite and expiry OK\n";
            resource.usage=api::resource_usage::shader_resource;
            buffers.init(check.resource,resource);
            REQUIRE(buffers.active.empty());
            buffers.enabled=true;
            const Index alias{handle.handle+32,0};
            srvViews.create(alias,view);
            direct(cpu,true,alias.heap);
            // Diagnostic history aliases after 65536 slots. The direct view
            // survives a collision and only goes away on an actual overwrite.
            history.set({cpu.heap,cpu.offset+65536},Write::cbv);
            REQUIRE(history.get(cpu).status==Write::unseen && present(srvDirect.find(cpu)));
            invalidate(cpu);
            transfer(cpu,middle,true,&check);
            transfer(cpu,gpu,true);
            REQUIRE(!present(srvTables.find(gpu)) && history.get(gpu).status==Write::copiedUnknown &&
                    !history.get(gpu).trace.queried && history.get(middle).trace.queried);
            REQUIRE(!watch.last.rawHandle && !watch.last.liveBuffer &&
                    std::string_view(watch.last.result)=="cpu-no-buffer-life");
            buffers.init(check.resource,resource);
            buffers.note(check.resource.handle,alias.heap);
            transfer(cpu,middle,true,&check);
            REQUIRE(watch.last.liveBuffer && watch.last.otherHandle && !watch.last.rawHandle &&
                    std::string_view(watch.last.result)=="cpu-buffer");
            transfer(cpu,gpu,true);
            auto recoveredByBuffer=srvTables.find(gpu);
            REQUIRE(recoveredByBuffer.raw && recoveredByBuffer.fromSource && recoveredByBuffer.copies==1);
            IndexWord fromBuffer{recoveredByBuffer};
            REQUIRE(!fromBuffer.fetch(4,n,one) && n==1 && nr==2);
            auto old=buffers.revision;
            buffers.retire(check.resource.handle);
            REQUIRE(buffers.revision!=old && recoveredByBuffer.life.expired());
            buffers.init(check.resource,resource);
            REQUIRE(recoveredByBuffer.life.expired() &&
                    std::string_view(fromBuffer.fetch(4,n,never))=="expired-t25");
            invalidate(cpu);
            for(unsigned j=0;j<5;++j){
                auto bad=check;
                if(j==0) bad.resource.handle=0;
                if(j==1) bad.resource.handle=11;
                if(j==2) bad.desc.buffer.size=196;
                if(j==3) bad.desc.buffer.offset=63;
                if(j==4) bad.desc.format=api::format::unknown;
                transfer(cpu,gpu,true,&bad);
                REQUIRE(!present(srvTables.find(gpu)));
            }
            resource.heap=api::memory_heap::default_;
            buffers.init(check.resource,resource);transfer(cpu,gpu,true,&check);
            IndexWord gpuOnly{srvTables.find(gpu)};
            REQUIRE(std::string_view(gpuOnly.fetch(4,n,never))=="t25-not-upload");
            clear();
            buffers.enabled=false;
            std::cout<<"batch 8 missing CPU view, history collision, live buffer alias, recycle, GPU-only refusal OK\n";
        }
        corevs::Info info;
        info.vs=corevs::targetVS;
        info.signature={3,8,1};
        info.b5Serial=1;
        info.buffers.push_back({"cbObjMatrix",5,0,96,
            {{"VC_aObjMatrix",0,96,D3D_SVC_MATRIX_COLUMNS,D3D_SVT_FLOAT,4,3,2}}});
        info.usage.state="observed";
        info.usage.direct=info.usage.loads=3;info.usage.rows=7;info.usage.lanes=1;
        api::input_element input[2]{};
        input[0].semantic="BLENDINDICES";input[0].offset=20;input[0].format=api::format::r8g8b8a8_uint;
        input[1].semantic="BLENDWEIGHT";input[1].offset=24;input[1].format=api::format::r8g8b8a8_unorm;
        corevs::inputs(info,input,2);
        REQUIRE(info.weightLayout);
        std::array<unsigned char,8+5*44> data{};
        uint64_t mask=0;
        for(unsigned i=0;i<4;++i){
            data[2*i]=static_cast<unsigned char>(i);
            data[8+i*44+20]=static_cast<unsigned char>(wanted[i]);data[8+i*44+24]=255;
            mask|=1ull<<wanted[i];
        }
        auto lanes=referenced(data.data(),data.size(),{8,unsigned(data.size()),4});
        REQUIRE(lanes[0]==mask && !lanes[1]);
        data[0]=255;
        REQUIRE(referenced(data.data(),data.size(),{8,unsigned(data.size()),4})==Lanes{});
        Source source{8070,42,lanes};
        auto life=std::make_shared<int>(0);
        coretables::View view{{{1},256,3072},3328,unsigned(api::memory_heap::upload),life};
        Camera world{};world.position={1,2,3};
        unsigned calls=0,baseIndex=0;
        auto read=[&](uint64_t at,coreworld::Packed& p){
            REQUIRE(at==256+48*(baseIndex+wanted[calls%4]));
            ++calls;
            p={0,0,1,4,0,1,0,6,-1,0,0,3};
            return true;
        };
        Survey s;
        auto sample=[&](){
            s={};measure(s,info,source,8070,mask,view,world,read);
            return std::string_view(s.reason);
        };
        REQUIRE(sample()=="diagnostic" && calls==4 && s.matches==15);
        REQUIRE(s.slots[1].delta.x==3 && s.slots[1].delta.y==4 && std::abs(s.slots[1].degrees-90)<.01);
        auto audit=std::make_shared<coreskin::Audit>();
        audit->boneSurvey=s;audit->frame=42;audit->model=8070;
        CoreIdentity id;
        id.observe(64,303728,44,64,0,2,0,82758,0);
        id.observe(64,1665808,36,64,0,2,832656,240,0);
        REQUIRE(id.model()==8070);
        auto& d=corelog::rows[0].d;d.vb[0].buffer=64;d.probe.skinPass=true;d.probe.audit=audit;
        corelog::size=1;
        corelog::trainingUploads.observe(64,8070);
        corelog::weightRecords[0]={64,source};
        auto write=[&](unsigned n){corelog::recordSkin(dir.wstring()+L"/",id,42,n,nullptr);};
        write(1);
        ++corelog::weightRecords[0].source.ticket;
        write(2);
        corelog::size=2;corelog::rows[1].d=d;write(3);
        std::ifstream file(dir/"core-b5.tsv");std::string line;
        for(std::string_view text:{"sample","rigid","rigid","rigid","rigid","stale-weight-upload","multiple-skin-passes"}){
            REQUIRE(std::getline(file,line) && line.find(text)!=line.npos);
            REQUIRE(std::count(line.begin(),line.end(),'\t')==50);
        }
        REQUIRE(!std::getline(file,line));
        info.truncated=true;REQUIRE(sample()=="partial-reflection");info.truncated=false;
        info.usage.direct=2;REQUIRE(sample()=="unproved-index");info.usage.direct=3;
        info.usage.lanes=0;REQUIRE(sample()=="unproved-index");info.usage.lanes=1;
        info.usage.rows=15;REQUIRE(sample()=="incomplete-triplet");info.usage.rows=7;
        info.weightLayout=false;REQUIRE(sample()=="input-layout");info.weightLayout=true;
        source.model=1010;REQUIRE(sample()=="missing-weight-upload");source.model=8070;
        source.lanes[0]=0;REQUIRE(sample()=="no-referenced-slot");source.lanes[0]=lanes[0];
        mask=0;REQUIRE(sample()=="no-positive-mask");mask=16;REQUIRE(sample()=="mask-mismatch");mask=lanes[0];
        view.range.size=256;REQUIRE(sample()=="outside-cbv");view.range.size=3072;
        view.capacity--;REQUIRE(sample()=="invalid-cbv");view.capacity++;
        view.heap=0;REQUIRE(sample()=="not-upload");view.heap=unsigned(api::memory_heap::upload);
        life.reset();REQUIRE(sample()=="expired-view" && calls==4);
        life=std::make_shared<int>(0);
        view.life=life;
        info.signature.world=1;
        info.offsetMask=15;
        info.usage.direct=0;
        info.usage.trace.fieldBits=1;
        auto& p=info.usage.proof;
        p.base={0,8,255};p.count=3;p.rows=7;p.lanes=1;
        coreworld::SkinOffsets offsets{0,{0,0xff7fffff,0xff7fffff,0x3f800000},true};
        auto testBase=[&](){
            measure(s,info,source,8070,mask,view,world,read,&offsets);
            return std::string_view(s.reason);
        };
        REQUIRE(sample()=="missing-b4-fields" && calls==4);
        REQUIRE(testBase()=="diagnostic" && s.base==0 && s.baseByte==64 && calls==8);
        baseIndex=7;offsets.fields[0]=0x0701;
        REQUIRE(testBase()=="diagnostic" && s.base==7 && s.baseByte==64 && calls==12);
        offsets.fields[0]=0x3300;REQUIRE(testBase()=="outside-cbv");
        offsets.fields[0]=0xff7fffff;REQUIRE(testBase()=="sentinel-b4");
        offsets.instance=1;REQUIRE(testBase()=="nonzero-b10");offsets.instance=0;
        p.conflict=true;REQUIRE(testBase()=="mixed-bases");p.conflict=false;
        p.count=2;info.usage.trace.address=corevs::b5::IndexBuffer;
        REQUIRE(testBase()=="unproved-t25-selector" && calls==12);
        std::cout<<"b4[64] packed bases 0,7 and invalid/indirect/ambiguous selectors OK\n";
        std::cout<<"4 exact addresses, 90 deg, 51 fields, duplicate/stale and reject paths OK\n";
    }catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
}
