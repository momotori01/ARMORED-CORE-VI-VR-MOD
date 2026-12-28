#pragma once
// Is this resource on that device? In the game the pointers do not say so: the add-on works with the
// ID3D12Device from ReShade's get_native(), while a resource's GetDevice() returns ReShade's own
// device object ("native device match: queue=1 buffer=0" in AC6VR.log). Comparing the two refused
// every world marker there, in the headset as well, up to version 41g.
// Different pointers are the same device when a value put into one's private data can be read from
// the other. (The same check as in ac_test_display.hpp, where it is known to work in the game.)
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>

namespace ac6 {
// Present thread only. Nothing stays behind on the device.
inline bool sameDevice(ID3D12Device* device,ID3D12Device* owner) noexcept {
    if(!device || !owner) return false;
    if(device==owner) return true;
    static constexpr GUID key={0x6a0c7d52,0x3f0e,0x4c1b,{0x9d,0x27,0x51,0xe8,0x0b,0xc4,0x76,0x3a}};
    LARGE_INTEGER token{},seen{};
    if(!QueryPerformanceCounter(&token) || FAILED(device->SetPrivateData(key,sizeof token,&token))) return false;
    UINT size=sizeof seen;
    const HRESULT read=owner->GetPrivateData(key,&size,&seen);
    device->SetPrivateData(key,0,nullptr);
    return SUCCEEDED(read) && size==sizeof seen && seen.QuadPart==token.QuadPart;
}
inline bool ownedBy(ID3D12Resource* resource,ID3D12Device* device) noexcept {
    Microsoft::WRL::ComPtr<ID3D12Device> owner;
    return resource && SUCCEEDED(resource->GetDevice(IID_PPV_ARGS(&owner))) && sameDevice(device,owner.Get());
}
}
