#pragma once
#include <d3d12.h>

// Only the overlay boundary used by this standalone test. No compositor.
namespace ervr {
struct BlitParams {
    struct Staged { ID3D12Resource* picture{}; bool encoded{}; };
    Staged* staged{};
    void* context{};
    void (*overlay)(void*,ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE,int){};
};
}
