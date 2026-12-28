#include "cockpit.hpp"
#include <dxgi1_4.h>
#include <filesystem>
#include <iostream>

using namespace ac6;
using Microsoft::WRL::ComPtr;
namespace fs=std::filesystem;
#define CHECK(c) do{if(!(c)){std::cerr<<"Voice panel line "<<__LINE__<<" "<<#c<<"\n";return false;}}while(0)
#define HR(c) CHECK(SUCCEEDED(c))

static bool interaction(){
    for(int i=0;i<4;++i){
        VoicePanel v;
        CHECK(!v.enabled);
        GlovePose hands[2]{};
        int side=i%2;
        auto& g=hands[side];
        g.visible=true;
        g.grip=.15f;
        g.index=i<2?.15f:.9f;       // the thumb works them when the index finger does not point
        auto local=i<2?Ignition::fingertip(g,side):AuxSwitches::thumbtip(g,side);
        auto move=[&](Vec p,float dt=.011f){
            g.basis.position=minus(p,local);
            v.update(hands,dt,true);
        };
        auto touch=[&](Vec p){
            move(plus(p,scale(v.out,.06f)));
            move(p);
        };
        auto flip=[&]{
            auto p=v.tip();
            touch(p);
            move(plus(p,scale(v.up,v.enabled?-.015f:.015f)));
        };
        // Recovery on the control itself cannot arm or complete a gesture.
        move(v.tip());
        move(plus(v.tip(),scale(v.up,.015f)));
        CHECK(!v.enabled);
        flip(); CHECK(v.enabled);
        flip(); CHECK(!v.enabled);
        g.actuator[3]=1;
        flip(); CHECK(!v.enabled);
        g.actuator[3]=0;
        auto initial=v.volume;
        // Straight over it, nothing. Round on it, clockwise, louder (tests/circle_turn.cpp has the rest).
        initial=v.volume=.2f;
        touch(plus(v.knob,{-.02f,0,0}));
        for(int k=-20;k<=20;++k) move(plus(v.knob,{.001f*float(k),0,0}));
        CHECK(v.volume==initial && v.digit()<0);
        auto round=[&](float turns){
            const int n=int(std::abs(turns)*60);
            for(int k=0;k<=n;++k){
                const float a=6.2831853f*turns*float(k)/float(n);
                move(plus(v.knob,plus(Vec{.010f*std::sin(a),0,0},plus(scale(v.up,.010f*std::cos(a)),scale(v.out,.002f)))));
            }
        };
        touch(plus(v.knob,scale(v.up,.010f)));
        round(.3f);
        CHECK(v.volume>initial+.10f && v.digit()==i);
        for(int k=0;k<15;++k) move(plus(v.knob,plus(Vec{.010f*std::sin(1.8849556f),0,0},plus(scale(v.up,.010f*std::cos(1.8849556f)),scale(v.out,.002f)))));
        CHECK(v.volume>initial+.32f && v.volume<initial+.42f && v.digit()==i);      // the knob has caught up: 108 of its 289 degrees
        round(1);
        CHECK(v.volume==1);
        move(plus(v.knob,{-.01f,0,0}),.4f);
        CHECK(v.volume==1 && v.digit()<0);
        flip(); CHECK(v.enabled);
        v.set(false);
        CHECK(!v.enabled && v.volume==1);
        flip(); CHECK(v.enabled);
    }
    return true;
}

