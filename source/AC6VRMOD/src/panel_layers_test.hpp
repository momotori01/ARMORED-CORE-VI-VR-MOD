#pragma once
#if !defined(AC6VR_SIMULATED_XR) || !defined(AC6VR_PANEL_LAYERS_TEST)
#error Command panel input is only for the isolated stereo simulator
#endif
#include <d3d12.h>
#include <wrl/client.h>

namespace ac6 {
// Producer contract: immutable atlas in PSR through GPU completion. flat is the
// private remainder after verified command-only removal, never the game HUD.
// Rejected packets retain the entire original HUD in the simulator.
struct PanelReplay {
    XrTime time{};
    UINT frame{};
    UINT64 qpc{};
    UINT list{};
    ID3D12Resource* flat{};
    ID3D12Resource* atlas{};
    static constexpr UINT jointHistory=1, endpointsMatched=2, exactRemainder=4, noOtherWrites=8;
    static constexpr UINT required=jointHistory|endpointsMatched|exactRemainder|noOtherWrites;
    UINT proof{};
};

class PanelLayersTest {
    using Texture=Microsoft::WRL::ComPtr<ID3D12Resource>;
    Texture flat, pending, inFlight[3];
    XrTime time{};
    bool locked{};
    static bool shape(ID3D12Device* d,ID3D12Resource* r,UINT w,UINT h){
        if(!r) return false;
        Microsoft::WRL::ComPtr<ID3D12Device> owner;
        if(FAILED(r->GetDevice(IID_PPV_ARGS(&owner))) || owner.Get()!=d) return false;
        auto v=r->GetDesc();
        return v.Width==w && v.Height==h && v.Dimension==D3D12_RESOURCE_DIMENSION_TEXTURE2D &&
               v.Format==DXGI_FORMAT_R8G8B8A8_UNORM && v.DepthOrArraySize==1 && v.MipLevels==1 &&
               v.SampleDesc.Count==1 && !(v.Flags&D3D12_RESOURCE_FLAG_DENY_SHADER_RESOURCE);
    }
public:
    void begin(XrTime t){ time=t; locked=false; flat.Reset(); pending.Reset(); }
    bool submit(ID3D12Device* d,const PanelReplay& a){
        if(locked || pending || !d || time<=0 || time!=a.time || a.proof!=PanelReplay::required ||
           a.frame!=5950 || a.qpc!=308430143661ULL || a.list!=12 ||
           !shape(d,a.flat,1920,1080) || !shape(d,a.atlas,640,256)) return false;
        flat=a.flat; pending=a.atlas; return true;
    }
    bool bind(ID3D12Resource* source,XrTime t){
        locked=true;
        if(!pending || source!=flat.Get() || time!=t){ pending.Reset(); flat.Reset(); return false; }
        return true;
    }
    ID3D12Resource* retain(unsigned slot){
        // As with joints, the blitter waits for this slot before its next use.
        inFlight[slot]=pending;
        return inFlight[slot].Get();
    }
};
} // namespace ac6
