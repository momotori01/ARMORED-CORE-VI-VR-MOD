#pragma once
// Waiting for the GPU before the headset gets its pictures back.
//
// Until 41s one wait of 1 s decided: too long, and Display gave up for good ("XR GPU fence failed ...;
// suspending output"). On 2026-12-23 a PC short of memory held the GPU up for 3.3 s in the garage. The game went
// on, the headset stayed without a picture until the restart. A device that is really gone says so itself, so
// anything else is waited out, up to a limit that no live GPU reaches.
#include <windows.h>
#include <d3d12.h>
#include <wrl/client.h>
#include <cstdint>

namespace ac6 {
struct GpuWait {
    bool done{};
    unsigned ms{};      // waited, in whole steps of the check
};
// `event`: auto-reset, used by nobody else at the time. A signal left over from an earlier wait only costs a turn.
[[nodiscard]] inline GpuWait gpuWait(ID3D12Fence* fence, UINT64 value, HANDLE event, unsigned limitMs = 20000) noexcept {
    const auto begun = GetTickCount64();
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    GpuWait r;
    for (;;) {
        const auto reached = fence->GetCompletedValue();
        r.ms = unsigned(GetTickCount64() - begun);
        if (reached == UINT64_MAX) return r;            // the device was removed: every fence jumps to this
        if (reached >= value) { r.done = true; return r; }
        if (r.ms >= limitMs) return r;
        if (!device && FAILED(fence->GetDevice(IID_PPV_ARGS(&device)))) return r;
        if (FAILED(device->GetDeviceRemovedReason()) || FAILED(fence->SetEventOnCompletion(value, event))) return r;
        WaitForSingleObject(event, limitMs - r.ms < 250 ? limitMs - r.ms : 250);
    }
}
}  // namespace ac6