// The glove settles on the controls; what the panels read does not change.
static bool settles(){
    using M=SwitchMagnet;
    const Vec out=VoicePanel::out,up=VoicePanel::up;
    auto length=[](Vec v){return std::sqrt(dot(v,v));};
    VoicePanel voice;
    armtrace::Panel trace;
    // Every control: toward it beside it, 9 mm at most, nothing from 5 cm on, no step on the way.
    for(int k=0;k<4;++k){
        const Vec at=k==0?voice.tip():k==1?VoicePanel::knob:trace.tip(k-2);
        auto pull=[&](Vec d){
            if(k<2) return M::radio(voice,plus(at,d),false);
            // A rocker of ARM TRACE: sideways only, and only for a finger that is in front of it.
            armtrace::Panel one;
            GlovePose g[2]{};
            g[1].visible=true;g[1].index=.15f;
            for(float far_:{.045f,0.f}){
                g[1].basis.position={};
                g[1].basis.position=minus(plus(plus(at,d),scale(out,far_)),Ignition::fingertip(g[1],1));
                one.update(g,.011f,true);
            }
            return one.aside(1);
        };
        const Vec ways[]{out,up,scale(up,-1.f),{1,0,0},{-1,0,0}};
        for(int w=0;w<5;++w){
            if(w==k+1) continue;                // toward the control's neighbour
            const Vec way=ways[w];
            Vec before=pull(scale(way,.05f));
            CHECK(length(before)<1e-6f);
            for(float s=.05f;s>=0;s-=.0005f){
                const Vec v=pull(scale(way,s));
                CHECK(length(v)<=.00901f && (k>1 || length(minus(v,before))<.0011f));       // a step there is eased by the magnet
                // Never past the control and never away from it.
                CHECK(dot(v,way)<=1e-6f && -dot(v,way)<=s+1e-6f);
                before=v;
            }
        }
        CHECK(k>1 || length(pull(scale(out,.012f)))>.0055f);
        CHECK(k<2 || length(pull(plus(scale(out,.012f),{.008f,0,0})))>.0055f);
    }
    // The finger turning the volume is not held back sideways.
    CHECK(std::abs(M::radio(voice,plus(VoicePanel::knob,{.05f,0,0}),true).x)<1e-6f);
    for(int k=0;k<24;++k) for(bool turning:{false,true}){
        const float a=.2617994f*float(k);
        const Vec v=M::radio(voice,plus(VoicePanel::knob,plus(Vec{.010f*std::sin(a),0,0},scale(up,.010f*std::cos(a)))),turning);
        CHECK(std::abs(v.x)<1e-6f && std::abs(dot(v,up))<1e-6f);
    }

    // A hand through both panels: the same switches at the same samples with and without the glove's pull.
    for(int side=0;side<2;++side) for(int control=0;control<3;++control){
        VoicePanel a,b;
        armtrace::Panel ta,tb;
        SwitchMagnet magnet;
        float most=0,step=0;
        Vec last{};
        int flips=0;
        GlovePose g[2]{};
        g[side].visible=true;
        g[side].index=g[side].grip=.15f;
        const Vec local=Ignition::fingertip(g[side],side);
        const Vec at=control?trace.tip(control-1):voice.tip();
        const Vec press=control?scale(out,-.013f):scale(up,.016f);
        for(int i=0;i<=200;++i){
            // In from 7 cm, the press, out again: 2.2 s at 90 frames a second.
            const float in=std::clamp(i/80.f,0.f,1.f),down=std::clamp((i-90)/30.f,0.f,1.f),away=std::clamp((i-130)/60.f,0.f,1.f);
            const Vec p=plus(plus(at,scale(out,.07f*(1-in)+.07f*away+(control?.003f:0.f))),scale(press,down));
            g[side].basis.position=minus(p,local);
            GlovePose shown[2]{g[0],g[1]};
            a.update(g,.011f,true);ta.update(g,.011f,true);
            const bool was=b.enabled;const unsigned mask=tb.mask();
            tb.update(shown,.011f,true);b.update(shown,.011f,true);
            const Vec aside[2]{tb.aside(0),tb.aside(1)};
            magnet.update(shown,.011f,aside,&b);
            flips+=was!=b.enabled || mask!=tb.mask();
            CHECK(a.enabled==b.enabled && a.volume==b.volume && ta.mask()==tb.mask());
            const Vec moved=minus(shown[side].basis.position,g[side].basis.position);
            most=std::max(most,length(moved));
            step=std::max(step,length(minus(moved,last)));
            last=moved;
            CHECK(length(minus(shown[!side].basis.position,g[!side].basis.position))==0);
        }
        CHECK(flips==1 && (control?tb.mask()==1u<<(control-1):b.enabled));
        CHECK((control || most>.005f) && most<=.00901f && step<.0065f && length(last)<.0002f);
        // A lever, an unseen hand and a panel that takes no hand: the glove is where the hand is.
        for(int how=0;how<3;++how){
            g[side].basis.position=minus(plus(at,scale(out,.01f)),local);
            GlovePose still[2]{g[0],g[1]};
            SwitchMagnet fresh;
            if(how==0) still[side].actuator[3]=1;
            if(how==1) still[side].visible=false;
            const Vec none[2]{};
            for(int i=0;i<9;++i) fresh.update(still,.011f,none,how==2?nullptr:&b);
            CHECK(length(minus(still[side].basis.position,g[side].basis.position))==0);
        }
    }
    return true;
}

