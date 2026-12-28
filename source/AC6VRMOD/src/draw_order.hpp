#pragma once
// The triangles of the cabin and of the pilot from the near to the far, once when they are loaded.
//
// In the order of the file the GPU worked out the colour of what lies behind first and painted over it: two to three times
// the pixels that one sees, 2.9 times to the front. The eyes never leave the seat by much, so one order serves every
// picture. It decides nothing about what is seen, for that is the depth's part.
//
//   AC6VR_CABIN_ORDER=0   as in the file (AC6VR_CABIN_QUICK=0 does that too)
#include "stereo.hpp"
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <vector>

namespace ac6::draworder {
inline constexpr Vec eye{0,1.05f,-.28f}; // where the head rests, in the space of the cabin
inline bool wanted(){
    wchar_t v[4]{};
    const auto off=[&](const wchar_t* name){return GetEnvironmentVariableW(name,v,4)==1 && v[0]==L'0';};
    return !off(L"AC6VR_CABIN_ORDER") && !off(L"AC6VR_CABIN_QUICK");
}
// corners: `each` floats a corner, three corners a triangle. place(corner) is where it lies in the cabin. A triangle counts
// by its farthest corner: a long one goes behind what stands on it. Equal ones keep the order of the file.
template<class Place>
void nearFirst(float* corners,size_t count,size_t each,const Place& place){
    const size_t n=count/3,size=3*each;
    std::vector<float> reach(n);
    for(size_t i=0;i<n;++i) for(size_t k=0;k<3;++k){
        const Vec d=minus(place(corners+i*size+k*each),eye);
        const float r=dot(d,d);
        reach[i]=(std::max)(reach[i],std::isfinite(r)?r:1e9f);
    }
    std::vector<unsigned> order(n);
    std::iota(order.begin(),order.end(),0u);
    std::stable_sort(order.begin(),order.end(),[&](unsigned a,unsigned b){return reach[a]<reach[b];});
    const std::vector<float> was(corners,corners+n*size);
    for(size_t i=0;i<n;++i) std::copy_n(was.begin()+ptrdiff_t(order[i]*size),size,corners+i*size);
}
}
