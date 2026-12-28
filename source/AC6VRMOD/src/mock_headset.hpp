#pragma once
#include "xr.hpp"
#include "log.h"
#include <algorithm>
#include <array>
#include <vector>

// Offscreen equivalent of the measured Index swapchains. No OpenXR session.
// Repeat the same camera path with and without the CPU wait, then capture it.
namespace ac6 {
struct MockHeadset {
    static constexpr unsigned samples=180;
    static constexpr unsigned start=240;
    static constexpr unsigned end=start+3*samples;
    ervr::Dx12Blitter blit;
    std::wstring cabin;
    Cockpit cockpit;
    ID3D12Resource* output[3]{};
    std::vector<double> intervals;
    unsigned pairs{},panels{};
    // World markers, handed over as Display::prepareMarkers() does.
    MarkerFrame markers;
    ID3D12Resource* markerAtlas{};
    XrTime markerTime{};
    unsigned markersOffered{},markersSet{};
    ID3D12Resource* instruments{}; // the HUD for the cabin's monitor in this pair, as Display::instruments. None: a dark monitor
    bool failed{};
    LARGE_INTEGER tick{},freq{};
    bool ensure(const ervr::Dx12Frame& f){
        if(failed) return false;
        if(output[2]) return true;
        failed=true;
        if(!blit.Ensure(f.device)) return false;
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
        D3D12_RESOURCE_DESC desc{};
        desc.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.DepthOrArraySize=desc.MipLevels=desc.SampleDesc.Count=1;
        desc.Format=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        desc.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
        for(int i=0;i<3;++i){
            desc.Width=i<2?2804:f.width;
            desc.Height=i<2?2804:f.height;
            if(FAILED(f.device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&desc,
                D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&output[i])))) return false;
        }
        QueryPerformanceFrequency(&freq);
        cockpit.monitorSettings=MonitorSettings::from(GetEnvironmentVariableW);
        if(!cabin.empty() && !cockpit.open(f.device,2804,2804,desc.Format,cabin)){
            LOGE("mock cockpit initialization failed");return false;
        }
        LOGI("mock GPU eyes 2804x2804, UI %ux%u",f.width,f.height);
        failed=false;
        return true;
    }
    // Before eye 0 of the same pair. True when at least one eye will show one.
    bool prepareMarkers(const Pair& pair,ID3D12Resource* atlas,std::span<const WorldMarker> targets){
        markerTime=0;
        if(!atlas || !output[2] || !cockpit.ready() || !pair.sampledTogether(pair.time)) return false;
        markers.build(pair,targets);
        if(markers.draws(pair.time,0).empty() && markers.draws(pair.time,1).empty()) return false;
        markerTime=pair.time;
        markerAtlas=atlas;
        ++markersOffered;
        return true;
    }
    bool eye(const ervr::Dx12Frame& f,int index,const Pair& pair){
        if(!ensure(f)) return false;
        if(!index && cockpit.hasGloves()){
            HandInput hands[2]{};
            for(int i=0;i<2;++i){
                Vec grip=minus(grips[i],eyePoint);
                grip.z=-grip.z;
                hands[i].position=plus(pair.panel.position,rotate(pair.panel.orientation,plus(grip,{0,0,2})));
                hands[i].rotation=pair.panel.orientation;
                hands[i].pressure=.12f;
                hands[i].trigger=.36f;
                hands[i].tracked=hands[i].force=hands[i].oriented=true;
            }
            cockpit.track(hands,pair);
        }
        if(!index && markerTime==pair.time && markerAtlas &&
           cockpit.setMarkers(pair.time,markers,markerAtlas)) ++markersSet;
        ervr::BlitParams bp;
        bp.eyeWarp=pair.eye[index].warp.data();
        cockpit.bind(bp,pair.eye[index],instruments,index,output[index]); // the markers of this eye
        bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(f.format);
        return blit.Copy(f.queue,f.backBuffer,D3D12_RESOURCE_STATE_PRESENT,output[index],
                         D3D12_RESOURCE_STATE_RENDER_TARGET,bp);
    }
    void complete(const ervr::Dx12Frame& f,unsigned frame,bool both){
        unsigned pass=(frame-start)/samples,index=(frame-start)%samples;
        if(!index){intervals.clear();pairs=panels=0;}
        if(both){
            ++pairs;
            ervr::HudFrame hud;
            if(ervr::HudTakeFrame(hud) && hud.valid && hud.tex && hud.texOverWhite){
                ervr::BlitParams bp;
                bp.linearizeSrc=ervr::Dx12Blitter::StorageIsGammaEncoded(hud.format);
                bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
                bp.srcIsShaderResource=true;
                bp.src2=hud.texOverWhite;
                bp.alphaMode=ervr::BlitParams::Alpha::Dual;
                if(blit.Copy(f.queue,hud.tex,D3D12_RESOURCE_STATE_RENDER_TARGET,output[2],
                             D3D12_RESOURCE_STATE_RENDER_TARGET,bp)) ++panels;
            }
        }
        if(!pass || index==samples-1) blit.WaitIdle();
        LARGE_INTEGER now;QueryPerformanceCounter(&now);
        if(index>=20 && index<samples-1 && freq.QuadPart)
            intervals.push_back(1000.*double(now.QuadPart-tick.QuadPart)/freq.QuadPart);
        tick=now;
        if(index==samples-1 && !intervals.empty()){
            std::sort(intervals.begin(),intervals.end());
            auto count=intervals.size();
            LOGI("mock GPU pass=%s pairs=%u panels=%u intervals=%zu median=%.3fms p95=%.3fms",
                 pass==0?"wait":pass==1?"queue":"capture",pairs,panels,count,
                 intervals[count/2],intervals[count*95/100]);
            if(markersOffered) LOGI("mock markers offered=%u drawn=%u",markersOffered,markersSet);
            markersOffered=markersSet=0;
        }
    }
    void close(){
        blit.Release();
        cockpit=Cockpit{};
        for(auto& r:output) if(r){r->Release();r=nullptr;}
    }
};
}
