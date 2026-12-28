// Mock binocular images of the 2026-12-22 cockpit functions. WARP only: no
// window, no HMD, no game. Each shot is rendered for the left and the right
// eye (±32 mm) over a flat stand-in for the game image, written as PPM pairs;
// tools/ppm_pairs.py joins them side by side into PNG.
//
//   cabin_preview_test <out dir> [name prefix]
//   cabin_preview_test <out dir> guide          the cabin from above, for the operation guide
#include "cockpit.hpp"
#include "seat_fixture.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <vector>

using namespace ac6;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(c) do{if(!(c)){std::cerr<<"cabin preview line "<<__LINE__<<" "<<#c<<"\n";return false;}}while(0)
#define HR(c) CHECK(SUCCEEDED(c))

namespace {
constexpr UINT size=960;
constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr XrTime second=1'000'000'000;
constexpr XrTime T0=100*second;

Vec unit(Vec v){return scale(v,1/std::sqrt(dot(v,v)));}
// A head at the design eye point looking at `target` (seat metres).
Eye look(Vec target,float tangent,int index,Vec head=eyePoint){
    const Vec f=unit(minus(target,head));
    const Vec r=unit(cross({0,1,0},f));
    const Vec u=cross(f,r);
    const Vec pos=plus(head,scale(r,index?.032f:-.032f));
    Eye e{};
    e.cabin={r,u,f,minus(pos,eyePoint)};
    e.l=e.d=-tangent;
    e.r=e.u=tangent;
    return e;
}

struct Renderer {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Resource> target,read;
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_CPU_DESCRIPTOR_HANDLE handle{};
    SeatFixture fixture;        // the HUD of build/UI.dds, if it is there
    ID3D12Resource* hud{};      // for the current shot
    bool plain{};               // nothing outside: an even dark grey
    bool init(){
        ComPtr<IDXGIFactory4> factory;
        ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        auto d=device.Get();
        D3D12_COMMAND_QUEUE_DESC q{};
        HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width=desc.Height=size;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=fmt;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&target)));
        D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
        HR(d->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
        handle=rtvs->GetCPUDescriptorHandleForHeapStart();
        d->CreateRenderTargetView(target.Get(),nullptr,handle);
        heap.Type=D3D12_HEAP_TYPE_READBACK;
        desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
        desc.Width=size*size*4;desc.Height=1;
        desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        desc.Flags=D3D12_RESOURCE_FLAG_NONE;desc.Format=DXGI_FORMAT_UNKNOWN;
        HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
        return true;
    }
    // A stand-in for the game picture: sky, horizon, ground, buildings and
    // an enemy AC with a lit booster. Linear values, as the game target.
    void scene(ID3D12GraphicsCommandList* l,int index){
        auto fill=[&](float r,float g,float b,LONG x0,LONG y0,LONG x1,LONG y1){
            const float c[4]{r,g,b,1};
            const LONG shift=index?-6:6; // a little parallax for distant blocks
            D3D12_RECT rect{std::max<LONG>(0,x0+shift),y0,std::min<LONG>(size,x1+shift),y1};
            if(rect.right>rect.left) l->ClearRenderTargetView(handle,c,1,&rect);
        };
        if(plain){fill(.055f,.062f,.070f,-20,0,size+20,size);return;}
        for(int band=0;band<12;++band){
            const float t=band/11.f;
            fill(.18f+.30f*t,.24f+.30f*t,.34f+.22f*t,-20,band*40,size+20,band*40+40);
        }
        for(int band=0;band<12;++band){
            const float t=band/11.f;
            fill(.22f-.12f*t,.18f-.10f*t,.13f-.07f*t,-20,480+band*40,size+20,520+band*40);
        }
        fill(.07f,.08f,.09f,80,300,190,480);
        fill(.10f,.11f,.12f,220,360,300,480);
        fill(.06f,.065f,.07f,700,250,820,480);
        fill(.09f,.095f,.10f,840,390,940,480);
        fill(.03f,.03f,.035f,520,330,600,430);   // enemy AC
        fill(.05f,.05f,.055f,500,350,620,370);
        fill(1.f,.55f,.15f,540,430,580,446);     // booster flame
        fill(.9f,.9f,.85f,615,355,640,362);      // muzzle glint
    }
    bool shot(Cockpit& cockpit,const Eye& eye,int index,const fs::path& file){
        auto d=device.Get();
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        D3D12_VIEWPORT vp{0,0,size,size,0,1};
        D3D12_RECT sc{0,0,size,size};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        scene(list.Get(),index);
        ervr::BlitParams bp{};
        cockpit.bind(bp,eye,hud,index,target.Get());
        CHECK(bp.overlay);
        bp.overlay(bp.context,list.Get(),handle,index);
        D3D12_RESOURCE_BARRIER bar{};
        bar.Transition={target.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&bar);
        D3D12_TEXTURE_COPY_LOCATION src{},dst{};
        src.pResource=target.Get();dst.pResource=read.Get();
        dst.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        dst.PlacedFootprint={0,{fmt,size,size,1,size*4}};
        list->CopyTextureRegion(&dst,0,0,0,&src,nullptr);
        std::swap(bar.Transition.StateBefore,bar.Transition.StateAfter);
        list->ResourceBarrier(1,&bar);
        HR(list->Close());
        ID3D12CommandList* commands[]={list.Get()};
        queue->ExecuteCommandLists(1,commands);
        ComPtr<ID3D12Fence> fence;
        HR(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(queue->Signal(fence.Get(),1));
        HR(fence->SetEventOnCompletion(1,nullptr));
        HR(d->GetDeviceRemovedReason());
        char* pixels{};
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        std::ofstream ppm(file,std::ios::binary);
        ppm<<"P6\n"<<size<<" "<<size<<"\n255\n";
        for(unsigned j=0;j<size*size;++j) ppm.write(pixels+j*4,3);
        read->Unmap(0,nullptr);
        CHECK(ppm);
        return true;
    }
};

struct Shot {
    const char* name;
    Vec target;
    float tangent;
    std::function<void(Cockpit&)> setup;
    Vec head=eyePoint;  // cabin metres, without the seat shift
    Vec home{};         // seat shift; moves the head as well unless `outside`
    bool outside{};     // a fixed observer beside the seat
    int hand=0;         // 1: right glove on the seat lever, 2: left on the ring
    bool pilot{};
    bool instruments{};         // the reference HUD on the centre display
};

// Hands and body as Cockpit::track would pose them, without its input logic.
void pose(Cockpit& cockpit,const Shot& s){
    GlovePose hands[2]{};
    auto put=[&](int i,Vec at){
        // Knuckles up and slightly inwards, fingers closed around a bar.
        auto& g=hands[i];
        g.visible=true;
        const Vec f=unit({i?-.10f:.10f,-.12f,1}),r=unit(cross({0,1,0},f));
        g.basis={r,cross(f,r),f,at};
        g.index=.85f;g.grip=1;
    };
    if(s.hand==1){
        put(1,SeatHome::nearest({.28f,.36f,.075f}));
        cockpit.seat.contact=hands[1].basis.position;
        cockpit.seat.hold(hands[1]);
    }
    if(s.hand==2){
        put(0,plus(plus(EjectHandle::grip,Pilot::seated(s.home,bodysize::scale()).seat),{0,.02f+EjectHandle::stroke,0}));
        const Vec f=unit({1,0,.15f}),r=unit(cross({0,1,0},f));
        hands[0].basis={r,cross(f,r),f,hands[0].basis.position};
    }
    if(s.hand==3) for(int i=0;i<2;++i){hands[i].visible=true;hands[i].onHandle(i,{});}
    Pair pair{T0};
    // The pilot sits under the camera, except in views from elsewhere.
    for(int i=0;i<2;++i) pair.eye[i].cabin.position=plus(s.home,s.outside || !s.pilot?Vec{}:minus(s.head,eyePoint));
    pair.home=s.home;
    // The pilot's own eyes: the body goes by where they look, too.
    if(s.pilot && !s.outside) for(auto& e:pair.eye){
        const Vec f=unit(minus(s.target,s.head)),r=unit(cross({0,1,0},f));
        e.cabin.forward=f;e.cabin.right=r;e.cabin.up=cross(f,r);
    }
    cockpit.previewPose(hands,pair);
}
bool run(const fs::path& out,const std::string& prefix){
    Renderer gpu;
    CHECK(gpu.init());
    const bool reference=gpu.fixture.create(gpu.device.Get(),gpu.queue.Get(),L"build/UI.dds");
    if(!reference) std::cerr<<"no build/UI.dds: the centre display stays empty\n";
    Cockpit cockpit;
    CHECK(cockpit.open(gpu.device.Get(),size,size,fmt,L"offline/addons/cockpit.ac6mesh"));
    CHECK(cockpit.newSticks() && "offline/addons/stick.ac6mesh cannot be read: no pictures with the old control sticks");
    CHECK(cockpit.hasEject());
    fs::create_directories(out);
    // Console: the starter on the lip of the centre display, the toggle on
    // the right, the arm trace panel and the LCD.
    const Vec console{.17f,.55f,.42f},seat=EjectHandle::grip;
    auto normal=[](Cockpit& c){
        c.liveDamage=0;c.damage=0;
        c.emergency.reset();
        c.reboot={};
        c.traceSession=false;c.previewTrace=0;
        c.showPilot=false;
        c.eject.reset();
        c.seat.cancel();
        c.seat.hover=false;
        c.enableIgnition(false);            // ends a REBOOT as well
        c.ignition.running();
    };
    auto startup=[&](Cockpit& c,int raised){
        normal(c);
        c.enableIgnition(true);
        for(int k=0;k<raised;++k) c.ignition.travel[k]=1;
    };
    auto down=[&](Cockpit& c,EmergencyCamera::Phase phase,XrTime age){
        normal(c);
        c.liveDamage=2;
        c.emergency.phase=phase;
        c.emergency.since=T0-age;
        c.emergency.last=T0;
        c.emergency.stopped=T0-age-(phase==EmergencyCamera::Phase::Camera?EmergencyCamera::delay:0);
    };
    const XrTime lit=T0+second*175/1000,dim=T0+second*525/1000;
    const Vec lever=SeatHome::nearest({.28f,.36f,.075f});
    auto idle=[&](Cockpit& c){normal(c);c.previewTime(lit);};
    if(prefix=="guide"){
        gpu.plain=true;
        cockpit.layout=true;
        // Seat metres: 4 x 3 tiles of .26 m, the first one at the front on the left.
        constexpr float half=.13f,left=-.52f,front=.76f;
        for(int row=0;row<3;++row) for(int column=0;column<4;++column){
            idle(cockpit);
            const Vec at{left+half*float(2*column+1),2.6f,front-half*float(2*row+1)};
            Eye e{};
            e.cabin={{1,0,0},{0,0,1},{0,-1,0},minus(at,eyePoint)};
            e.l=e.d=-half;e.r=e.u=half;
            cockpit.parallelView=true;
            const GlovePose none[2]{};
            cockpit.previewPose(none,Pair{T0});
            CHECK(gpu.shot(cockpit,e,0,out/("guide-top-"+std::to_string(row)+std::to_string(column)+".ppm")));
        }
        cockpit.parallelView=cockpit.layout=false;
        // Both front consoles square to their faces, and the starter under the display.
        const struct {const char* name;Vec at;float back,tangent;} close[]={
            {"left",{-.412f,.600f,.430f},.60f,.215f},{"right",{.412f,.600f,.430f},.60f,.215f},{"starter",{.200f,.520f,.470f},.55f,.215f}};
        for(const auto& c:close){
            if(c.name[0]=='s') startup(cockpit,Ignition::switches); else idle(cockpit);
            cockpit.previewTime(lit);
            const Vec f=c.name[0]=='s'?Vec{0,-.30f,.954f}:Vec{0,-.6707f,.74172f},r{1,0,0};
            Eye e{};
            e.cabin={r,cross(f,r),f,minus(minus(c.at,scale(f,c.back)),eyePoint)};
            e.l=e.d=-c.tangent;e.r=e.u=c.tangent;
            const GlovePose none[2]{};
            cockpit.previewPose(none,Pair{T0});
            CHECK(gpu.shot(cockpit,e,0,out/("guide-"+std::string(c.name)+".ppm")));
        }
        return true;
    }
    std::vector<Shot> shots{
        {"01_starter_unlit_switches_off",console,.62f,[&](Cockpit& c){startup(c,0);c.previewTime(lit);}},
        {"02_starter_unlit_seven_of_eight",console,.62f,[&](Cockpit& c){startup(c,Ignition::switches-1);c.previewTime(lit);}},
        {"03_starter_blink_lit",console,.62f,[&](Cockpit& c){startup(c,Ignition::switches);c.previewTime(lit);}},
        {"04_starter_blink_dim",console,.62f,[&](Cockpit& c){startup(c,Ignition::switches);c.previewTime(dim);}},
        {"05_running_normal",console,.62f,[&](Cockpit& c){normal(c);c.previewTime(lit);}},
        {"06_trace_safety_green",console,.62f,[&](Cockpit& c){
            normal(c);c.traceSession=true;c.previewTrace=1;c.previewTime(lit);}},
        {"07_trace_both_arms_green",console,.62f,[&](Cockpit& c){
            normal(c);c.traceSession=true;c.previewTrace=3;c.previewTime(lit);}},
        {"08a_down_going_dark",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Blackout,second*45/100);c.previewTime(T0);}},
        {"08_down_blackout",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Blackout,3*second);c.previewTime(T0);}},
        {"08b_down_five_lamps_back",{0,.62f,1.f},.62f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Blackout,7300*second/1000);c.previewTime(T0);}},
        {"09_emergency_camera_powerup",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,second*22/10);c.previewTime(T0);}},
        {"09a_emergency_supply",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,second*24/100);c.previewTime(T0);}},
        {"10_emergency_camera",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,4*second);c.previewTime(T0);}},
        {"11_reboot_standby_63",console,.62f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,14*second);
            c.reboot.active=true;c.reboot.progress=.63f;c.previewTime(T0+second*175/1000);}},
        {"12a_reboot_ready_switches_down",console,.62f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,24*second);
            for(int k:{1,4,6}) c.ignition.travel[k]=0;      // hit in the middle of the start of a sortie
            c.reboot.active=c.reboot.ready=true;c.reboot.progress=1;c.previewTime(lit);}},
        // REBOOT: by itself in the dark, the lamps on their way from red to green, and the starter that waits.
        {"12b_power_off_lamps",{0,.62f,1.f},.62f,[&](Cockpit& c){
            normal(c);c.previewTime(T0);c.cutPower();c.cut.seconds=6.6f;c.rebootWords=RebootPanel::Charging;c.previewTime(T0+second*66/10);}},
        {"12c_power_off_ready",console,.62f,[&](Cockpit& c){
            normal(c);c.previewTime(T0);c.cutPower();c.cut.seconds=20;c.rebootWords=RebootPanel::Ready;c.previewTime(lit);}},
        {"12_reboot_ready_switches_up",console,.62f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Camera,24*second);
            c.reboot.active=c.reboot.ready=true;c.reboot.progress=1;
            for(int k=0;k<Ignition::switches;++k) c.ignition.travel[k]=1;
            c.previewTime(lit);}},
        {"13_restart_black",{0,.9f,1.2f},.9f,[&](Cockpit& c){
            down(c,EmergencyCamera::Phase::Reboot,second/2);c.liveDamage=0;c.previewTime(T0);}},
        {"14_ring",seat,.40f,idle},
        {"15_ring_hover",seat,.40f,[&](Cockpit& c){idle(c);c.eject.hover=true;}},
        {"16_ring_pulled",seat,.40f,[&](Cockpit& c){idle(c);c.eject.owner=0;c.eject.travel=1;}},
        {"17_ring_pulled_hand",seat,.40f,[&](Cockpit& c){idle(c);c.eject.owner=0;c.eject.travel=1;},eyePoint,{},false,2},
        {"18_ring_pulled_close",seat,.42f,[&](Cockpit& c){idle(c);c.eject.owner=0;c.eject.travel=1;},{.17f,.62f,-.02f},{},true},
        {"19_ring_with_pilot",seat,.40f,idle,eyePoint,{},false,0,true},
        {"19b_ring_with_pilot_low",seat,.40f,idle,{0,1.01f,-.28f},{},false,0,true},
        {"19c_ring_with_pilot_back",seat,.40f,idle,{0,1.05f,-.33f},{},false,0,true},
        {"20_lever_label",lever,.30f,idle},
        {"21_lever_label_close",lever,.42f,idle,{.10f,.62f,.02f},{},true},
        {"22_lever_held",lever,.40f,[&](Cockpit& c){idle(c);c.seat.hover=true;},eyePoint,{},false,1},
        {"23_lever_held_with_pilot",lever,.40f,[&](Cockpit& c){idle(c);c.seat.hover=true;},eyePoint,{},false,1,true},
    };
    // The upper right console from the seat, then close up.
    const Vec right{.415f,.575f,.415f},scanKeys{.357f,.650f,.482f},traceKeys{.420f,.545f,.380f};
    auto traced=[&](Cockpit& c){normal(c);c.traceSession=true;c.previewTrace=1;c.previewTime(lit);};
    shots.push_back({"40_right_console_eye",right,.20f,idle});
    shots.push_back({"41_scan_keys_eye",scanKeys,.075f,idle});
    shots.push_back({"42_scan_keys_close",scanKeys,.16f,idle,{.30f,.86f,.22f},{},true});
    shots.push_back({"43_trace_label_eye",traceKeys,.10f,idle});
    shots.push_back({"44_trace_label_close",traceKeys,.22f,idle,{.43f,.80f,.24f},{},true});
    shots.push_back({"45_trace_label_in_use",traceKeys,.10f,traced});
    // The eight start-up switches: all off, some on, all on, in the dark cabin
    // and with the power up.
    const Vec left{-.415f,.535f,.375f},batt{.398f,.515f,.285f};
    auto some=[&](Cockpit& c){
        startup(c,0);
        for(int k:{Ignition::TabPilot,Ignition::Arm,Ignition::BattCentre}) c.ignition.travel[k]=1;
        c.previewTime(lit);
    };
    auto lights=[&](Cockpit& c,int on){
        normal(c);
        c.ignition.travel[0]=0;
        for(int k=0;k<Ignition::switches;++k) c.ignition.travel[k]=k<on;
        c.previewTime(lit);
    };
    // Both consoles in one picture: before the power-up only the lamps of the eight switches and of COM are lit.
    const Vec desk{0,.56f,.40f};
    shots.push_back({"70_before_power",desk,.92f,[&](Cockpit& c){startup(c,0);c.previewTime(lit);}});
    shots.push_back({"71_before_power_switches_on",desk,.92f,[&](Cockpit& c){startup(c,Ignition::switches);c.previewTime(lit);}});
    shots.push_back({"72_powered",desk,.92f,idle});
    shots.push_back({"73_restart_after_down",desk,.92f,[&](Cockpit& c){
        down(c,EmergencyCamera::Phase::Camera,14*second);
        c.reboot.active=true;c.reboot.progress=.63f;c.previewTime(T0+second*175/1000);}});
    for(bool right:{false,true}){
        const Vec at=right?batt:left,close=right?Vec{.42f,.86f,.272f}:Vec{-.425f,.78f,.215f};
        const float wide=right?.14f:.12f,tight=right?.24f:.22f;
        auto add=[&](const char* l,const char* r,float t,std::function<void(Cockpit&)> setup,bool near_){
            if(near_) shots.push_back({right?r:l,at,t,setup,close,{},true});
            else shots.push_back({right?r:l,at,t,setup});
        };
        add("50_left_off_eye","55_batt_off_eye",wide,[&](Cockpit& c){startup(c,0);c.previewTime(lit);},false);
        add("51_left_some_eye","56_batt_some_eye",wide,some,false);
        add("52_left_all_eye","57_batt_all_eye",wide,[&](Cockpit& c){startup(c,Ignition::switches);c.previewTime(lit);},false);
        add("53_left_powered_off_close","58_batt_powered_off_close",tight,[&](Cockpit& c){lights(c,0);},true);
        add("54_left_powered_on_close","59_batt_powered_on_close",tight,[&](Cockpit& c){lights(c,Ignition::switches);},true);
    }
    // The centre display: normal, one arm traced, both, and at low AP.
    const Vec display{0,.63f,.54f},weapons{.14f,.565f,.525f};
    auto monitor=[&](const char* name,unsigned trace,int damage,float t){
        shots.push_back({name,t<.3f?weapons:display,t,[&,trace,damage](Cockpit& c){
            normal(c);c.damage=damage;c.traceSession=trace!=0;c.previewTrace=trace;c.previewTime(lit);}});
        shots.back().instruments=true;
    };
    monitor("60_monitor_normal",0,0,.37f);
    monitor("61_monitor_trace_left",1,0,.37f);
    monitor("62_monitor_trace_both",3,0,.19f);
    monitor("63_monitor_trace_low_ap",1,1,.37f);
    // The seat at the stock place and at its ends, from the pilot's eye, from
    // a fixed point above the left shoulder and, with the body, from the front.
    const float back=SeatTravel::back(0);
    const std::pair<const char*,Vec> ends[]={{"stock",SeatTravel::rest},{"up",{0,SeatTravel::up,SeatTravel::rest.z}},{"down",{0,SeatTravel::down,SeatTravel::rest.z}},
        {"front",{0,0,SeatTravel::front}},{"back",{0,0,back}},{"up_back",{0,SeatTravel::up,SeatTravel::back(SeatTravel::up)}}};
    std::vector<std::string> names;
    names.reserve(128);
    int number=30;
    for(auto& [name,home]:ends){
        names.push_back(std::to_string(number)+"_seat_"+name+"_eye");
        shots.push_back({names.back().c_str(),{0,.62f,.55f},.95f,idle,eyePoint,home});
        names.push_back(std::to_string(number)+"_seat_"+name+"_side");
        shots.push_back({names.back().c_str(),{.02f,.52f,-.12f},.80f,idle,{-.36f,1.18f,.62f},home,true});
        names.push_back(std::to_string(number)+"_seat_"+name+"_pilot");
        shots.push_back({names.back().c_str(),{.02f,.52f,-.02f},.80f,idle,{-.36f,1.18f,.72f},home,true,3,true});
        ++number;
    }
    // Three sizes of the pilot, hands on the sticks: ahead and down through its own eyes (the head turns on the neck), and
    // from the front. At the usual place, and at the ends for the shortest and the tallest.
    for(int step:{0,bodysize::kFirst,6}) for(auto& [name,home]:std::initializer_list<std::pair<const char*,Vec>>{
            {"rest",SeatTravel::rest},{"front_up",{0,SeatTravel::up,SeatTravel::front}},{"back_down",{0,SeatTravel::down,SeatTravel::rear}}}){
        if(step==bodysize::kFirst && name[0]!='r') continue;
        const auto size=[&,step](Cockpit& c){idle(c);bodysize::step=step;};
        const std::string start="70_body_"+std::to_string(bodysize::kCm[size_t(step)])+"_"+name;
        const auto add=[&](const char* end,Vec target,float t,Vec head,bool outside){
            names.push_back(start+end);
            shots.push_back({names.back().c_str(),target,t,size,head,home,outside,3,true});
        };
        for(const float down:{0.f,.52f,1.05f}){
            const Vec f{0,-std::sin(down),std::cos(down)},u{0,std::cos(down),std::sin(down)};
            const Vec head=plus(eyePoint,minus(plus(scale(u,.10f),scale(f,.085f)),{0,.10f,.085f}));
            add(down>1?"_eye_down60":down>0?"_eye_down30":"_eye_ahead",plus(head,f),1.15f,head,false);
        }
        add("_from_front",{0,.66f,-.10f},.80f,{.05f,1.20f,.86f},true);
        add("_from_side",{0,.60f,.06f},1.05f,{-.44f,1.08f,.10f},true);
    }
    for(const auto& s:shots){
        if(std::string_view(s.name).substr(0,prefix.size())!=prefix) continue;
        for(int eye=0;eye<2;++eye){
            s.setup(cockpit);
            cockpit.home=s.home;
            cockpit.showPilot=s.pilot;
            gpu.hud=s.instruments && reference?gpu.fixture.hud.Get():nullptr;
            cockpit.referenceObjective=gpu.hud!=nullptr;
            pose(cockpit,s);
            bodysize::step=bodysize::kFirst;
            const auto e=look(plus(s.target,s.outside?Vec{}:s.home),s.tangent,eye,plus(s.head,s.outside?Vec{}:s.home));
            CHECK(gpu.shot(cockpit,e,eye,out/(std::string(s.name)+(eye?"_R.ppm":"_L.ppm"))));
        }
        std::cout<<s.name<<"\n";
    }
    return true;
}
} // namespace

int main(int argc,char** argv){
    if(argc!=2 && argc!=3){std::cerr<<"usage: cabin_preview_test <out dir> [name prefix]\n";return 2;}
    return run(argv[1],argc==3?argv[2]:"")?0:1;
}
