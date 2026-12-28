#pragma once
#include <array>
#include <cstdint>

namespace huddelta {
// Diagnostic only. Count contiguous colour changes over the full two private RTs.
// Identical adjacent spans are merged vertically; separated bars remain distinct.
// The 64-pixel minimum is a reporting threshold, never a test for AP or damage.
struct GaugeRuns {
    struct Span {unsigned left,top,right,bottom;};
    std::array<Span,64> spans{};
    unsigned size{},length{};
    bool overflow{};
    void note(unsigned x,unsigned y,unsigned width,bool changed) {
        if(overflow)return;
        if(changed){++length;if(x+1<width)return;}
        if(length>=64){
            unsigned right=x+unsigned(changed),left=right-length;
            for(unsigned i=0;i<size;++i){
                auto& s=spans[i];
                if(s.bottom==y && s.left==left && s.right==right){
                    ++s.bottom;length=0;return;
                }
            }
            if(size==spans.size()){overflow=true;length=0;return;}
            spans[size++]={left,y,right,y+1};
        }
        length=0;
    }
};
} // namespace huddelta
