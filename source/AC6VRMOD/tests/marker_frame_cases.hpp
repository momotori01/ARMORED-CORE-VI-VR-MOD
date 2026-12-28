#pragma once
#include "../src/marker_frame.hpp"

inline bool markerFrameCases(){
    using namespace ac6;
    Pair pair{42};
    for(unsigned i=0;i<2;++i){
        Eye& eye=pair.eye[i];
        eye.optical.position.x=i?.032f:-.032f;
        eye.l=eye.d=-1;
        eye.r=eye.u=1;
    }
    const MarkerImage image{42,{.2f,.3f,.6f,.7f},{true,true}};
    WorldMarker hp{MarkerKind::health,7,{0,.2f,1},image};
    WorldMarker goal{MarkerKind::goal,7,{.977f,0,1},image};
    VehicleSight sight{Camera{},10,{.1f,.2f},image};
    auto nearValue=[](float a,float b){return std::abs(a-b)<.00002f;};
    MarkerFrame frame;
    auto empty=[&]{return frame.draws(42,0).empty() && frame.draws(42,1).empty();};
    auto targets=std::array{hp,goal,hp,hp};
    targets[2].image.visible[0]=false;
    targets[3].image.time=41;
    targets[3].point.x=8;
    frame.build(pair,targets,sight);
    auto left=frame.draws(42,0),right=frame.draws(42,1);
    if(left.size()!=2 || right.size()!=3 || left[0].kind!=MarkerKind::goal ||
       right[0].kind!=MarkerKind::health || right[0].id!=7 ||
       !frame.draws(41,1).empty() || !frame.draws(42,2).empty()) return false;
    // A quarter of the cropped icon remains in the left eye. Preserve
    // its offscreen anchor and sample only the corresponding texture UV.
    if(!nearValue(left[0].quad.anchor.x,1.0045f) ||
       !nearValue(left[0].quad.sourceUV.right,.3f) ||
       !nearValue(right[1].quad.sourceUV.right,.6f) ||
       left[1].kind!=MarkerKind::sight || !nearValue(left[1].quad.anchor.x,.5516f) ||
       !nearValue(right[2].quad.anchor.x,.5484f)) return false;
    targets[2].point.x=.1f; // ambiguous HP position
    targets[1].image.visible={}; // no visibility result
    sight.image.time=41;
    frame.build(pair,targets,sight);
    if(!empty()) return false;
    targets[2]=hp;
    targets[2].image.crop.top=.4f; // ambiguous crop
    targets[1].image=image;
    targets[1].image.crop.bottom=1.1f;
    frame.build(pair,targets);
    if(!empty()) return false;
    std::array<WorldMarker,MarkerFrame::maxTargets+1> many{};
    for(size_t i=0;i<many.size();++i){
        many[i]=hp;
        many[i].id=i+1;
    }
    sight.image=image;
    frame.build(pair,std::span(many).first(MarkerFrame::maxTargets),sight);
    if(frame.draws(42,0).size()!=many.size() || frame.draws(42,1).size()!=many.size()) return false;
    frame.build(pair,many,sight);
    if(frame.draws(42,0).size()!=1 || frame.draws(42,0).front().kind!=MarkerKind::sight) return false;
    pair.time=43;
    frame.build(pair,targets,sight);
    return empty() && frame.draws(43,0).empty() && frame.draws(43,1).empty();
}
