#pragma once
#include <array>
#include <cstdint>

namespace ac6 {
// Recorded ReShade RT0 fields, not D3D12 enum values. No inference from
// black/white alone. A wrong or incomplete supplied record rejects the draw.
struct LockBlend {
    struct State {
        unsigned ordinal{},pso{},indices{},mask{};
        int enabled=-1;
        std::array<int,3> rgb{-1,-1,-1},alpha{-1,-1,-1};
        int logic=-2,atoc=-1;
    };
    unsigned frame{},list{};
    int64_t qpc{};
    std::array<State,3> draws{};
    bool matches(unsigned core,int64_t stamp)const noexcept{
        if(!frame || frame!=core || qpc<=0 || qpc!=stamp || !list ||
           !draws[0].ordinal || draws[0].ordinal>UINT32_MAX-2)return false;
        constexpr unsigned counts[]{684,750,30};
        constexpr std::array<int,3> addRGB{6,1,0},keepA{0,1,0};
        constexpr std::array<int,3> screenRGB{5,1,0},overA{1,7,0};
        for(unsigned i=0;i<3;++i){
            auto& d=draws[i];
            if(d.ordinal!=draws[0].ordinal+i || !d.pso || d.indices!=counts[i] ||
               d.mask!=15 || d.enabled!=1 || d.logic!=-1 || d.atoc ||
               d.rgb!=(i?screenRGB:addRGB) || d.alpha!=(i?overA:keepA))return false;
            for(unsigned j=0;j<i;++j)if(draws[j].pso==d.pso)return false;
        }
        return true;
    }
};
} // namespace ac6
