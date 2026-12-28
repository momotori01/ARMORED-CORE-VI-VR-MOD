#pragma once
#include <reshade.hpp>
#include <atomic>

namespace ac6 {
struct GarageDisplay {
    std::atomic<bool> cancelled{};
    static bool requireWindow(reshade::api::device_api type,reshade::api::swapchain_desc& desc){
        if(type!=reshade::api::device_api::d3d12 || !desc.fullscreen_state) return false;
        desc.fullscreen_state=false;
        return true;
    }
    // Reject every request but signal cancellation only once. Never block an
    // exit from exclusive mode, including during DXGI teardown.
    template<class Notify> bool reject(bool exclusive,Notify notify){
        if(!exclusive) return false;
        if(!cancelled.exchange(true)) notify();
        return true;
    }
};
}
