#pragma once
// A cutscene seen from the seat (scene::Step::riding; docs/cutscene_seat.md). The AC is on its own then: the
// controls of the cabin rest, the instruments keep their last picture, and in a cabin that was not started yet the
// monitor alone shows the outside.
#include "log.h"
#include <d3d12.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace ac6 {
struct CabinRide {
    static constexpr float fade=.3f;  // s, on and off
    bool on{};        // Display::follow
    bool dark{};      // the opening of a sortie (scene::opening): a cabin before its start does not show the outside
    float outside{};  // 0..1: the picture on the monitor of a cold cabin
    // The game's own writing stands before the pilot: not "COMBAT MODE ACTIVE" over a cabin that has not been started.
    bool writes(bool starting) const noexcept {return on && !(dark && starting);}
    // Once per pair. `cold`: before the starter. The start itself has its own picture (boot_picture.hpp).
    void step(float dt,bool cold) noexcept {
        if(!(dt>0)) return;
        const float to=on && cold && !dark?1.f:0.f,by=dt/fade;
        outside=to>outside?std::min(to,outside+by):std::max(to,outside-by);
    }
    // For the shader: without a corner at either end.
    float shown() const noexcept {return outside*outside*(3-2*outside);}
};
// A page of the game (its pause) lies over the HUD that the instruments cut their gauges out of: they show the kept picture as
// long as it is up, and until the HUD is back.
class PageHold {
    std::int64_t since{},gone{};
public:
    static constexpr std::int64_t after=300'000'000;    // ns of the display time
    // Any number of times per pair. Gives when the page came up, or 0: the instruments follow the game.
    std::int64_t step(bool up,std::int64_t now) noexcept {
        if(up){
            if(!since) since=now;
            gone=0;
        }else if(since){
            if(!gone) gone=now;
            if(now<gone || now-gone>=after) since=gone=0;
        }
        return since;
    }
};
// The game takes its HUD away for a cutscene, some of it before the first cut. The instruments then show the picture
// of a second or two before: two copies in turn, a second apart, and the older one is it.
class KeptHud {
    Microsoft::WRL::ComPtr<ID3D12Resource> copy[2];
    std::int64_t taken[2]{};  // 0: nothing in it
    bool refused{},fresh[2]{};
public:
    static constexpr std::int64_t every=1'000'000'000;  // ns of the display time
    // Which copy is next, or none: pure, for the tests.
    static int due(const std::int64_t (&at)[2],std::int64_t now) noexcept {
        const int next=at[0]<=at[1]?0:1,last=1-next;
        return now>0 && (!at[last] || now-at[last]>=every || now<at[last])?next:-1;
    }
    static int older(const std::int64_t (&at)[2]) noexcept {
        if(!at[0] || !at[1]) return at[0]?0:at[1]?1:-1;
        return at[0]<at[1]?0:1;
    }
    // A page of the game came up at `since`: the newer copy, when it is surely from before that. The game takes nothing away before.
    static constexpr std::int64_t clear=150'000'000;
    static int before(const std::int64_t (&at)[2],std::int64_t since) noexcept {
        const int last=at[0]<at[1]?1:0;
        return at[last] && at[last]+clear<=since?last:older(at);
    }
    void forget() noexcept {taken[0]=taken[1]=0;}
    ID3D12Resource* picture(std::int64_t page=0) const noexcept {
        const int k=page?before(taken,page):older(taken);
        return k<0?nullptr:copy[k].Get();
    }
    // `hud` is a render target before and after. The copies are read as textures only.
    void take(ID3D12Device* device,ID3D12GraphicsCommandList* l,ID3D12Resource* hud,std::int64_t now){
        const int k=due(taken,now);
        if(k<0 || refused || !hud) return;
        const auto desc=hud->GetDesc();
        if(!copy[k]){
            D3D12_RESOURCE_DESC d=desc;
            d.Alignment=0;d.Layout=D3D12_TEXTURE_LAYOUT_UNKNOWN;d.Flags=D3D12_RESOURCE_FLAG_NONE;
            D3D12_HEAP_PROPERTIES local{D3D12_HEAP_TYPE_DEFAULT};
            if(FAILED(device->CreateCommittedResource(&local,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&copy[k])))){
                refused=true;forget();
                LOGW("Instruments in a cutscene: no copy of the HUD");
                return;
            }
            fresh[k]=true;
        }
        const auto have=copy[k]->GetDesc();
        // Another size: the instruments follow the game's HUD as it is. A copy may still be in use, so it stays.
        if(have.Width!=desc.Width || have.Height!=desc.Height || have.Format!=desc.Format){refused=true;forget();return;}
        D3D12_RESOURCE_BARRIER b[2]{};
        b[0].Transition={hud,0,D3D12_RESOURCE_STATE_RENDER_TARGET,D3D12_RESOURCE_STATE_COPY_SOURCE};
        b[1].Transition={copy[k].Get(),0,D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE,D3D12_RESOURCE_STATE_COPY_DEST};
        l->ResourceBarrier(fresh[k]?1:2,b);
        fresh[k]=false;
        l->CopyResource(copy[k].Get(),hud);
        for(auto& one:b) std::swap(one.Transition.StateBefore,one.Transition.StateAfter);
        l->ResourceBarrier(2,b);
        taken[k]=now;
    }
};
} // namespace ac6
