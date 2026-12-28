#pragma once
#include "ap_meter.hpp"
#include <array>
#include <cmath>
#include <utility>
#if defined(_M_X64) || defined(__SSE2__)
#include <emmintrin.h>
#endif

// CPU-only diagnostics, calibrated on the supplied default HUD reference.
// Neither result identifies a game entity, an AP count, or a world location.
namespace ac6::hud {
struct Frame {
    std::span<const std::uint8_t> rgba;
    std::size_t pitch;
    unsigned width,height;

    bool valid() const {
        if(!apRegion(width,height)) return false;
        const auto row=width*4;
        return pitch>=row && rgba.size()>=row && (rgba.size()-row)/pitch>=height-1;
    }
    // Integer reference coordinates, excluding the 107-row legend.
    std::pair<int,int> range(unsigned x,unsigned y,ap_detail::Grid grid=ap_detail::Grid::reference) const {
        const auto* p=rgba.data()+pitch*((2*y+1)*height/2160)+4*ap_detail::column(x,width,grid);
        return (std::minmax)({int(p[0]),int(p[1]),int(p[2])});
    }
    int neutral(unsigned x,unsigned y,ap_detail::Grid grid=ap_detail::Grid::reference) const {
        auto [lo,hi]=range(x,y,grid);
        return hi-lo<=48?lo:0;
    }
};

namespace detail {
inline bool playerLabel(Frame f,ap_detail::Grid grid){
    constexpr std::pair<int,int> strokes[]={
        {135,867},{131,872},{139,872},{135,875},{128,878},{142,878},
        {148,868},{148,874},{148,878},{154,867},{160,871},{154,874}};
    constexpr std::pair<int,int> gaps[]={
        {128,867},{141,867},{135,872},{135,878},{153,871},{156,871},
        {154,878},{160,878},{164,872},{148,883}};
    int ink=0,blank=0;
    for(auto [x,y]:strokes) ink+=f.neutral(x,y,grid)>=80;
    for(auto [x,y]:gaps) blank+=f.range(x,y,grid).second<=50;
    if(ink<10 || blank<9) return false;
    // Only require separated glyph-like columns in all five number cells.
    // Do not infer a numeric AP value from the shapes.
    for(int i=0;i<5;++i){
        int x0=303+36*i, count=0, gap=0, rows=0;
        for(int y=853;y<880;++y){
            int line=0;
            for(int x=x0;x<x0+32;++x) line+=f.neutral(x,y,grid)>=90;
            count+=line;
            rows+=line>=2;
            gap+=f.range(x0-2,y,grid).second>=90;
        }
        if(count<75 || count>620 || rows<20 || gap>4) return false;
    }
    return true;
}
} // namespace detail

// Require all three cues. The bar by itself can be copied from a different gauge.
inline std::optional<float> playerBar(Frame f){
    if(!f.valid()) return {};
    auto region=*apRegion(f.width,f.height);
    return ap_detail::measure(f.rgba.subspan(f.pitch*region.top+region.left*4),f.pitch,f.width,f.height,
                             [&](ap_detail::Grid grid){return detail::playerLabel(f,grid);});
}

struct Reticle {
    float u,v; // pixel-center UV, no depth or target ID
    int innerLeft,outerLeft,innerRight,outerRight; // paired samples out of 13 each
};

inline std::optional<Reticle> findReticle(Frame f){
    if(!f.valid()) return {};
    // The reference's lower arcs show both a dim track and a variable fill.
    // Test the track OR the fill on each side, bracketed by dark gaps.
    constexpr int samples=13;
    constexpr float radii[]={136.f,142.5f,147.5f,154.f,162.5f,167.5f,174.f};
    std::pair<int,int> offsets[samples][7];
    for(int i=0;i<samples;++i){
        double a=(18+3*i)*3.141592653589793/180;
        for(int j=0;j<7;++j)
            offsets[i][j]={int(std::lround(radii[j]*std::cos(a))),int(std::lround(radii[j]*std::sin(a)))};
    }
    int best=0,bx=0,by=0;
    std::array<int,4> support{};
    // Four horizontal ticks (not the red lock symbol) seed the arc fit.
    // Skip empty pixels cheaply. A screen full of candidate ticks (flash,
    // checkerboard, opaque menu) cannot safely identify one distinct reticle.
    std::array<unsigned,1916> column;
    for(unsigned x=171;x<1916-171;++x) column[x]=4*((2*(x-166)+1)*f.width/3832);
    // Below 1080p one tick may straddle two rows and become dimmer.
    // The other three ticks and all four arcs retain the normal thresholds.
    const int tick=f.height<1080?50:74;
    int candidates=0;
    for(int y=2;y<1080-145;++y){
        const auto* rowStart=f.rgba.data()+f.pitch*((2*y+1)*f.height/2160);
        for(int x=171;x<1916-171;++x){
#if defined(_M_X64) || defined(__SSE2__)
            // Reject four positions at a time if no pixel has all four
            // ticks. Other horizontal scales retain scalar sampling.
            if(f.width==1916 && x+3<1916-171){
                auto load=[&](int dx){
                    return _mm_loadu_si128(reinterpret_cast<const __m128i*>(rowStart+4*(x+dx)));
                };
                auto pixels=_mm_min_epu8(_mm_min_epu8(load(-166),load(166)),
                                         _mm_min_epu8(load(-146),load(146)));
                auto minRed=_mm_set1_epi8(static_cast<char>(tick));
                int mask=_mm_movemask_epi8(_mm_cmpeq_epi8(_mm_min_epu8(pixels,minRed),minRed));
                if(!(mask & 0x1111)){x+=3;continue;}
            }
#endif
            if(rowStart[column[x]]<tick || f.neutral(x-166,y)<tick || f.neutral(x+166,y)<tick ||
               f.neutral(x-146,y)<tick || f.neutral(x+146,y)<tick) continue;
            if(++candidates>4096) return {};
            int score=0;
            int weak=0;
            for(int dx:{-166,-146,146,166}){
                int normal=0,dim=0;
                for(int j=-3;j<=3;++j){
                    int level=f.neutral(x+dx+j,y);
                    normal+=level>=70;
                    dim+=level>=tick-4;
                }
                if(dim<5){weak=2;break;}
                weak+=normal<5 || f.neutral(x+dx,y)<74;
                score+=normal;
            }
            if(weak>1) continue;
            std::array<int,4> counts{};
            for(int side:{-1,1}){
                int k=side<0?0:2;
                for(const auto& row:offsets){
                    auto light=[&](int j){return f.neutral(x+side*row[j].first,y+row[j].second);};
                    auto background=[&](int j){return f.range(x+side*row[j].first,y+row[j].second).second;};
                    int gap=background(3);
                    if(gap>55) continue;
                    int a=(std::max)(light(1),light(2))-(std::max)(gap,background(0));
                    int b=(std::max)(light(4),light(5))-(std::max)(gap,background(6));
                    counts[k]+=a>=35;
                    counts[k+1]+=b>=35;
                    score+=(std::max)(0,a)+(std::max)(0,b);
                }
            }
            if(*std::min_element(counts.begin(),counts.end())<9) continue;
            // Two independent valid candidates are ambiguous. Do not guess.
            if(best && (std::abs(x-bx)>5 || std::abs(y-by)>5)) return {};
            if(score>best){best=score;bx=x;by=y;support=counts;}
        }
    }
    if(!best) return {};
    return Reticle{(bx+.5f)/1916.f,(by+.5f)/1080.f,support[0],support[1],support[2],support[3]};
}
} // namespace ac6::hud