// WARP only. Render the real CAB03 radio without creating a window or HMD.
static bool preview(const fs::path& out){
    constexpr UINT size=960;
    constexpr auto fmt=DXGI_FORMAT_R8G8B8A8_UNORM;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
    HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));
    HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
    auto d=device.Get();
    Cockpit cockpit;
    CHECK(cockpit.open(d,size,size,fmt,L"offline/addons/cockpit.ac6mesh"));
    cockpit.layout=cockpit.parallelView=true;
    Eye eye{};
    Vec centre{-.392f,.611f,.451f};
    auto& v=cockpit.voice;
    eye.cabin={{1,0,0},v.up,scale(v.out,-1),minus(plus(centre,scale(v.out,.115f)),eyePoint)};
    eye.l=eye.d=-.085f;
    eye.r=eye.u=.085f;
    ComPtr<ID3D12CommandQueue> queue;
    D3D12_COMMAND_QUEUE_DESC q{};
    HR(d->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
    ComPtr<ID3D12Resource> target,read;
    D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width=desc.Height=size;
    desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
    desc.Format=fmt;
    desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&target)));
    ComPtr<ID3D12DescriptorHeap> rtvs;
    D3D12_DESCRIPTOR_HEAP_DESC rt{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};
    HR(d->CreateDescriptorHeap(&rt,IID_PPV_ARGS(&rtvs)));
    auto handle=rtvs->GetCPUDescriptorHandleForHeapStart();
    d->CreateRenderTargetView(target.Get(),nullptr,handle);
    heap.Type=D3D12_HEAP_TYPE_READBACK;
    desc.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width=size*size*4;desc.Height=1;
    desc.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    desc.Flags=D3D12_RESOURCE_FLAG_NONE;desc.Format=DXGI_FORMAT_UNKNOWN;
    HR(d->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&read)));
    fs::create_directories(out);
    for(int frame=0;frame<4;++frame){
        if(frame==3) cockpit.damage=2;
        else {v.enabled=frame!=0;v.volume=frame*.5f;}
        ComPtr<ID3D12CommandAllocator> alloc;
        ComPtr<ID3D12GraphicsCommandList> list;
        HR(d->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,IID_PPV_ARGS(&alloc)));
        HR(d->CreateCommandList(0,D3D12_COMMAND_LIST_TYPE_DIRECT,alloc.Get(),nullptr,IID_PPV_ARGS(&list)));
        D3D12_VIEWPORT vp{0,0,size,size,0,1};
        D3D12_RECT sc{0,0,size,size};
        list->RSSetViewports(1,&vp);list->RSSetScissorRects(1,&sc);
        float clear[4]{};
        list->ClearRenderTargetView(handle,clear,0,nullptr);
        ervr::BlitParams bp{};
        cockpit.bind(bp,eye);
        CHECK(bp.overlay);
        bp.overlay(bp.context,list.Get(),handle,frame%3);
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
        char* pixels{};
        HR(read->Map(0,nullptr,reinterpret_cast<void**>(&pixels)));
        std::ofstream ppm(out/("voice-"+std::to_string(frame)+".ppm"),std::ios::binary);
        ppm<<"P6\n"<<size<<" "<<size<<"\n255\n";
        for(unsigned j=0;j<size*size;++j) ppm.write(pixels+j*4,3);
        read->Unmap(0,nullptr);
        CHECK(ppm);
    }
    return true;
}

int main(int argc,char** argv){
    if(!interaction() || !settles()) return 1;
    {   // Neither a shutdown nor a sortie changes a switch, whichever way they stand.
        for(int n=0;n<8;++n){
            const auto cabin=std::make_unique<Cockpit>();auto& v=cabin->voice;
            const bool com=n&1,mute=n&2,fell=n&4;
            v.set(com);v.mute=mute;v.volume=.3f;
            const auto stands=[&]{return v.enabled==com && v.mute==mute && v.volume==.3f && v.lampSignal()==float(com);};
            bool ok=stands();
            if(fell) for(XrTime t=1;t<20'000'000'000;t+=500'000'000){cabin->emergency.step(t,true);ok&=stands();}
            cabin->sortie();
            if(!ok || !stands() || cabin->emergency.dark()){
                std::cerr<<"The switches after a sortie: case "<<n<<" COM="<<v.enabled<<" MUTE="<<v.mute<<" VOL="<<v.volume<<"\n";return 1;}
        }
    }
    std::cout<<"Voice panel gestures OK\n";
    if(argc==1) return 0;
    if(argc>3 || std::string(argv[1])!="--preview") return 2;
    return preview(argc==3?argv[2]:"build/voice-panel")?0:1;
}
