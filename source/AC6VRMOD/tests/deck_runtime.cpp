// Offline WARP with the production cockpit path, synthetic hands and local pad reads.
// Arguments: addons directory and a fresh scratch directory for the fixture and images.
#include "controls_contacts.hpp"
#include "pad_delivery.hpp"
#include "cockpit.hpp"
#include "ally_button.hpp"
#include "log.h"
#include <dxgi1_4.h>
#include <filesystem>
#include <iostream>
#include <cstdarg>
namespace ervr {
void Log(LogLevel,const char* format,...){
    va_list args;va_start(args,format);vfprintf(stderr,format,args);va_end(args);fputc('\n',stderr);
}}
namespace fs=std::filesystem;
using namespace ac6;
using Microsoft::WRL::ComPtr;
#define TEST(x) do { if(!(x)){std::cerr<<"check failed at "<<__LINE__<<" "<<#x<<"\n";return false;} } while(false)
#define HR(x) TEST(SUCCEEDED(x))
static bool run(fs::path addons,fs::path out){
    constexpr UINT n=448;
    constexpr UINT eyeBytes=n*n*4;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    auto d=device.Get();
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Resource> target,read;
    auto make=[&](auto& ptr,D3D12_HEAP_TYPE type,UINT x,UINT y,D3D12_RESOURCE_STATES state){
        D3D12_HEAP_PROPERTIES heap{type};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=y==1?D3D12_RESOURCE_DIMENSION_BUFFER:D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=x;desc.Height=y;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        if(y==1)desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        else{desc.Format=fmt;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;}
        return d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,state,nullptr,IID_PPV_ARGS(&ptr));
    };
    HR(make(target,D3D12_HEAP_TYPE_DEFAULT,n,n,D3D12_RESOURCE_STATE_RENDER_TARGET));
    HR(make(read,D3D12_HEAP_TYPE_READBACK,eyeBytes,1,D3D12_RESOURCE_STATE_COPY_DEST));
    char* data{};
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
    HR(d->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
    auto handle=rtvs->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(),nullptr,handle);
    TEST(fs::create_directories(out));
    // Remove the final triangle from a temporary copy. Preserve the CAB03
    // signature, map data and remaining geometry, but invalidate the layout.
    const auto packet=out/"unmapped.ac6mesh";
    {
        std::ifstream input(addons/"cockpit.ac6mesh",std::ios::binary);
        std::ofstream copy(packet,std::ios::binary);
        char tag[8]{};
        unsigned count=0;
        TEST(input.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8));
        TEST(input.read((char*)&count,4) && count==PurgeMount::stockVertices);
        count-=3;
        std::vector<PurgeMount::Vertex> kept(count);
        const auto bytes=sizeof(kept[0])*kept.size();
        TEST(input.read((char*)kept.data(),bytes));
        input.seekg(3*sizeof(kept[0]),std::ios::cur);
        copy.write(tag,8).write((char*)&count,4).write((char*)kept.data(),bytes);
        copy<<input.rdbuf();
        TEST(copy.good());
    }
    // Two pictures of the game with other readings in every place: what stands behind the words changes meanwhile.
    ComPtr<ID3D12Resource> readings[2];
    {
        constexpr UINT w=1920,h=1080;
        ComPtr<ID3D12Resource> upload[2];
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        for(int k=0;k<2;++k){
            HR(make(readings[k],D3D12_HEAP_TYPE_DEFAULT,w,h,D3D12_RESOURCE_STATE_COPY_DEST));
            HR(make(upload[k],D3D12_HEAP_TYPE_UPLOAD,w*h*4,1,D3D12_RESOURCE_STATE_GENERIC_READ));
            unsigned char* to=nullptr;
            HR(upload[k]->Map(0,nullptr,(void**)&to));
            for(UINT y=0;y<h;++y) for(UINT x=0;x<w;++x){
                const unsigned v=((x/9)*2654435761u^(y/9)*2246822519u^unsigned(k+1)*3266489917u)*668265263u;
                std::memset(to+(size_t(y)*w+x)*4,v>>31?235:0,3);
                to[(size_t(y)*w+x)*4+3]=255;
            }
            upload[k]->Unmap(0,nullptr);
            D3D12_TEXTURE_COPY_LOCATION gpu{},cpu{};
            gpu.pResource=readings[k].Get();cpu.pResource=upload[k].Get();
            cpu.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            cpu.PlacedFootprint={0,{fmt,w,h,1,w*4}};
            list->CopyTextureRegion(&gpu,0,0,0,&cpu,nullptr);
            D3D12_RESOURCE_BARRIER bar{};
            bar.Transition={readings[k].Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET};
            list->ResourceBarrier(1,&bar);
        }
        HR(list->Close());
        ID3D12CommandList* commands[]={list.Get()};
        queue->ExecuteCommandLists(1,commands);
        ComPtr<ID3D12Fence> fence;
        HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(queue->Signal(fence.Get(),1));
        HR(fence->SetEventOnCompletion(1,nullptr));
    }
    CoopLobby host{11,123};
    CoopLobby::Member members[]={{11,true,true},{22,true,true}};
    TEST(host.sync(123,11,11,true,{members,1}));
    TEST(host.invited(22,true,true) && host.sync(123,11,11,true,members));
    TEST(host.selectMission(8) && host.equipHost(101,3));
    TEST(host.equipGuest(22,{123,22,host.session().revision(),1},202,2));
    auto plan=host.session().revision();
    TEST(host.ready(22,{123,22,plan,2},true) && host.launch(plan,900));
    armtrace::Rigs rigs{};
    for(int i=0;i<2;i++){rigs[i].binding=i+1;rigs[i].low.fill(-3);rigs[i].high.fill(3);}
    int frame=0;
    for(int mode=0;mode<4;mode++){
        Cockpit cockpit;
        bool native=mode==1,unmapped=mode==3;
        bool active=mode<=1;
        std::string prefix=std::to_string(mode)+"-";
        auto hand=mode==0 || unmapped?addons/"glove.ac6mesh":out/"absent.ac6mesh";
        auto file=unmapped?packet:addons/"cockpit.ac6mesh";
        TEST(cockpit.open(d,n,n,fmt,file,hand.c_str()) && cockpit.ready());
        TEST(cockpit.hasGloves()==(mode==0 || unmapped));
        // Whatever gets a part number of its own: the shade of the cabin has to know the mesh again.
        TEST(unmapped || !std::filesystem::exists(addons/"cockpit.ac6near") || cockpit.hasShade());
        if(!unmapped) TEST(cockpit.hasPilot() && cockpit.textured());
        cockpit.showPilot=native;
        ID3D12Resource* game=nullptr;       // the picture of the game with its readings, or none
        auto render=[&](std::string label,Vec to,Vec axis,float radius)->bool{
            auto name=prefix+label;
            Eye eye{};
            auto f=Pilot::unit(axis,{0,0,1});
            Vec right{1,0,0};
            eye.cabin={right,cross(f,right),f,minus(minus(to,scale(f,.28f)),eyePoint)};
            eye.l=eye.d=-radius;eye.r=eye.u=radius;

            ComPtr<ID3D12CommandAllocator> alloc;
            ComPtr<ID3D12GraphicsCommandList> list;
            HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
            HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
            auto transition=[&](ID3D12Resource* tex,D3D12_RESOURCE_STATES before,D3D12_RESOURCE_STATES after){
                D3D12_RESOURCE_BARRIER bar{};
                bar.Transition={tex,0,before,after};list->ResourceBarrier(1,&bar);
            };
            auto transfer=[&](ID3D12Resource* tex,ID3D12Resource* buf,UINT x,UINT y,bool send){
                D3D12_TEXTURE_COPY_LOCATION gpu{},cpu{};
                gpu.pResource=tex;cpu.pResource=buf;
                cpu.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
                cpu.PlacedFootprint={0,{fmt,x,y,1,x*4}};
                list->CopyTextureRegion(send?&gpu:&cpu,0,0,0,send?&cpu:&gpu,nullptr);
            };
            D3D12_VIEWPORT vp{0,0,n,n,0,1};D3D12_RECT sc{0,0,n,n};
            list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
            float clear[4]{.10f,.11f,.12f,1.f};
            list->ClearRenderTargetView(handle,clear,0,nullptr);
            ervr::BlitParams bp{};
            cockpit.bind(bp,eye,game,0);
            TEST(bp.overlay);
            bp.overlay(bp.context,list.Get(),handle,frame%3);
            transition(target.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE);
            transfer(target.Get(),read.Get(),n,n,false);
            transition(target.Get(),D3D12_RESOURCE_STATE_COPY_SOURCE,D3D12_RESOURCE_STATE_RENDER_TARGET);
            HR(list->Close());
            ID3D12CommandList* commands[]={list.Get()};
            queue->ExecuteCommandLists(1,commands);
            ComPtr<ID3D12Fence> fence;
            HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
            HR(queue->Signal(fence.Get(),1));
            HR(fence->SetEventOnCompletion(1,nullptr));
            HR(d->GetDeviceRemovedReason());
            HR(read->Map(0,nullptr,(void**)&data));
            std::ofstream raw(out/(name+".rgba"),std::ios::binary);
            TEST(raw.write(data,eyeBytes));
            read->Unmap(0,nullptr);
            std::cout<<name<<" ok\n";
            ++frame;
            return true;
        };
        using A=AuxSwitches;
        using I=Ignition;
        using V=VoicePanel;
        control_tests::SeatInput sim;
        bool deck=false,coop=false;
        int scan=0,purges=0,pause=0,access=0;
        PadDelivery delivery;
        SwitchPulse bus;
        Buttons buttons[2]{};
        struct Felt {int hand;float strength;};
        std::vector<Felt> felt;
        // Since the last question: one tick, in this hand, this strong. Or none at all.
        auto once=[&](int hand,SwitchFeel::Tick t){
            const bool ok=felt.size()==1 && felt[0].hand==hand && felt[0].strength==t.strength;
            if(!ok) for(auto f:felt) std::cout<<"felt "<<f.hand<<" "<<f.strength<<"\n";
            felt.clear();
            return ok;
        };
        auto nothing=[&](){const bool ok=felt.empty();felt.clear();return ok;};
        auto tick=[&](){
            auto& pair=sim.pair;
            pair.time+=10'000'000;
            ULONGLONG now=pair.time/1'000'000;
            bus.observe(sim.raw,buttons,cockpit.levers,pair.panel,now,cockpit.aux,cockpit.ignition);
            cockpit.useTrace(coop ? armtrace::Session::capture(host,11,pair.time,777,true,rigs) : armtrace::Session{},pair.time);
            cockpit.track(sim.raw,pair,deck);
            access+=cockpit.aux.access();
            for(int i=0;i<2;++i) if(cockpit.feel.out[i].ms) felt.push_back({i,cockpit.feel.out[i].strength});
            auto evt=cockpit.aux.pulse;
            if(evt==A::Scan)evt=A::None;
            const auto mask=cockpit.armPanel.mask();
            auto pad=armtrace::pad(mask,cockpit.levers,buttons,evt,cockpit.ignition.pausePulse);
            // No game input. Supply only the same post-track pad payload to a local poll.
            bool live=deck && !cockpit.inputPaused && !cockpit.starting() && !cockpit.traceBoundary && cockpit.damageState()!=2;
            delivery.publish(bus,live?&pad:nullptr,cockpit.scan.request,mask,now,true,true);
            XINPUT_STATE st{};
            if(delivery.read(bus,st,now+1,true,true)){
                auto bits=st.Gamepad.wButtons;
                if(bits&XINPUT_GAMEPAD_DPAD_DOWN)scan++;
                if(bits&XINPUT_GAMEPAD_DPAD_LEFT)purges++;
                if(bits&XINPUT_GAMEPAD_START)pause++;
            }
        };
        auto rest=[&](){for(int i=0;i<2;i++)sim.target(i,{i?.2f:-.2f,.84f,.0f});tick();};
        auto press=[&](Vec p,Vec dir,int side=1,bool thumb=false){
            for(float z:{-.064f,-.014f,.012f}){sim.target(side,plus(p,scale(dir,z)),thumb);tick();}
        };
        auto radio=[&](){
            auto tip=cockpit.voice.tip();
            for(auto p:{plus(tip,scale(V::out,.06f)),tip,plus(tip,scale(V::up,.015f))}){
                sim.target(0,p);tick();
            }
        };
        // Pull the seat ejection ring with the left hand: Index force grip,
        // a full stroke up, then let go (AC6仕様.txt 2026-12-22: system menu).
        auto eject=[&](){
            auto grab=[&](Vec p,float pressure){
                auto& h=sim.raw[0];
                h={};
                h.oriented=h.tracked=h.force=true;
                h.pressure=pressure;
                h.position=Camera{}.fromXR(minus(p,eyePoint));
                tick();
            };
            const Vec ring=plus(EjectHandle::grip,Pilot::seated({},bodysize::scale()).seat);   // it goes with the seat
            grab(ring,0);
            for(int k=0;k<=12;++k) grab(plus(ring,{0,EjectHandle::stroke*k/10.f,0}),.3f);
            grab(plus(ring,{0,EjectHandle::stroke*1.2f,0}),0);
        };
        auto trace=[&](int k){
            auto p=cockpit.armPanel.tip(k);
            for(float z:{.06f,.004f,-.009f}){
                sim.target(1,plus(p,scale(V::out,z)));tick();
            }
        };
        cockpit.enableIgnition(true);
        const bool startup=cockpit.starting();
        rest();
        TEST(render("ignition",I::buttons[I::Starter],I::push[I::Starter],.35f));
        using B=PanelButtons;
        // Before the power: SYSTEM sleeps as the ring does. MUTE, COM and VOL work, the voice is there from the garage on; and the
        // eight switches and the starter do not touch them.
        press(B::face(B::System),B::push,0);rest();
        TEST(!pause && nothing());
        press(B::face(B::Mute),B::push,0);
        TEST(cockpit.voice.mute==startup && (!startup || once(0,SwitchFeel::push)));
        rest();
        if(startup) TEST(render("mute-cold",B::face(B::Mute),B::push,.17f));
        const bool garage=cockpit.voice.enabled;
        const float loud=cockpit.voice.volume;
        radio();
        TEST(cockpit.voice.enabled==(garage!=startup));
        rest();
        // Half a circle on the knob, against the clock.
        const auto around=[&](float from,float to){
            sim.target(0,plus(V::knob,scale(V::out,.06f)));tick();
            for(int j=0;j<=40;++j){
                const float a=from+(to-from)*float(j)/40;
                sim.target(0,plus(V::knob,plus(Vec{.010f*std::sin(a),0,0},plus(scale(V::up,.010f*std::cos(a)),scale(V::out,.002f)))));tick();
            }
        };
        around(0,-3.1f);
        TEST((cockpit.voice.volume<loud-.1f)==startup);
        rest();felt.clear();
        const float low=cockpit.voice.volume;
        for(int k=0;k<I::Count;k++){
            press(I::buttons[k],I::push[k],k>=I::BattLeft);
            TEST(!startup || once(k>=I::BattLeft,k==I::Starter?SwitchFeel::start:SwitchFeel::push));
        }
        // 10 ms a tick: the controls are live from the moment that the picture stands.
        for(int j=0;j<int((I::lead+I::pictureAt)*100)+10;j++)rest();
        TEST(!cockpit.starting() && !pause && !scan && !purges);
        // As they were left before the power. From here on as before: MUTE off, COM and the volume of the garage.
        TEST(cockpit.voice.mute==startup && cockpit.voice.enabled==(garage!=startup) && cockpit.voice.volume==low);
        cockpit.voice.mute=false;
        cockpit.voice.enabled=garage;
        cockpit.voice.volume=loud;
        const bool booted=cockpit.ignition.powered;
        deck=true;rest();rest();
        TEST(nothing());
        press(I::buttons[I::Starter],I::push[I::Starter]);rest();
        felt.clear();       // the pause key where no ring is
        // With the ring mapped the starter is no longer the pause key.
        const bool ejectMapped=cockpit.hasEject();
        const int starterPause=pause;
        if(ejectMapped){eject();rest();}
        TEST(nothing());        // the ring has its own
        TEST(!ejectMapped || starterPause==0);
        for(int k=1;k<=4;k++){
            const int before=purges;
            press(A::buttons[k],A::push[k],0,k%2);
            // 229: publish once on the inward crossing. The latched
            // indication must survive a held finger and its withdrawal.
            if(active) TEST(int(cockpit.aux.pulse)==k && once(0,SwitchFeel::push));
            else TEST(cockpit.aux.pulse==A::None && nothing());
            TEST(purges==before+int(active));
            for(int j=0;j<80;j++){
                tick();
                TEST(cockpit.aux.pulse==A::None && purges==before+int(active));
            }
            TEST(nothing());
            rest();
            TEST(cockpit.purged==(active?(1u<<k)-1:0u));
        }
        felt.clear();
        press(A::keyFace[A::DeskAccess],DeskKeys::push);rest();
        if(mode==0) TEST(!scan && access==2 && once(1,SwitchFeel::push));
        press(A::keyFace[A::Auto],DeskKeys::push);
        for(int j=0;j<49;j++)rest();
        if(mode==0) TEST(scan==1 && once(1,SwitchFeel::push));
        rest();
        auto automatic=cockpit.scan.automatic;
        TEST(render("auto",ScanPanel::upper,ScanPanel::push,.275f));
        if(automatic)press(A::keyFace[A::Auto],DeskKeys::push);
        felt.clear();
        // The nine buttons at the right: one press each, one tick, and nothing of it is anything else. The lamps and the two lines.
        for(int k=0;k<OptionPad::Count;++k){
            press(OptionPad::face(k),OptionPad::push,k%2);
            TEST(cockpit.optionPad.pressed==(active?k:-1) && (mode!=0 || once(k%2,SwitchFeel::push)));
            cockpit.optionPad.pressed=-1;
            for(int j=0;j<30;j++)tick();
            TEST(cockpit.optionPad.pressed==-1);
            rest();
        }
        cockpit.optionPad.lit=0x5a;
        cockpit.optionSay.say(L"HED",mode==0?L"\u982d\u90e8":L"Head",mode==0?L"\u975e\u8868\u793a":L"Hidden",2,1);
        for(int j=0;j<20;j++){rest();Sleep(5);if(j==9)TEST(render("options-made",OptionPad::face(4),OptionPad::push,.17f));}
        TEST(render("options",OptionPad::face(4),OptionPad::push,.17f));
        // Four of the lamps stand in that picture, and none once they are all as they were.
        const auto orange=[&](const char* label){
            std::ifstream file(out/(prefix+label+".rgba"),std::ios::binary);
            std::vector<unsigned char> p(size_t(n)*n*4);
            file.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));
            int found=0;
            for(size_t i=0;i<p.size();i+=4) found+=p[i]>200 && p[i+1]>110 && p[i+1]<220 && p[i+2]*18<p[i]*10;
            return found;
        };
        if(active){
            const int shining=orange("options");
            cockpit.optionPad.lit=0;
            TEST(render("options-out",OptionPad::face(4),OptionPad::push,.17f));
            const int left=orange("options-out");
            std::cout<<"lamps "<<shining<<" and "<<left<<" pixels\n";
            TEST(shining>800 && left==0);
        }
        TEST(render("words",{-.0021f,.560f,.526f},{0,-.1942f,.981f},1.0f));
        // LEVER DETACH, ALLY TAG under it and the three keys before the right stick: one press, one tick, with either hand, and nothing else happens.
        felt.clear();
        const int scansBefore=scan,accessBefore=access;
        for(int i:{1,0}){
            press(A::keyFace[A::Tag],ScanPanel::push,i);
            TEST(cockpit.tagPressed==active && cockpit.optionPad.pressed==-1 && (mode!=0 || once(i,SwitchFeel::push)));
            TEST(!cockpit.detachPressed);
            cockpit.tagPressed=false;
            for(int j=0;j<30;j++)tick();
            TEST(!cockpit.tagPressed);
            rest();
            press(A::keyFace[A::Detach],ScanPanel::push,i);
            TEST(cockpit.detachPressed==active && !cockpit.tagPressed && (mode!=0 || once(i,SwitchFeel::push)));
            cockpit.detachPressed=false;
            for(int j=0;j<30;j++)tick();
            TEST(!cockpit.detachPressed);
            rest();
            const int opened=access;
            int kits=0;
            press(A::keyFace[A::Repair],DeskKeys::push,i);
            for(int j=0;j<60;j++){kits+=cockpit.aux.repair();tick();}
            TEST((active?kits>=15 && kits<=16:!kits) && access==opened && !cockpit.scan.automatic && (mode!=0 || once(i,SwitchFeel::push)));
            rest();
        }
        TEST(cockpit.hasDeskKeys()==!unmapped && !cockpit.tagPressed);
        const Vec row{.3650f,DeskKeys::y,DeskKeys::z+.006f};
        cockpit.tagLit=cockpit.detachLit=false;
        TEST(render("tag-out",ScanPanel::lower,ScanPanel::push,.17f));
        TEST(render("detach-out",ScanPanel::upper,ScanPanel::push,.17f));
        TEST(render("desk-out",row,DeskKeys::push,.24f));
        if(active){
            cockpit.tagLit=true;
            press(A::keyFace[A::Auto],DeskKeys::push);rest();
            TEST(cockpit.scan.automatic);
            for(int j=0;j<9;j++) rest();
            TEST(render("tag",ScanPanel::lower,ScanPanel::push,.17f));
            TEST(render("desk",row,DeskKeys::push,.24f));
            cockpit.tagLit=false;cockpit.detachLit=true;
            for(int j=0;j<9;j++) rest();
            TEST(render("detach",ScanPanel::upper,ScanPanel::push,.17f));
            const int apart[]{orange("detach"),orange("detach-out")};
            std::cout<<"LEVER DETACH "<<apart[0]<<" and "<<apart[1]<<" pixels\n";
            TEST(apart[0]>300 && apart[1]==0);
            cockpit.detachLit=false;
            const int lit[]{orange("tag"),orange("tag-out"),orange("desk"),orange("desk-out")};
            std::cout<<"ALLY TAG "<<lit[0]<<" and "<<lit[1]<<", AUTO SCAN "<<lit[2]<<" and "<<lit[3]<<" pixels\n";
            TEST(lit[0]>300 && lit[1]==0 && lit[2]>150 && lit[3]==0);
            sim.target(1,plus(A::keyFace[A::Repair],{0,.05f,0}));tick();
            sim.target(1,plus(A::keyFace[A::Repair],{0,-.012f,0}));for(int j=0;j<4;j++) tick();
            TEST(cockpit.aux.in(A::Repair)==1);
            TEST(render("desk-down",row,DeskKeys::push,.24f));
            rest();
            press(A::keyFace[A::Auto],DeskKeys::push);rest();
            TEST(!cockpit.scan.automatic);
            cockpit.tagLit=false;
            for(int j=0;j<30;j++) rest();
            cockpit.tagPressed=false;felt.clear();
        }
        TEST(access==accessBefore);
        scan=scansBefore;
        if(mode==0){
            // What stands behind the words goes on. The readings change while they stand: afterwards the new ones are there, all of
            // them. Meanwhile only those of the weapons are out, at the right of the upright line.
            for(int j=0;j<330;j++)rest();
            TEST(cockpit.optionSay.shade()==0);
            const auto shot=[&](const char* label,int k){
                game=readings[k].Get();
                const bool ok=render(label,{-.0021f,.560f,.526f},{0,-.1942f,.981f},1.0f);
                game=nullptr;
                std::vector<unsigned char> p(size_t(n)*n*4);
                std::ifstream file(out/(prefix+label+".rgba"),std::ios::binary);
                file.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));
                return ok?p:std::vector<unsigned char>{};
            };
            // Pixels of the lower field that differ, left and right of the line at x=-20 mm.
            const auto other=[&](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,bool right){
                int found=0;
                if(a.size()!=b.size() || a.empty()) return -1;
                for(UINT y=n/2-n/12;y<n/2+n/8;++y) for(UINT x=right?n/2:n/8;x<(right?n*15/16:n*45/100);++x){
                    const auto* p=&a[(size_t(y)*n+x)*4];
                    const auto* q=&b[(size_t(y)*n+x)*4];
                    found+=std::abs(p[0]-q[0])+std::abs(p[1]-q[1])+std::abs(p[2]-q[2])>24;
                }
                return found;
            };
            const auto one=shot("ammo-one",0),two=shot("ammo-two",1);
            const int l=other(one,two,false),r=other(one,two,true);
            cockpit.optionSay.say(L"STB",L"Stabilizer",L"Medium",4,2);
            for(int j=0;j<20;j++){rest();Sleep(5);if(j%5==4)TEST(!shot("ammo-made",0).empty());}
            TEST(cockpit.optionSay.shade()==1);
            const auto first=shot("ammo-said-one",0),second=shot("ammo-said-two",1);
            const int l2=other(first,second,false),r2=other(first,second,true);
            // Another push while it stands: it never goes out, the new words take the place of the old ones, and three seconds from there.
            for(int j=0;j<150;j++)rest();
            const float before=cockpit.optionSay.left();
            cockpit.optionSay.say(L"STB",L"Stabilizer",L"High",4,3);
            for(int j=0;j<20;j++){
                rest();Sleep(5);
                TEST(cockpit.optionSay.shade()==1);
                if(j%5==4)TEST(!shot("ammo-next-made",1).empty());
            }
            const auto third=shot("ammo-next",1);
            const int changed=other(second,third,true),same=other(second,third,false);
            TEST(before<1.5f && cockpit.optionSay.left()>2.7f);
            for(int j=0;j<310;j++)rest();
            TEST(cockpit.optionSay.shade()==0 && cockpit.optionSay.left()==0);
            const auto after=shot("ammo-after",1);
            const int l3=other(two,after,false),r3=other(two,after,true);
            std::cout<<"readings: "<<l<<" and "<<r<<" pixels change; under the words "<<l2<<" and "<<r2<<"; next words "<<same<<" and "<<changed<<"; afterwards "<<l3<<" and "<<r3<<"\n";
            TEST(l>2000 && r>2000 && l2>l*9/10 && r2==0 && same==0 && changed>50 && l3==0 && r3==0);
            // Three lines at once (LEVER DETACH, 190): they stand in the field of the readings, and nothing of those is left under them.
            // Another first line takes the place of the old one by itself: the two below it do not move, and nothing goes out.
            const auto three=[&](std::wstring_view first){
                cockpit.optionSay.stand(L"LEVER DETACH",std::array<std::wstring_view,3>{first,L"QUICK BOOST / RIGHT",L"SHOULDER WEAPON / GRIP"});
            };
            const auto rows=[&](const std::vector<unsigned char>& a,const std::vector<unsigned char>& b,bool low){
                int found=0;
                if(a.size()!=b.size() || a.empty()) return -1;
                const UINT cut=UINT(float(n)*.5052f);       // between the first line and the second
                for(UINT y=low?cut:n/2-n/12;y<(low?n/2+n/8:cut);++y) for(UINT x=n/2;x<n*15/16;++x)
                    found+=std::memcmp(&a[(size_t(y)*n+x)*4],&b[(size_t(y)*n+x)*4],3)!=0;
                return found;
            };
            three(L"GRIP LEVERS TO DETACH");
            for(int j=0;j<20;j++){rest();Sleep(5);if(j%5==4)TEST(!shot("detach-made",0).empty());}
            TEST(cockpit.optionSay.shade()==1);
            const auto take=shot("detach-one",0),take2=shot("detach-two",1);
            const int under=other(take,take2,true),beside=other(take,take2,false),written=rows(after,take2,true);
            three(L"DETACHED");
            for(int j=0;j<20;j++){
                rest();Sleep(5);
                TEST(cockpit.optionSay.shade()==1);
                if(j%5==4)TEST(!shot("detach-next-made",1).empty());
            }
            const auto done=shot("detach-next",1);
            const int top=rows(take2,done,false),still=rows(take2,done,true);
            for(int j=0;j<500;j++)rest();
            TEST(cockpit.optionSay.shade()==1);             // they stay until they are called back
            cockpit.optionSay.stand(L"",L"");
            for(int j=0;j<40;j++)rest();
            TEST(cockpit.optionSay.shade()==0);
            const auto clean=shot("detach-after",1);
            const int l4=other(two,clean,false),r4=other(two,clean,true);
            std::cout<<"three lines: under them "<<under<<" pixels change, beside them "<<beside<<", the two lower ones "<<written<<"; another first line "<<top<<", below it "<<still<<"; afterwards "<<l4<<" and "<<r4<<"\n";
            TEST(under==0 && beside>l*9/10 && written>200 && top>50 && still==0 && l4==0 && r4==0);
        }
        cockpit.optionPad.lit=0;felt.clear();
        rest();radio();rest();
        TEST(mode!=0 || once(0,SwitchFeel::push));
        const bool com=cockpit.voice.enabled;
        TEST(render("radio",V::speaker,scale(V::out,-1),.29f));
        // The rims of both speakers and the placard, to be looked at.
        if(active){
            TEST(render("rim-left",Vec{-.39207f,.65156f,.48649f},scale(V::out,-1),.09f));
            TEST(render("rim-right",Vec{.39342f,.65156f,.48649f},scale(V::out,-1),.09f));
            TEST(render("placard",Vec{.4470f,.5974f,.4360f},scale(V::out,-1),.13f));
        }
        // MUTE: every push the other way, one tick, COM and VOL as they were. Its lamp is red while it is on, and only then.
        const auto red=[&](const char* label){
            std::ifstream file(out/(prefix+label+".rgba"),std::ios::binary);
            std::vector<unsigned char> p(size_t(n)*n*4);
            file.read(reinterpret_cast<char*>(p.data()),std::streamsize(p.size()));
            int found=0;
            for(size_t i=0;i<p.size();i+=4) found+=p[i]>150 && p[i+1]*3<p[i] && p[i+2]*3<p[i];
            return found;
        };
        {
            const float volume=cockpit.voice.volume;
            const int asked=pause;
            int seen[3]{};
            for(int k=0;k<3;++k){
                press(B::face(B::Mute),B::push,0);
                TEST(cockpit.voice.mute==(active && k!=1) && (mode!=0 || once(0,SwitchFeel::push)));
                for(int j=0;j<30;j++)tick();                // held down: still that one push
                TEST(cockpit.voice.mute==(active && k!=1));
                rest();
                if(active){
                    const std::string label="mute"+std::to_string(k);
                    TEST(render(label,B::face(B::Mute),B::push,.17f));
                    seen[k]=red(label.c_str());
                }
            }
            std::cout<<"mute lamp "<<seen[0]<<" "<<seen[1]<<" "<<seen[2]<<" pixels\n";
            TEST(!active || seen[0]>150 && seen[0]==seen[2] && seen[1]==0);
            TEST(cockpit.voice.enabled==com && cockpit.voice.volume==volume && pause==asked);
            // A shutdown in the same sortie leaves it (below, with COM); here it goes off again.
            if(active){press(B::face(B::Mute),B::push,0);rest();}
            TEST(!cockpit.voice.mute);
            felt.clear();
            // SYSTEM: the key of the menu, once a push however long it is held. In the menu it closes it, by the same key.
            for(int k=1;k<=2;++k){
                press(B::face(B::System),B::push,0);
                for(int j=0;j<90;j++)tick();
                TEST(pause==asked+(active?k:0) && (mode!=0 || once(0,SwitchFeel::push)));
                rest();
                cockpit.menuUp=active && k==1;
                rest();
            }
            // Its neighbours are no way to it: OVRD, and the finger that goes over VOL, or turns it.
            press(AllyButton::face,AllyButton::push,0);rest();
            allylock::board().off();
            for(float x=-.03f;x<=.03f;x+=.005f){sim.target(0,plus(plus(V::knob,{x,0,0}),scale(V::out,.004f)));tick();}
            TEST(cockpit.voice.volume==volume);
            around(0,2.f);
            TEST((cockpit.voice.volume>volume)==active);
            rest();
            TEST(pause==asked+(active?2:0) && !cockpit.voice.mute);
            cockpit.voice.volume=volume;
            pause=asked;
            felt.clear();
        }
        felt.clear();
        trace(0);TEST(!cockpit.armPanel.mask() && nothing());
        coop=true;rest();rest();trace(0);TEST(mode!=0 || once(1,SwitchFeel::push));
        rest();trace(1);TEST(mode!=0 || once(1,SwitchFeel::push));
        auto selected=cockpit.armPanel.mask();
        for(int k=0;k<37;k++)rest();
        auto driven=cockpit.armPose.driven;
        TEST(render("trace",cockpit.armPanel.pivot(0),scale(V::out,-1),.27f));
        std::cout<<"mode "<<mode<<" startup "<<startup<<" booted "<<booted<<" pause "<<pause
                 <<(ejectMapped?" (ejection ring)":" (starter)")
                 <<" purge "<<purges<<" scan "<<scan<<" access "<<access<<" auto "<<automatic<<" com "<<com<<" mask "<<selected<<" driven "<<driven<<std::endl;
        // Without the procedure (no hand model) the cabin is up from the start.
        TEST(startup==active && booted && pause==int(active));
        TEST(purges==(active?4:0) && scan==(active?2:0) && (active?access>=15 && access<=16:!access) && automatic==active && com==active);
        TEST(selected==(active?3:0) && driven==selected);
        if(mode==0){
            using Phase=EmergencyCamera::Phase;
            coop=false;deck=true;rest();rest();
            // AUTO SCAN is a switch: it rests while a menu of the game is open, as all of the desk does, and goes on after it.
            press(A::keyFace[A::Auto],DeskKeys::push);rest();
            TEST(cockpit.scan.automatic);
            const auto turn=allylock::board().view().turn;
            cockpit.menuUp=true;rest();
            felt.clear();
            const int before=scan,purged=purges;
            press(AllyButton::face,AllyButton::push,0);
            press(A::buttons[1],A::push[1],0);
            for(int k=0;k<90;k++)tick();
            rest();
            TEST(scan==before && purges==purged && cockpit.scan.automatic && allylock::board().view().turn==turn && nothing());
            cockpit.menuUp=false;
            for(int k=0;k<70;k++)rest();
            TEST(scan==before+1 && cockpit.scan.automatic);
            TEST(nothing());        // a scan that comes by itself
            press(AllyButton::face,AllyButton::push,0);rest();
            TEST(allylock::board().view().turn!=turn && once(0,SwitchFeel::push));
            allylock::board().off();
            // A pause in the middle of the power-up does not hold it for ever.
            cockpit.enableIgnition(true);rest();
            for(int k=0;k<I::Count;k++)press(I::buttons[k],I::push[k],k>=I::BattLeft);
            TEST(cockpit.ignition.powered && cockpit.starting());
            cockpit.inputPaused=true;
            for(int k=0;k<int((I::lead+I::endAt)*100)+20;k++)rest();
            TEST(!cockpit.starting());
            cockpit.inputPaused=false;
            // Nobody starts the machine while a film plays that is seen from the seat.
            cockpit.enableIgnition(true);rest();
            cockpit.ride.on=true;
            for(int k=0;k<I::Count;k++)press(I::buttons[k],I::push[k],k>=I::BattLeft);
            TEST(!cockpit.ignition.powered && !cockpit.ignition.travel[0]);
            cockpit.ride.on=false;
            {
                const int opened=access;
                felt.clear();
                for(int k:{A::DeskAccess,A::Auto,A::Repair}) for(int i:{1,0}){
                    press(A::keyFace[k],DeskKeys::push,i);
                    TEST(!cockpit.aux.repair() && !cockpit.aux.packed());
                    rest();
                }
                TEST(access==opened && !cockpit.scan.automatic && nothing());
            }
            for(int k=0;k<I::Count;k++)press(I::buttons[k],I::push[k],k>=I::BattLeft);
            for(int k=0;k<int((I::lead+I::endAt)*100)+20;k++)rest();
            TEST(!cockpit.starting() && cockpit.damageState()==0);
            felt.clear();
            for(int k=I::BattLeft;k<=I::BattRight;k++){press(I::buttons[k],I::push[k],1);rest();}
            TEST(nothing() && cockpit.ignition.travel[I::BattLeft]==1);
            // The load after a shutdown cuts it off in the dark. The next sortie knows nothing of it: with the power as it says.
            for(bool cold:{true,false}){
                cockpit.liveDamage=2;
                felt.clear();
                for(int k=0;k<60;k++)rest();
                TEST(nothing() && cockpit.ignition.ready());        // they stay up
                if(cockpit.ignition.asleep){
                    // Those without current yet: felt at the stop, once for a push, and they come back up.
                    int k=0;
                    while(!(cockpit.ignition.asleep>>k&1)) ++k;
                    cockpit.ignition.travel[k]=0;       // as one that was not up yet when the AC was hit
                    press(I::buttons[k],I::push[k],k>=I::BattLeft);
                    for(int j=0;j<3;j++)tick();
                    TEST(once(k>=I::BattLeft,SwitchFeel::push) && cockpit.ignition.travel[k]<1);
                    // The finger is gone 30 ms after the click. Seen at its stop for as long as every button (fingerfeel::stays), 10 ms a
                    // picture, and then up, for good. Felt was the push and nothing after it.
                    int shown=3;
                    for(rest();cockpit.ignition.travel[k]>0 && shown<100;rest()){TEST(cockpit.ignition.travel[k]==.92f);++shown;}
                    const float seen=.01f*float(shown+1);
                    TEST(seen>=fingerfeel::stays-1e-4f && seen<fingerfeel::stays+.01f+1e-4f);
                    for(int j=0;j<30;j++){rest();TEST(!cockpit.ignition.travel[k]);}
                    TEST(nothing());
                }else std::cout<<"all have current\n";
                TEST(cockpit.emergency.phase==Phase::Blackout);
                cockpit.cinema=true;
                for(int k=0;k<30;k++)rest();
                cockpit.cinema=false;
                // Another sortie: the voice goes on as it stood.
                cockpit.voice.mute=cold;
                cockpit.voice.enabled=!cold;
                cockpit.sortie();
                TEST(cockpit.voice.mute==cold && cockpit.voice.enabled==!cold);
                if(cold) cockpit.enableIgnition(true);
                for(int k=0;k<300;k++)rest();
                TEST(cockpit.emergency.phase==Phase::Normal && cockpit.damageState()==0 && cockpit.starting()==cold && cockpit.ignition.powered!=cold);
                if(cold){
                    for(int k=0;k<I::Count;k++)press(I::buttons[k],I::push[k],k>=I::BattLeft);
                    for(int k=0;k<int((I::lead+I::endAt)*100)+20;k++)rest();
                    TEST(!cockpit.starting());
                }
            }
            std::cout<<"PASS menus, pause in the power-up, film from the seat, sortie after a shutdown"<<std::endl;
        }
        if(native){
            cockpit.showPilot=false;rest();
            // No hand to be seen: COM stays as it is, only a shutdown puts it off (the voice does that).
            for(bool talk:{true,false}){
                cockpit.voice.enabled=talk;
                for(int k=0;k<30;k++)rest();
                TEST(cockpit.voice.enabled==talk && cockpit.armPanel.mask()==3 && !cockpit.armPose.driven);
            }
            trace(1);TEST(cockpit.armPanel.mask()==3);
            cockpit.showPilot=true;
            for(int k=0;k<10;k++)tick();
            TEST(cockpit.armPanel.mask()==3);
            rest();trace(1);TEST(cockpit.armPanel.mask()==1);
            coop=false;rest();rest();
            press(A::keyFace[A::Auto],DeskKeys::push);TEST(cockpit.scan.automatic);
            rest();
            // Lose visibility just BEFORE contact. A press already made
            // must not be undone, nor may a hidden crossing produce one.
            for(float z:{-.064f,-.014f}){sim.target(0,plus(A::buttons[1],scale(A::push[1],z)));tick();}
            TEST(purges==4);
            cockpit.showPilot=false;
            sim.target(0,plus(A::buttons[1],scale(A::push[1],.012f)));tick();
            TEST(!cockpit.scan.automatic && !cockpit.scan.request.live && !cockpit.aux.purging());
            cockpit.showPilot=true;
            for(int k=0;k<85;k++)tick();
            TEST(purges==4);
            rest();press(A::buttons[1],A::push[1],0);
            TEST(purges==5 && cockpit.aux.pulse==A::LeftArm);
            for(int k=0;k<75;k++)tick();
            TEST(purges==5 && cockpit.aux.pulse==A::None);
            cockpit.inputPaused=true;deck=false;cockpit.damage=2;rest();radio();
            TEST(cockpit.voice.enabled && !cockpit.aux.purging() && !cockpit.scan.request.live);
            // Down, MUTE goes both ways, and SYSTEM is as dead as the ring.
            const int asked=pause;
            for(bool on:{true,false}){press(B::face(B::Mute),B::push,0);TEST(cockpit.voice.mute==on);rest();}
            press(B::face(B::System),B::push,0);rest();
            TEST(pause==asked && cockpit.voice.enabled);
            std::cout<<"PASS visibility loss, trace lock, hidden crossing, manual COM in shutdown\n";
        }
    }
    return frame==90;       // 78 pictures, and the twelve of the three lines (190)
}
int wmain(int argc,wchar_t** argv){return argc==3 && run(argv[1],argv[2])?0:1;}
