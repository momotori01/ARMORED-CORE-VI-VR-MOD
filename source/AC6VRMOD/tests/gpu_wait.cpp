// The wait for the GPU: a slow one is waited out, a removed device and the limit end it.
#include "gpu_wait.hpp"
#include <d3d12.h>
#include <dxgi1_4.h>
#include <cstdlib>
#include <iostream>
#include <thread>
#define CHECK(x) do { if (!(x)) { std::cerr << "gpu_wait line " << __LINE__ << " " << #x << "\n"; std::exit(1); } } while (false)
int main() {
    using Microsoft::WRL::ComPtr;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<IDXGIAdapter> warp;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12Fence> fence, gate;
    CHECK(SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))) && SUCCEEDED(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp))) &&
          SUCCEEDED(D3D12CreateDevice(warp.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device))));
    const D3D12_COMMAND_QUEUE_DESC d{};
    CHECK(SUCCEEDED(device->CreateCommandQueue(&d, IID_PPV_ARGS(&queue))) &&
          SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence))) &&
          SUCCEEDED(device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gate))));
    const auto event = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    // At once.
    CHECK(SUCCEEDED(queue->Signal(fence.Get(), 1)) && ac6::gpuWait(fence.Get(), 1, event).done);
    // The queue stands still for 1.6 s, longer than the old limit, and goes on.
    CHECK(SUCCEEDED(queue->Wait(gate.Get(), 1)) && SUCCEEDED(queue->Signal(fence.Get(), 2)));
    std::thread later([&] { Sleep(1600); gate->Signal(1); });
    SetEvent(event);    // left over from an earlier wait
    const auto slow = ac6::gpuWait(fence.Get(), 2, event);
    later.join();
    CHECK(slow.done && slow.ms >= 1500);
    // The limit.
    CHECK(SUCCEEDED(queue->Wait(gate.Get(), 2)) && SUCCEEDED(queue->Signal(fence.Get(), 3)));
    const auto never = ac6::gpuWait(fence.Get(), 3, event, 600);
    CHECK(!never.done && never.ms >= 600 && never.ms < 5000);
    gate->Signal(2);
    CHECK(ac6::gpuWait(fence.Get(), 3, event).done);
    // A device that is gone ends the wait at once, whatever the limit.
    ComPtr<ID3D12Device5> five;
    CHECK(SUCCEEDED(queue->Wait(gate.Get(), 9)) && SUCCEEDED(queue->Signal(fence.Get(), 4)));
    if (SUCCEEDED(device.As(&five))) {
        five->RemoveDevice();
        const auto gone = ac6::gpuWait(fence.Get(), 4, event);
        CHECK(!gone.done && gone.ms < 5000);
    }
    CloseHandle(event);
    std::cout << "gpu_wait: a stall of " << slow.ms << " ms waited out\n";
}
