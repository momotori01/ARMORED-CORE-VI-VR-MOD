#pragma once
#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace ac6 {
// Offline diagnostic for the default HUD. UI.jpg has a 107 px legend above
// a 1916 x 1080 image. Coordinates below exclude it. Right/bottom exclusive.
struct ApRegion {
    unsigned left,top,right,bottom;
    unsigned width() const {return right-left;}
    unsigned height() const {return bottom-top;}
};
inline std::optional<ApRegion> apRegion(unsigned w,unsigned h){
    if(h<720 || h>4320 || w>8192 || 9*w*1000<16*h*995 || 9*w*1000>16*h*1005) return {};
    return ApRegion{118*w/1916,888*h/1080,(486*w+1915)/1916,(904*h+1079)/1080};
}

namespace ap_detail {
// AC TEST and UI.jpg have the same left-anchored AP coordinates at 1080p.
// Resizing the 1916-wide reference instead moves the right tick to x477.
enum class Grid : unsigned { native=1920, reference=1916 };
constexpr unsigned column(unsigned x,unsigned w,Grid grid){
    return (2*x+1)*w/(2*unsigned(grid));
}
inline std::optional<float> readBar(std::span<const std::uint8_t> crop,
        std::size_t pitch,unsigned w,unsigned h,ApRegion r,Grid grid){
    auto sample=[&](unsigned x,unsigned y){
        unsigned col=column(x,w,grid)-r.left,row=(2*y+1)*h/(2*1080)-r.top;
        const auto* p=crop.data()+pitch*row+4*col;
        return (std::minmax)({int(p[0]),int(p[1]),int(p[2])});
    };
    // Thin end markers extend vertically beyond the fill. Require both,
    // with dark gaps separating them from the bar and the surrounding HUD.
    for(int x:{126,476}){
        for(int y:{892,895,899}){
            auto [lo,hi]=sample(x,y);
            int side=(std::max)(sample(x-2,y).second,sample(x+2,y).second);
            if(lo<85 || hi-lo>48 || lo-side<20) return {};
        }
    }
    // Ignore two antialiased pixels at each end. Require a single connected
    // neutral fill followed by darkness. Reject tinted trails and flashes.
    int boundary=0,edge=0;
    for(int x=132;x<470;++x){
        int background=(std::max)(sample(x,889).second,sample(x,902).second);
        bool lit=true,dark=true;
        for(int y=894;y<=897;++y){
            auto [lo,hi]=sample(x,y);
            if(hi-lo>48 || background>80) return {};
            lit&=lo>=96 && lo-background>=40;
            dark&=hi<=68 && hi-background<=24;
        }
        if(lit){
            if(boundary || edge) return {};
        }else if(dark){
            if(!boundary) boundary=x;
        }else if(boundary || ++edge>3) return {};
    }
    if(!boundary) return edge?std::nullopt:std::optional<float>{1.f};
    if(boundary-edge<138) return {};
    return (boundary-.5f*edge-130.f)/342.f;
}
template<class Guard>
inline std::optional<float> measure(std::span<const std::uint8_t> crop,
        std::size_t pitch,unsigned w,unsigned h,Guard guard){
    const auto r=apRegion(w,h);
    if(!r) return {};
    const auto bytes=r->width()*4;
    if(pitch<bytes || crop.size()<bytes || (crop.size()-bytes)/pitch<r->height()-1) return {};
    // Match one complete layout. Never combine a label from one grid with
    // end markers or fill from the other. The existing ROI contains both.
    for(Grid grid:{Grid::native,Grid::reference}){
        if(grid==Grid::native && 9*w!=16*h) continue;
        if(guard(grid)){
            if(auto ap=readBar(crop,pitch,w,h,*r,grid)) return ap;
        }
    }
    return {};
}
} // namespace ap_detail

// Supply only apRegion() of the black-background RGBA8 HUD, plus the FULL
// texture dimensions. Row pitch is in bytes. Alpha is unused by this route.
// Real captures cover full AP only. A blank bar gives no evidence of death.
inline std::optional<float> estimateAp(std::span<const std::uint8_t> crop,
                                       std::size_t pitch,unsigned w,unsigned h){
    return ap_detail::measure(crop,pitch,w,h,[](ap_detail::Grid){return true;});
}
} // namespace ac6
