// Reuse real game eye samples offline. The 320x180 files span the full UV
// rectangle of one eye, so resample to a square display before drawing.
#include "xr.hpp"
#include "seat_fixture.hpp"
#include "purge_mount.hpp"
#include "core_fit.hpp"
#include "rig_anchor.hpp"
#include "torso_motion.hpp"
#include "scene_light.hpp"
#include <wrl/client.h>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <charconv>
#include <iostream>
#include <array>
#include <iterator>
#include <cstdio>
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
namespace {

constexpr DXGI_FORMAT fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
// Lamps of two start-up switches, PILOT and the left BATT (stock green emitters).
// Green means on: low AP reddens the centre monitor, never a switch lamp.
int switchLamp(const ac6::Eye& e,float u,float v){
    using namespace ac6;
    const auto origin=plus(e.cabin.position,eyePoint);
    const auto dir=plus(e.cabin.forward,plus(scale(e.cabin.right,e.l+(e.r-e.l)*u),
                                            scale(e.cabin.up,e.u+(e.d-e.u)*v)));
    const auto hits=[&](Vec centre,Vec halfSize){
        const auto delta=minus(centre,origin);
        float first=0,last=10;
        const auto slab=[&](float offset,float radius,float slope){
            if(std::abs(slope)<1e-7f)return std::abs(offset)<=radius;
            auto a=(offset-radius)/slope,b=(offset+radius)/slope;
            if(a>b)std::swap(a,b);
            first=std::max(first,a);last=std::min(last,b);
            return first<=last;
        };
        return slab(delta.x,halfSize.x,dir.x) && slab(delta.y,halfSize.y,dir.y) &&
               slab(delta.z,halfSize.z,dir.z);
    };
    if(hits({-.441754f,.542630f,.387206f},{.0036f,.0033f,.0032f}))return 0;
    if(hits({.397746f,.511652f,.291536f},{.0052f,.0027f,.0052f}))return 1;
    return -1;
}
struct PilotFrame {
    const char* name;
    ac6::Vec centre; // OpenXR metres relative to the neutral seat
    float pitch,roll; // radians
    ac6::Rot orientation() const {
        float x=pitch*.5f,z=roll*.5f;
        return {std::sin(x)*std::cos(z),-std::sin(x)*std::sin(z),
                std::cos(x)*std::sin(z),std::cos(x)*std::cos(z)};
    }
};
constexpr PilotFrame pilotFrames[]={
    {"gloves",{},-.94f,0}, // identical to down, with the body hidden
    {"down",{},-.94f,0},
    {"level",{},0,0},
    {"left",{-.12f,0,0},-.94f,.23f},
    {"right",{.12f,0,0},-.94f,-.23f},
    {"forward",{0,0,-.18f},-1.16f,0},
    {"rise",{0,.32f,0},-1.06f,0}
};
void observer(ac6::Eye& eye){
    using namespace ac6;
    auto unit=[](Vec v){return scale(v,1/std::sqrt(dot(v,v)));};
    Vec point{1.22f,1.22f,1.57f};
    Vec forward=unit(minus({0,.46f,.13f},point));
    Vec right=unit(cross({0,1,0},forward));
    eye.cabin={right,cross(forward,right),forward,minus(point,eyePoint)};
    eye.l=eye.d=-.50f;eye.r=eye.u=.50f;
}
using RGB=std::vector<unsigned char>;
bool load(const fs::path& path,RGB& pixels,const std::string& dims){
    std::ifstream f(path,std::ios::binary);
    std::string s;
    if(!std::getline(f,s)||s!="P6" || !std::getline(f,s)||s!=dims ||
       !std::getline(f,s)||s!="255") return false;
    return bool(f.read(reinterpret_cast<char*>(pixels.data()),pixels.size())) && f.peek()==EOF;
}
}
#define REQUIRE(x) do { if(!(x)){std::cerr<<"replay failure at "<<__LINE__<<" "<<#x<<"\n";return false;} } while(false)
#define OK(x) REQUIRE(SUCCEEDED(x))
static bool deckRockers(){
    using namespace ac6;
    using M=PurgeMount;
    std::ifstream file("offline/addons/cockpit.ac6mesh",std::ios::binary);
    char magic[8]{};
    uint32_t count=0;
    REQUIRE(file.read(magic,8) && !memcmp(magic,"AC6CAB03",8));
    REQUIRE(file.read(reinterpret_cast<char*>(&count),4) && count==M::stockVertices);
    std::vector<M::Vertex> mesh(count);
    REQUIRE(file.read(reinterpret_cast<char*>(mesh.data()),count*sizeof(M::Vertex)));
    REQUIRE(M::map(mesh) && mesh.size()==count);
    auto height=[&](Vec center,unsigned begin,unsigned end){
        float h=-1;
        for(unsigned j=begin*3;j<end*3;j+=3){
            Vec a=minus(mesh[j].pos,center),b=minus(mesh[j+1].pos,center),c=minus(mesh[j+2].pos,center);
            Vec n=cross(minus(b,a),minus(c,a));
            if(std::abs(n.y)<1.e-10f) continue;
            float ab=cross(a,b).y,bc=cross(b,c).y,ca=cross(c,a).y;
            if((ab>=0 && bc>=0 && ca>=0) || (ab<=0 && bc<=0 && ca<=0))
                h=std::max(h,dot(n,a)/n.y);
        }
        return h;
    };
    constexpr int order[]={AuxSwitches::RightShoulder,AuxSwitches::LeftShoulder,
                           AuxSwitches::RightArm,AuxSwitches::LeftArm};
    for(unsigned i=0;i<4;++i){
        auto k=order[i];
        auto p=AuxSwitches::buttons[k];
        unsigned first=M::rockers[i];
        for(unsigned j=3*first;j<3*(first+46);++j) REQUIRE(mesh[j].part==26+k);
        float h=height({p.x,0,p.z},first,first+46);
        std::cout<<"Stock rocker "<<i<<" surface offset "<<(h-p.y)*1000<<" mm\n";
        REQUIRE(std::abs(h-p.y)<.001f);
    }
    // Probe the old slots from above, independently of the stick and socket.
    for(int z=43;z<237;z+=2) for(int x=-425;x<=-328;x+=2){
        auto h=height({(x+.31f)*.001f,0,(z+.13f)*.001f},M::firstPlate,M::endPlate);
        REQUIRE(std::abs(h-.513461f)<.00005f);
    }
    REQUIRE(!CoreCover::append(mesh) && mesh.size()==count); // no opaque insert
    auto mixed=CoreCover::fromJoints({0,2,0},{0,2.1f,0},{-1.6f,1.2f,-.15f},{1.6f,1.2f,-.25f});
    REQUIRE(mixed.valid() && mixed.leftScan && mixed.rightScan);
    // Only an existing profile for the current body may move the eyes.
    // Numbers below exercise the transform, not the dimensions of a game part.
    CoreFit test{1400,{0,9,.34f},{0,8.5f,.10f},{0,10,0},{0,10.2f,0},
                 {-1.4f,9.6f,-.3f},{1.4f,9.6f,-.3f}};
    REQUIRE(test.valid() && test.cover().valid());
    Camera rotated{{0,1,0},{-1,0,0},{0,0,1},{1,3,4}};
    auto camera=test.mounted(test.id,rotated,1.f);
    REQUIRE(camera && std::abs(camera->position.x-.5f)<1.e-5f &&
            std::abs(camera->position.z-4.24f)<1.e-5f);
    REQUIRE(!test.mounted(1011,rotated,1.f) && !test.mounted(test.id,rotated,0));
    BodySample sample{7,test.id,rotated,test};
    REQUIRE(!sample.locate(6,1) && sample.locate(7,1) && !sample.locate(8,1));
    // An unmeasured core still has a seat. Only a number no part can have is refused.
    test.id=9999;
    REQUIRE(test.valid() && !CoreFit::known(test.id));
    test.id=10000;
    REQUIRE(!test.valid());
    return true;
}
// Track at 100 Hz while only rendering selected pairs. Push with the left
// index on the left five switches and the right index on the others.
constexpr unsigned ignitionTick=30*ac6::Ignition::Starter+18;
static const char* ignitionShot(unsigned tick){
    switch(tick){
    case 0:return "dark";
    case 10:return "contact";
    case 14:return "half";
    case 18:return "switch1";
    case 48:return "switch2";
    case 78:return "switch3";
    case 108:return "switch4";
    case 138:return "switch5";
    case 168:return "switch6";
    case 198:return "switch7";
    case 228:return "switch8";
    case 239:return "ready";
    case ignitionTick:return "ignite";
    case ignitionTick+70:return "current";
    case ignitionTick+190:return "checks";
    case ignitionTick+285:return "power";
    case ignitionTick+302:return "glow";
    case ignitionTick+335:return "panels";
    case ignitionTick+377:return "test";
    case ignitionTick+435:return "passed";
    case ignitionTick+510:return "input";
    case ignitionTick+537:return "core";
    case ignitionTick+560:return "clear";
    case ignitionTick+603:return "focus";
    case ignitionTick+649:return "last";
    case ignitionTick+650:return "picture";
    case ignitionTick+677:return "gauges";
    case ignitionTick+720:return "online";
    case ignitionTick+890:return "normal";
    default:return nullptr;
    }
}
static bool trackIgnition(ac6::Cockpit& cockpit,const ac6::Pair& pair,unsigned tick){
    using namespace ac6;
    HandInput hands[2]{};
    unsigned slot=tick/30,step=tick%30;
    for(unsigned i=0;i<2;++i){
        auto& h=hands[i];
        h.tracked=h.oriented=h.force=true;
        h.pressure=.08f; // close the other fingers, leave trigger released
        const bool batt=slot>=unsigned(Ignition::BattLeft) && slot<unsigned(Ignition::Starter);
        float pitch=batt?-.48f:slot==unsigned(Ignition::Starter)?-.12f:-.25f;
        float yaw=batt?-.22f:0;
        h.rotation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                    -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
        Vec rest{i?.235f:-.235f,.61f,.035f};
        Vec target=rest;
        if(slot<Ignition::Count && (slot>=unsigned(Ignition::BattLeft))==(i==1)){
            // Use the same open-finger geometry as contact detection, before attraction.
            GlovePose pose;
            pose.update(h,pair.panel);
            REQUIRE(pose.visible && pose.index<.2f);
            Vec tip=minus(Ignition::fingertip(pose,i),pose.basis.position);
            // PushFinger::fires is 3.5 mm behind the face, and until then the cap goes in by .7 of that: 2.5 mm at step 14, 3.4 at 17, 3.7 at 18.
            float z=.5f/.7f*PushFinger::fires+.0003f*(std::clamp(float(step),10.f,18.f)-14);
            float clearance=.07f*std::clamp((9.f-float(step))*.25f,0.f,1.f);
            Vec press=minus(plus(Ignition::buttons[slot],scale(Ignition::push[slot],z-clearance)),tip);
            float reach=std::clamp(std::min(float(step),28.f-step)*.18f,0.f,1.f);
            target=plus(rest,scale(minus(press,rest),reach));
        }
        h.position=minus(target,eyePoint);
        h.position.z=-h.position.z;
    }
    cockpit.track(hands,pair);
    const auto& state=cockpit.ignition;
    REQUIRE(!state.pausePulse && state.ready()==(tick>=30*unsigned(Ignition::switches)-12) && state.powered==(tick>=ignitionTick));
    if(slot<Ignition::Count && step>=10 && step<=18){
        REQUIRE(state.hover[slot]);
        if(step==14) REQUIRE(std::abs(state.travel[slot]-.5f)<.03f);
        if(step==18) REQUIRE(state.travel[slot]==1);
    }
    for(unsigned i=0;i<Ignition::switches;++i) REQUIRE((state.travel[i]==1)==(tick>=30*i+18));
    auto nearPhase=[](float value,float expected){
        return std::abs(value-std::clamp(expected,0.f,1.f))<.001f;
    };
    float elapsed=(float(tick)-float(ignitionTick))*.01f;
    REQUIRE(tick<ignitionTick || std::abs(state.seconds-std::min(elapsed-Ignition::lead,Ignition::endAt))<.001f);
    REQUIRE((state.reveal==1)==(tick>=ignitionTick+650) && cockpit.starting()==(tick<ignitionTick+650));
    REQUIRE(tick>=ignitionTick || (!state.seconds && !state.light && !state.reveal));
    REQUIRE(nearPhase(state.light,1) || tick<ignitionTick+505);
    return true;
}
constexpr ac6::Vec purgeLean[]={{-.145f,0,.06f},{-.10f,0,0},{-.07f,0,0},{-.06f,0,0}};
static bool pressRocker(ac6::Cockpit& cockpit, ac6::Pair p,unsigned row,bool thumb){
    using namespace ac6;
    constexpr Vec pointing[]={{.34f,-.74f,.58f},{.33f,-.74f,.586f},
                             {-.05f,-.74f,.671f},{-.25f,-.74f,.625f}};
    auto k=PurgeMount::slots[row];
    Vec f=Pilot::unit(thumb?Vec{.12f,-.46f,.88f}:pointing[row],{0,-1,0});
    float yaw=-.5f*std::atan2(f.x,f.z),pitch=.5f*std::asin(f.y);
    HandInput hands[2]{};
    auto& h=hands[0];
    h.tracked=h.oriented=true;
    h.pressure=.70f;
    h.rotation={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
    if(thumb){
        h.trigger=.78f;
        const float roll=-2.51f*.5f;
        float c=std::cos(roll),s=std::sin(roll);
        auto q=h.rotation;
        h.rotation={q.x*c+q.y*s,q.y*c-q.x*s,q.z*c+q.w*s,q.w*c-q.z*s};
    }
    GlovePose raw;
    raw.update(h,p.panel);
    Vec tip=minus(thumb?AuxSwitches::thumbtip(raw,0):Ignition::fingertip(raw,0),raw.basis.position);
    unsigned events=0;
    for(int t=0;t<54;++t){
        // Down (PushFinger::fires) at t=14, 8 mm behind the face; at 13 it is 3 mm. Issue the command on that same sample.
        float depth=std::min(.010f,-.062f+.005f*t);
        Vec touch=plus(AuxSwitches::buttons[k],{0,-depth,0});
        h.position=Camera{}.fromXR(minus(minus(touch,tip),eyePoint));
        cockpit.track(hands,p,true);
        if(cockpit.aux.pulse!=AuxSwitches::None){
            REQUIRE(cockpit.aux.pulse==k && t==14);
            ++events;
        }
        p.time+=20000000LL;
    }
    REQUIRE(events==1 && cockpit.aux.hover[k] && cockpit.aux.progress==1);
    return true;
}
struct LayoutView {
    const char* name;
    ac6::Vec point,forward,up;
    float span;
    bool ortho,omitSeat;
};
constexpr LayoutView layoutViews[]={
    {"crown",{0,1.04f,-.27f},{0,1,0},{0,0,-1},1.12f,false,false},
    {"neck",{0,1.065f,.04f},{0,.60f,-.80f},{0,.80f,.60f},1.09f,false,false},
    {"shoulder",{.075f,1.05f,-.11f},{-.8f,0,-.6f},{0,1,0},.87f,false,false},
    {"purge",{-.407f,1.2f,.145f},{0,-1,0},{0,0,1},.177f,true,false},
    {"base",{-.378f,.94f,-.042f},{0,-.933f,.36f},{0,.36f,.933f},.402f,false,false},
    {"port",{.125f,1.13f,-.168f},{-.707107f,-.707107f,0},{-.707107f,.707107f,0},.78f,false,false},
    {"starboard",{-.125f,1.13f,-.168f},{.707107f,-.707107f,0},{.707107f,.707107f,0},.78f,false,false},
    {"front",{0,.56f,-.55f},{0,0,1},{0,1,0},.76f,true,true},
    {"rear",{0,.70f,.015f},{0,0,-1},{0,1,0},.86f,true,false},
    {"top",{0,2.6f,.015f},{0,-1,0},{0,0,1},1.19f,true,false},
    {"left",{-.296f,.67f,-.046f},{-1,0,0},{0,1,0},1.05f,true,false},
    {"right",{.296f,.67f,-.046f},{1,0,0},{0,1,0},1.05f,true,false},
    {"console",{0,1.19f,-.48f},{0,-.62f,.785f},{0,.785f,.62f},.94f,false,false},
    {"seat",{0,1.34f,.49f},{0,-.68f,-.733f},{0,.733f,-.68f},.84f,false,false},
    {"overhead",{0,2.45f,-.075f},{0,-1,0},{0,0,1},.65f,false,false}
};
template<bool preview,bool detail=false,bool pilot=false,bool ignition=false,bool flight=false,bool layout=false,bool mounts=false>
bool renderCockpit(ID3D12Device* d,ID3D12CommandQueue* q,const char* source,bool grips,
                   const wchar_t* gloveFile=nullptr,bool still=false,const ac6::CoreFit* measured=nullptr){
    constexpr UINT side=mounts?512:layout?1920:(pilot || ignition)?960:detail?448:preview?1440:320;
    constexpr UINT w=preview && !detail && !pilot && !ignition?2560:side,h=preview?side:180;
    const fs::path input=source;
    auto output=fs::path("build")/("replay-"+input.filename().string());
    fs::create_directories(output);
    ac6::Cockpit cockpit;
    REQUIRE(cockpit.open(d,side,side,fmt,L"offline/addons/cockpit.ac6mesh",gloveFile));
    cockpit.layout=layout;
    if(pilot) REQUIRE(cockpit.hasPilot() && cockpit.textured());
    if(ignition){
        REQUIRE(cockpit.hasGloves());
        cockpit.showPilot=cockpit.hasPilot();
        cockpit.enableIgnition(true);
        REQUIRE(cockpit.ignitionEnabled() && cockpit.starting());
    }
    ervr::Dx12Blitter blit;
    REQUIRE(blit.Ensure(d));
    ComPtr<ID3D12Resource> src,dst,upload,read;
    D3D12_RESOURCE_DESC desc{};
    desc.Width=w;desc.Height=h;desc.Format=fmt;
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&src)));
    desc.Width=desc.Height=side;desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&dst)));
    desc.Width=w*h*4;desc.Height=1;desc.Format=DXGI_FORMAT_UNKNOWN;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags=D3D12_RESOURCE_FLAG_NONE;
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    heap.Type=D3D12_HEAP_TYPE_UPLOAD;
    OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&upload)));
    constexpr UINT readPitch=(side*4+255)&~255u;
    desc.Width=readPitch*side;
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    ComPtr<ID3D12Fence> fence;
    OK(d->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
    OK(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&allocator)));
    OK(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
    OK(list->Close());
    ID3D12CommandList* lists[]={list.Get()};
    ac6::Seat seat;
    auto rgb=std::make_unique<RGB>(w*h*3);
    D3D12_RANGE empty{};
    ComPtr<ID3D12Resource> hud,hudUpload;
    if(preview && !grips && !ignition){
        // The local layout fixture has a 107 px legend above the 1080 px gameplay region.
        cockpit.referenceObjective=true;
        std::ifstream file("build/UI.dds",std::ios::binary);
        REQUIRE(file.seekg(148+1916*4*107));
        constexpr UINT pitch=7680;
        desc.Width=pitch*1080;
        heap.Type=D3D12_HEAP_TYPE_UPLOAD;
        OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_GENERIC_READ,nullptr,IID_PPV_ARGS(&hudUpload)));
        char* data=nullptr;
        OK(hudUpload->Map(0,&empty,reinterpret_cast<void**>(&data)));
        for(int i=0;i<1080;++i){
            REQUIRE(file.read(data+i*pitch,1916*4));
            if(flight || layout) ac6::SeatFixture::separate(reinterpret_cast<unsigned char*>(data+i*pitch),i);
        }
        hudUpload->Unmap(0,nullptr);
        desc.Width=1916;desc.Height=1080;desc.Format=fmt;
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        heap.Type=D3D12_HEAP_TYPE_DEFAULT;
        OK(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&hud)));
        OK(list->Reset(allocator.Get(),nullptr));
        D3D12_TEXTURE_COPY_LOCATION to{},from{};
        to.pResource=hud.Get();
        from.pResource=hudUpload.Get();from.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint.Footprint={fmt,1916,1080,1,pitch};
        list->CopyTextureRegion(&to,0,0,0,&from,nullptr);
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Transition={hud.Get(),0,D3D12_RESOURCE_STATE_COPY_DEST,D3D12_RESOURCE_STATE_RENDER_TARGET};
        list->ResourceBarrier(1,&barrier);
        OK(list->Close());q->ExecuteCommandLists(1,lists);
        OK(q->Signal(fence.Get(),1));
        OK(fence->SetEventOnCompletion(1,nullptr));
    }
    unsigned ticket=preview?1:0;
    unsigned minCovered=side*side,maxCovered=0;
    unsigned changed=0,compared=0;
    std::array<RGB,2> baseline,neutral;
    std::array<ac6::CoreFit,17> profiles{};
    if(measured){
        REQUIRE(mounts);
        profiles[0]=*measured;
    }else if(mounts){
        std::ifstream stream("build/stock-mounts.txt");
        for(auto& p:profiles){
            auto m=ac6::CoreFit::read(stream);
            REQUIRE(m && m->cover().valid());
            for(auto& old:profiles) REQUIRE(old.id!=m->id);
            p=*m;
        }
        REQUIRE((stream>>std::ws).eof());
    }
    const unsigned frames=measured?1:mounts?unsigned(profiles.size()):layout?1:flight?24:ignition?ignitionTick+891:pilot?unsigned(std::size(pilotFrames)):still?1:detail?48:grips?8:preview?1:180;
    for(unsigned frame=0;frame<frames;++frame){
        float phase=frame*.034906585f,yaw=.33f*std::sin(phase);
        ac6::Rot head{0,std::sin(yaw),0,std::cos(yaw)};
        ac6::Vec centre{.105f*std::sin(phase),.045f*std::sin(phase*2),.075f*std::sin(phase*3)};
        if(flight){
            cockpit.cinema=frame>=5 && frame<8;
            cockpit.damage=frame>=11 && frame<=13?frame-11:frame==1?1:frame==2?2:0;
            cockpit.showPilot=(frame>=11 && frame<=13) || frame>=16;
            float angle=frame==3?.53f:frame==4?-.53f:frame==7?.24f:frame==9?-.32f:0;
            float pitch=frame<=2?-.23f:frame<=4?-.05f:frame==10?-.38f:frame>=11?-.34f:0;
            centre=frame==6?ac6::Vec{.14f,0,-.15f}:frame==15?ac6::Vec{-.17f,0,-.07f}:ac6::Vec{};
            if(frame>=14){
                ac6::Vec aim{-.452f,.520f,.14f};
                if(frame>=16){
                    centre=purgeLean[(frame-16)%4];centre.z=-centre.z;
                    aim=ac6::AuxSwitches::buttons[ac6::PurgeMount::slots[(frame-16)%4]];
                }
                auto delta=ac6::minus(aim,ac6::plus(ac6::eyePoint,ac6::Camera{}.fromXR(centre)));
                angle=-.5f*std::atan2(delta.x,delta.z);
                pitch=.5f*std::atan2(delta.y,std::hypot(delta.x,delta.z));
            }
            head={std::cos(angle)*std::sin(pitch),std::sin(angle)*std::cos(pitch),
                  -std::sin(angle)*std::sin(pitch),std::cos(angle)*std::cos(pitch)};
        }else if(ignition){
            head={-std::sin(.08f),0,0,std::cos(.08f)};
            centre={};
        }else if(pilot){
            head=pilotFrames[frame].orientation();
            centre=pilotFrames[frame].centre;
            cockpit.hideCabin=false;
            cockpit.showPilot=frame!=0;
        }else if(grips){
            head={-std::sin(.35f),0,0,std::cos(.35f)};
            centre={};
        }
        XrView views[2]{};
        for(unsigned i=0;i<2;++i){
            views[i].pose={head,ac6::plus(centre,ac6::rotate(head,{i?.032f:-.032f,0,0}))};
            views[i].fov=i?XrFovf{-.742f,.950f,.759f,-.933f}:XrFovf{-.959f,.735f,.769f,-.925f};
        }
        if(preview) for(auto& v:views) v.fov={-.76f,.76f,.76f,-.76f};
        if(flight && frame>=14) for(auto& v:views) v.fov={-.255f,.255f,.255f,-.255f};
        if(ignition && (frame==14 || (frame%30==18 && frame<=ignitionTick))){
            float yaw=frame/30<unsigned(ac6::Ignition::BattLeft)?.25f:-.25f,pitch=-.35f;
            head={std::cos(yaw)*std::sin(pitch),std::sin(yaw)*std::cos(pitch),
                  -std::sin(yaw)*std::sin(pitch),std::cos(yaw)*std::cos(pitch)};
            for(int i=0;i<2;++i) views[i].pose={head,ac6::rotate(head,{i?.032f:-.032f,0,0})};
        }
        if(ignition) for(auto& v:views) v.fov={-.49f,.49f,.49f,-.49f};
        XrTime stamp=ignition?1000000000LL+10000000LL*frame:frame+1;
        if(flight) stamp=90000000LL+frame*50000000LL;
        if(flight && frame>=16) stamp+=(frame-16)*1080000000LL;
        ac6::Camera mount{};
        if(mounts){
            auto& m=profiles[frame];
            ac6::Camera bind{{0,0,-1},{-.6f,.8f,0},{.8f,.6f,0},{3,2,7}};
            auto body=ac6::BodySample::bindPose(stamp,m.id,bind,m,1);
            REQUIRE(body && !body->locate(stamp+1,1) && !body->locate(stamp,2));
            auto pose=body->locate(stamp,1);
            REQUIRE(pose);
            mount=*pose;
            auto delta=ac6::minus(mount.position,bind.position);
            REQUIRE(std::abs(ac6::dot(delta,bind.up)-m.eye.y)<.00001f);
            REQUIRE(std::abs(ac6::dot(delta,bind.forward)-m.eye.z)<.00001f);
            REQUIRE(std::abs(ac6::dot(delta,bind.right)-m.eye.x)<.00001f);
            for(int tick=0;tick<=120;++tick)
                REQUIRE(ac6::mockbody::motion(m,stamp+tick,float(tick-60)/60));
            for(unsigned i=0;i<2;++i) views[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
        }
        auto pair=seat.locate(stamp,mount,views,16.f/9);
        REQUIRE(pair && std::abs(pair->panel.position.z+2)<1e-5f);
        if(mounts){
            pair->lining=profiles[frame].cover();
            ac6::HandInput hands[2]{};
            cockpit.track(hands,*pair);
            REQUIRE(cockpit.cover && cockpit.cover->valid());
            auto a=pair->eye[0].camera.position,b=pair->eye[1].camera.position;
            REQUIRE(std::abs(ac6::dot(ac6::minus(b,a),mount.right)-.064f)<.0001f);
            REQUIRE(ac6::dot(pair->eye[0].camera.up,mount.up)>.9999f);
        }else if(flight){
            ac6::HandInput hands[2]{};
            pair->gameFov=.78f;
            pair->gameAspect=16.f/9;
            if(frame>=10 && frame<=12){
                for(int i=0;i<2;++i){
                    hands[i].position=ac6::Camera{}.fromXR(ac6::minus(ac6::grips[i],ac6::eyePoint));
                    hands[i].tracked=hands[i].oriented=hands[i].force=true;
                    hands[i].pressure=frame==10?0:.12f;
                }
            }
            if(frame>=16) REQUIRE(pressRocker(cockpit,*pair,(frame-16)%4,frame>=20));
            else cockpit.track(hands,*pair,frame==0 || frame==3 || frame==4 || frame>=11);
            if(frame>=11) for(auto& side:cockpit.levers.side) REQUIRE(side.latched==(frame<=12));
        }else if(ignition){
            REQUIRE(trackIgnition(cockpit,*pair,frame));
            if(!ignitionShot(frame)) continue;
        }else if(grips){
            REQUIRE(cockpit.hasGloves());
            ac6::HandInput hands[2]{};
            for(int i=0;i<2;++i){
                auto& hand=hands[i];
                hand.position=ac6::minus(ac6::grips[i],ac6::eyePoint);
                hand.position.z=-hand.position.z;
                hand.force=true;
                hand.oriented=hand.tracked=pilot || detail || (frame>0 && frame<7);
                hand.pressure=(pilot || detail || frame>=2)?.12f:0;
                if(detail){
                    float phase=frame*6.2831853f/48.f;
                    hand.trigger=.5f-.5f*std::cos(phase*2);
                    hand.stick={std::sin(phase),.74f*std::sin(phase*2)};
                    hand.click=frame>=22 && frame<=26;
                }else if(!pilot){
                    hand.trigger=frame==3+unsigned(i)?1.f:0.f;
                    if(frame==5+unsigned(i)) hand.stick={i?.8f:-.8f,.6f};
                }
            }
            cockpit.track(hands,*pair);
            for(auto& lever:cockpit.levers.side) REQUIRE(lever.latched==(pilot || detail || (frame>=2 && frame<7)));
        }else if(preview && !layout && cockpit.hasGloves()){
            ac6::HandInput hands[2]{};
            for(int i=0;i<2;++i){
                hands[i].position={i?.186f:-.186f,-.095f,-.381f};
                hands[i].tracked=hands[i].oriented=hands[i].force=true;
                hands[i].pressure=i?.095f:0.f;
                hands[i].trigger=i?.92f:.04f;
            }
            cockpit.track(hands,*pair);
        }
        // Four views per eye plus two matched side views with just the
        // sockets removed. Keep the original seams, collar and interior.
        constexpr unsigned extras=12;
        const bool moving=mounts && (measured || profiles[frame].id==4010);
        const unsigned cameraCount=mounts?extras+(measured?18:!frame?3*(ac6::Ignition::Count+4):moving?18:profiles[frame].id==8070?122:0):
            layout?unsigned(std::size(layoutViews)):(pilot && frame) ||
            (flight && (frame==3 || frame==8 || frame>=16))?3u:detail?6u:2u;
        for(unsigned camera=0;camera<cameraCount;++camera){
            const unsigned eye=camera%2;
            char name[32];
            sprintf_s(name,"motion-%03u-%c.ppm",frame,eye?'R':'L');
            if(preview) sprintf_s(name,"pair-90-%c.ppm",eye?'R':'L');
            const bool sweep=mounts && frame && !moving && camera>=extras;
            const bool animated=moving && camera>=extras;
            cockpit.hideSockets=mounts && camera>=8 && camera<extras;
            if(mounts && camera>=extras && !sweep && !animated){
                using namespace ac6;
                unsigned slot=(camera-extras)/3;
                unsigned phase=(camera-extras)%3;
                cockpit.isolateSwitch(slot,phase*.5f);
                const bool starts=slot<Ignition::Count,batt=starts && slot>=unsigned(Ignition::BattLeft) && slot<unsigned(Ignition::Starter);
                Vec target=starts?Ignition::buttons[slot]:AuxSwitches::buttons[PurgeMount::slots[slot-Ignition::Count]];
                Vec offset=slot<=unsigned(Ignition::Rdy)?Vec{.063f,.064f,-.021f}:batt?Vec{-.073f,.047f,-.031f}:
                    starts?Vec{-.065f,.043f,-.056f}:Vec{.059f,.048f,.022f};
                Vec f=Pilot::unit(scale(offset,-1),{0,0,1});
                Vec r=Pilot::unit(cross({0,1,0},f),{1,0,0});
                auto& e=pair->eye[eye];
                e.cabin={r,cross(f,r),f,minus(plus(target,offset),eyePoint)};
                e.l=e.d=-.37f;e.r=e.u=.37f;
                sprintf_s(name,"switch-%u-%u.ppm",slot,phase);
                std::fill(rgb->begin(),rgb->end(),102);
            }else if(mounts){
                using namespace ac6;
                auto& m=profiles[frame];
                auto& e=pair->eye[eye];
                unsigned angle=sweep?0:cockpit.hideSockets?camera/2-3:camera/2;
                if(animated){
                    auto phase=(camera-extras)/6;
                    angle=((camera-extras)/2)%3;
                    if(!eye){
                        pair->time=3000000000LL+phase*350000000LL;
                        auto body=mockbody::motion(m,pair->time,float(phase)-1.f);
                        REQUIRE(body);
                        pair->lining=body->lining();
                        HandInput hands[2]{};
                        cockpit.track(hands,*pair);
                    }
                }
                if(sweep && !eye){
                    pair->time=3000000000LL+50000000LL*((camera-extras)/2);
                    HandInput hands[2]{};
                    cockpit.track(hands,*pair);
                }
                Vec f=angle==0?minus(m.neck,m.eye):
                      angle==1?minus(m.left,m.eye):angle==2?minus(m.right,m.eye):Vec{0,-.25f,1};
                f=Pilot::unit(f,{0,0,1});
                Vec r=angle==0?Pilot::unit(cross(f,{0,0,1}),{1,0,0}):Pilot::unit(cross({0,1,0},f),{1,0,0});
                Vec u=cross(f,r);
                e.cabin={r,u,f,scale(r,eye?.032f:-.032f)};
                e.l=e.d=angle==0?-.64f:-.98f;
                e.r=e.u=-e.l;
                sprintf_s(name,"%04u-%u-%c.ppm",m.id,angle,eye?'R':'L');
                if(cockpit.hideSockets) sprintf_s(name,"%04u-%u-%c-bare.ppm",m.id,angle,eye?'R':'L');
                if(sweep) sprintf_s(name,"scan-%02u-%c.ppm",(camera-extras)/2,eye?'R':'L');
                if(animated) sprintf_s(name,"move-%u-%u-%c.ppm",(camera-extras)/6,angle,eye?'R':'L');
                std::fill(rgb->begin(),rgb->end(),102);
            }else if(layout){
                const auto& view=layoutViews[camera];
                cockpit.layout=camera>=3;
                // Synthetic joint positions for a seam and coverage check only.
                if(camera<3) cockpit.cover=ac6::CoreCover::fromJoints(
                    {0,1.90f,-.59f},{0,2.16f,-.53f},{-1.55f,1.62f,-.55f},{1.55f,1.62f,-.55f});
                else cockpit.cover.reset();
                auto& e=pair->eye[eye];
                cockpit.parallelView=view.ortho;
                cockpit.omitSeat=view.omitSeat;
                e.cabin={ac6::cross(view.up,view.forward),view.up,view.forward,ac6::minus(view.point,ac6::eyePoint)};
                e.l=e.d=-view.span;e.r=e.u=view.span;
                sprintf_s(name,"%s.ppm",view.name);
                std::fill(rgb->begin(),rgb->end(),92);
            }else if(flight){
                sprintf_s(name,"flight-%d-%c.ppm",frame,eye?'R':'L');
                if(camera==2 && frame<16){
                    // Centre-eye inspection of the whole arch, in addition to
                    // the normal stereo pair. Never change the HMD frustum.
                    auto& e=pair->eye[eye];
                    e.cabin=ac6::Camera{};
                    e.l=e.d=-1.48f; e.r=e.u=1.48f;
                    sprintf_s(name,"panorama-%d.ppm",frame);
                }else if(camera==2){
                    using namespace ac6;
                    Vec cap=AuxSwitches::buttons[PurgeMount::slots[(frame-16)%4]];
                    Vec point=plus(cap,{.054f,.052f,.102f});
                    Vec f=Pilot::unit(minus(plus(cap,{0,.018f,0}),point),{0,0,-1});
                    Vec r=Pilot::unit(cross({0,1,0},f),{-1,0,0});
                    auto& e=pair->eye[eye];
                    e.cabin={r,cross(f,r),f,minus(point,eyePoint)};
                    e.l=e.d=-.49f;e.r=e.u=.49f;
                    sprintf_s(name,"flight-%d-pad.ppm",frame);
                }
                if(frame>=8 && frame<=13){
                    auto file=fs::path("build/garage-1440-motion")/(eye?"pair-90-R.ppm":"pair-90-L.ppm");
                    REQUIRE(load(file,*rgb,"2560 1440"));
                }else std::fill(rgb->begin(),rgb->end(),74);
            }else if(ignition){
                sprintf_s(name,"%03u-%s-%c.ppm",frame,ignitionShot(frame),eye?'R':'L');
                std::fill(rgb->begin(),rgb->end(),74);
            }else if(grips){
                sprintf_s(name,"grip-%u-%c.ppm",frame,eye?'R':'L');
                if(pilot){
                    // Keep IK driven by the headset pair, even for the inspection view.
                    cockpit.hideCabin=camera==2;
                    if(cockpit.hideCabin) observer(pair->eye[eye]);
                    sprintf_s(name,"%s-%s.ppm",pilotFrames[frame].name,camera==2?"body":eye?"R":"L");
                }else if(detail){
                    // Thumb, trigger, inner fingers, heel, fingertip pads and knuckles.
                    using namespace ac6;
                    auto unit=[](Vec v){return scale(v,1/std::sqrt(dot(v,v)));};
                    constexpr Vec cameras[]={{.275f,.776f,-.052f},{.218f,.713f,.306f},
                                             {.169f,.65f,.070f},{.341f,.571f,.033f},
                                             {.464f,.585f,.312f},{.543f,.681f,.204f}};
                    constexpr Vec targets[]={{.001f,.010f,-.005f},{.001f,.010f,-.005f},
                                             {-.011f,-.018f,-.022f},{.021f,-.043f,-.036f},
                                             {.011f,-.046f,.001f},{.024f,-.030f,-.014f}};
                    Vec point=cameras[camera];
                    Vec aim=plus(ac6::grips[1],targets[camera]);
                    Vec forward=unit(minus(aim,point));
                    Vec right=unit(cross({0,1,0},forward));
                    auto& e=pair->eye[eye];
                    e.cabin={right,cross(forward,right),forward,minus(point,eyePoint)};
                    e.l=e.d=-.46f;e.r=e.u=.46f;
                    sprintf_s(name,"control-%02u-%c.ppm",frame,char('A'+camera));
                }
                std::fill(rgb->begin(),rgb->end(),74);
            }else REQUIRE(load(input/name,*rgb,preview?"2560 1440":"320 180"));
            unsigned char* pixels=nullptr;
            OK(upload->Map(0,&empty,reinterpret_cast<void**>(&pixels)));
            for(unsigned i=0;i<w*h;++i){
                memcpy(pixels+i*4,rgb->data()+i*3,3);
                pixels[i*4+3]=255;
            }
            upload->Unmap(0,nullptr);
            OK(allocator->Reset());
            OK(list->Reset(allocator.Get(),nullptr));
            D3D12_TEXTURE_COPY_LOCATION image{},staging{};
            image.pResource=src.Get();
            staging.pResource=upload.Get();staging.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            staging.PlacedFootprint.Footprint={fmt,w,h,1,w*4};
            list->CopyTextureRegion(&image,0,0,0,&staging,nullptr);
            OK(list->Close());q->ExecuteCommandLists(1,lists);
            ervr::BlitParams bp;
            bp.srcIsShaderResource=true;
            if(preview) bp.eyeWarp=pair->eye[eye].warp.data();
            cockpit.bind(bp,pair->eye[eye],hud.Get(),eye,ignition?dst.Get():nullptr);
            REQUIRE(blit.Copy(q,src.Get(),D3D12_RESOURCE_STATE_COPY_DEST,dst.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,bp));
            OK(list->Reset(allocator.Get(),nullptr));
            D3D12_RESOURCE_BARRIER b{};
            b.Transition={dst.Get(),0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
            list->ResourceBarrier(1,&b);
            staging.pResource=read.Get();
            staging.PlacedFootprint.Footprint={fmt,side,side,1,readPitch};
            image.pResource=dst.Get();
            list->CopyTextureRegion(&staging,0,0,0,&image,nullptr);
            std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
            list->ResourceBarrier(1,&b);
            OK(list->Close());q->ExecuteCommandLists(1,lists);
            OK(q->Signal(fence.Get(),++ticket));
            OK(fence->SetEventOnCompletion(ticket,nullptr));
            OK(d->GetDeviceRemovedReason());
            OK(read->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
            unsigned coverage=0;
            unsigned black=0,white=0,gray=0,close=0;
            unsigned maskError=0,hot=0,sparks=0,spill=0;
            auto mask=flight?ac6::projectCinema(*pair,pair->gameBase,pair->gameFov,pair->gameAspect):std::nullopt;
            unsigned changedSide[2]{};
            unsigned lampPixels[2]{};
            unsigned footwell=0;
            unsigned tint=0,tinted=0;
            if(grips && !frame) baseline[eye].assign(pixels,pixels+readPitch*side);
            if(flight && frame==11) baseline[eye].assign(pixels,pixels+readPitch*side);
            if(grips && !pilot && frame==2) neutral[eye].assign(pixels,pixels+readPitch*side);
            const bool bodyView=pilot && camera==2;
            if(bodyView && frame==1) neutral[eye].assign(pixels,pixels+readPitch*side);
            const auto& reference=bodyView?neutral[eye]:baseline[eye];
            std::ofstream ppm(output/name,std::ios::binary);
            ppm<<"P6\n"<<side<<" "<<side<<"\n255\n";
            std::array<unsigned char,side*3> row{};
            for(unsigned y=0;y<side;++y){
                float sy=std::clamp((y+.5f)*h/side-.5f,0.f,float(h-1));
                unsigned y1=unsigned(sy),y2=std::min(y1+1,h-1);
                for(unsigned x=0;x<side;++x){
                    auto p=pixels+y*readPitch+4*x;
                    memcpy(&row[3*x],p,3);
                    if(flight){
                        if(frame==12){
                            const auto* prev=&baseline[eye][y*readPitch+4*x];
                            // The instruments turn red at low AP: in the game's light that falls on the whole cabin, as a tint.
                            if(memcmp(p,prev,3) && (x<side/4 || x>side*3/4)){
                                REQUIRE(ac6::scenelight::requested()!=0);
                                for(int k=0;k<3;++k) tint=std::max(tint,unsigned(std::abs(int(p[k])-int(prev[k]))));
                                ++tinted;
                            }
                            const int lamp=switchLamp(pair->eye[eye],(x+.5f)/side,(y+.5f)/side);
                            if(lamp>=0 && p[1]>p[0]*3/2 && !memcmp(p,prev,3)) ++lampPixels[lamp];
                        }
                        bool world=p[0]==74 && p[1]==74 && p[2]==74;
                        gray+=world;
                        black+=p[0]<4 && p[1]<4 && p[2]<4;
                        hot+=p[0]>96 && p[0]>p[1]*2;
                        spill+=y>side*55/100 && (x<side/4 || x>side*3/4) && p[0]>55 && p[0]>p[1]*2;
                        sparks+=y<side*43/100 && p[0]>180 && p[1]>80 && p[1]<224 && p[2]<62;
                        if(cockpit.cinema && (!mask || mask->eye[eye].contains((x+.5f)/side,(y+.5f)/side)!=world)) ++maskError;
                    }
                    if(ignition){
                        black+=p[0]<4 && p[1]<4 && p[2]<4;
                        white+=p[0]>245 && p[1]>245 && p[2]>245;
                        gray+=p[0]==74 && p[1]==74 && p[2]==74;
                        close+=std::abs(p[0]-74)<9 && std::abs(p[1]-74)<9 && std::abs(p[2]-74)<9;
                    }
                    if(grips && !detail && !pilot && x>=side*48/100 && x<side*52/100 &&
                       y>=side*50/100 && y<side*62/100 && p[0]==74 && p[1]==74 && p[2]==74)
                        ++footwell;
                    if(grips) coverage+=memcmp(p,&reference[y*readPitch+4*x],3)!=0;
                    if(grips && !pilot && frame>=3 && frame<=6)
                        changedSide[x>=side/2]+=memcmp(p,&neutral[eye][y*readPitch+4*x],3)!=0;
                    if(preview) continue;
                    float delta=0;
                    for(int c=0;c<3;++c){
                        float a=(*rgb)[(y1*w+x)*3+c],b=(*rgb)[(y2*w+x)*3+c];
                        delta+=std::abs(p[c]-(a+(b-a)*(sy-y1)));
                    }
                    coverage+=delta>10;
                    if(y>=150 && y<170 && x>=150 && x<170){++compared;changed+=delta>10;}
                }
                ppm.write(reinterpret_cast<const char*>(row.data()),row.size());
            }
            read->Unmap(0,&empty);
            REQUIRE(ppm);
            if(mounts) std::cout<<name<<" mounted\n";
            if(flight){
                std::cout<<name<<" gray "<<gray<<" black "<<black<<" red "<<hot<<" sparks "<<sparks<<" mask error "<<maskError<<"\n";
                if(frame==1) REQUIRE(hot>side*side/50);
                if(frame==2) REQUIRE(black>side*side/5 && gray<side && sparks==0);
                if(frame==12){
                    std::cout<<"Switch lamp pixels still green at low AP "<<lampPixels[0]<<" "<<lampPixels[1]<<"\n";
                    REQUIRE(lampPixels[0] && lampPixels[1]);
                    std::cout<<"Low AP outside the middle: "<<tinted<<" pixels, at most "<<tint<<"\n";
                    REQUIRE(tint<=16);
                    REQUIRE(spill<side*side/100);
                }
                if(frame==13) REQUIRE(black>side*side/10 && spill<side && hot<side); // all of it goes out first: cabin_emergency.hpp
                if(cockpit.cinema) REQUIRE(maskError<12 && black>side*side/4 && gray>side*side/10);
            }else if(ignition){
                std::cout<<name<<" black "<<black<<" white "<<white<<" gray "<<gray<<" close "<<close<<"\n";
                constexpr unsigned area=side*side;
                if(frame==0 || frame==89) REQUIRE(black>area/10);
                // Never a white field, nothing of the outside before its time, and no jump when the picture stands.
                REQUIRE(white<area/200);
                if(frame>=ignitionTick && frame<=ignitionTick+435) REQUIRE(gray<area/200);
                if(frame==ignitionTick) REQUIRE(black>area/10);
                // Through the blurred copies at this moment: they are as bright as the picture.
                if(frame==ignitionTick+603) REQUIRE(close>area/3);
                if(frame==ignitionTick+649) REQUIRE(cockpit.starting() && close>area/10);
                if(frame==ignitionTick+650 || frame==ignitionTick+890) REQUIRE(!cockpit.starting() && gray>area/10);
            }else if(pilot){
                if(frame==1 && camera<2){
                    std::cout<<name<<" body pixels vs gloves "<<coverage<<"\n";
                    REQUIRE(coverage>side*side/100 && coverage<side*side*3/4);
                }
                if(bodyView && frame>=3){
                    std::cout<<name<<" changed pixels vs seated "<<coverage<<"\n";
                    REQUIRE(coverage>side*side/500);
                }
            }else if(grips && !detail){
                REQUIRE(footwell>side*side*.004);
                std::cout<<"Hand frame "<<frame<<" eye "<<eye<<" changed "<<coverage
                         <<" controls "<<changedSide[0]<<"/"<<changedSide[1]<<"\n";
                REQUIRE((frame>0 && frame<7)?coverage>1000:coverage==0);
                if(frame>=3 && frame<=6){
                    unsigned hand=(frame-3)%2;
                    // The trigger of stick.ac6mesh lies behind the stick: little of it shows from the seat.
                    REQUIRE(changedSide[hand]>(frame<5 && cockpit.newSticks()?8u:25u) && !changedSide[1-hand]);
                }
            }
            minCovered=std::min(minCovered,coverage);
            maxCovered=std::max(maxCovered,coverage);
        }
    }
    blit.Release();
    if(ignition){std::cout<<"Ignition preview completed in "<<output<<"\n";return true;}
    if(pilot){std::cout<<"Pilot preview completed in "<<output<<"\n";return true;}
    if(preview){std::cout<<(grips?"Lever grip preview completed\n":"Garage panel preview completed\n");return true;}
    std::cout<<"Garage cabin replay: "<<ticket/2<<" pairs; coverage "<<minCovered*100./side/side
             <<" to "<<maxCovered*100./side/side<<"%; center changes "<<changed<<"/"<<compared<<"\n";
    return minCovered>side*side/100 && maxCovered<side*side*.95;
}

bool replayCockpit(ID3D12Device* d,ID3D12CommandQueue* q,const char* source,bool preview,bool grips){
    return preview?renderCockpit<true>(d,q,source,grips):renderCockpit<false>(d,q,source,false);
}

bool previewControls(ID3D12Device* d,ID3D12CommandQueue* q,bool candidate,bool still){
    if(candidate)
        return renderCockpit<true,true>(d,q,still?"still":"candidate",true,L"build/grip-candidate/glove.ac6mesh",still);
    return renderCockpit<true,true>(d,q,"controls",true);
}

bool previewPilot(ID3D12Device* d,ID3D12CommandQueue* q){
    return renderCockpit<true,false,true>(d,q,"pilot",true);
}

bool previewIgnition(ID3D12Device* d,ID3D12CommandQueue* q){
    return renderCockpit<true,false,false,true>(d,q,"ignition",false);
}
bool previewFlight(ID3D12Device* d,ID3D12CommandQueue* q){
    REQUIRE(deckRockers());
    return renderCockpit<true,false,false,false,true>(d,q,"flight",false);
}
bool previewLayout(ID3D12Device* d,ID3D12CommandQueue* q){
    return renderCockpit<true,false,false,false,false,true>(d,q,"layout",false);
}
bool previewMounts(ID3D12Device* d,ID3D12CommandQueue* q){
    return renderCockpit<true,false,false,false,false,false,true>(d,q,"mounts",false);
}

// Never substitute the older envelope estimates for an absent or ambiguous
// bind rig. Drawn model matching is checked separately by check_measured.py.
bool previewMeasured(ID3D12Device* d,ID3D12CommandQueue* q,const char* source,const char* number){
    const fs::path path(source);
    REQUIRE(path.filename()=="core-joints.txt");
    unsigned id{};
    const auto end=number+std::strlen(number);
    auto parsed=std::from_chars(number,end,id);
    REQUIRE(parsed.ec==std::errc{} && parsed.ptr==end && ac6::rig::stock(id));
    std::ifstream stream(path);
    std::optional<ac6::CoreFit> fit;
    std::string line;
    while(std::getline(stream,line)){
        std::istringstream row(line);
        unsigned current{};
        ac6::rig::Joints j{};
        REQUIRE(row>>current && ac6::rig::stock(current));
        for(auto p:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right})
            REQUIRE(row>>p->x>>p->y>>p->z);
        REQUIRE((row>>std::ws).eof());
        if(current!=id) continue;
        REQUIRE(!fit);
        fit=ac6::rig::place(id,j);
        REQUIRE(fit);
    }
    REQUIRE(stream.eof() && !stream.bad() && fit);
    const auto run="measured-"+path.parent_path().filename().string()+"-"+std::to_string(id);
    const auto manifest=fs::path("build")/("replay-"+run)/"fit.txt";
    fs::create_directories(manifest.parent_path());
    std::ofstream out(manifest);
    REQUIRE(out);
    REQUIRE((renderCockpit<true,false,false,false,false,false,true>(d,q,run.c_str(),false,nullptr,false,&*fit)));
    out.precision(9);
    out<<id;
    for(auto p:{fit->eye,fit->spine,fit->neck,fit->head,fit->left,fit->right})
        out<<" "<<p.x<<" "<<p.y<<" "<<p.z;
    out<<"\n";
    out.close();
    REQUIRE(out);
    std::cout<<"Measured bind rig, simulated movement: "<<manifest<<"\n";
    return true;
}
