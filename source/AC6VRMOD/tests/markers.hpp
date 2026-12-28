#pragma once
#include "../src/markers.hpp"

inline bool markerTests(){
    using namespace ac6;
    auto equal=[](float a,float b){return std::abs(a-b)<.00002f;};
    auto hidden=[](const MarkerPair& m){return !m[0] && !m[1];};
    Pair p{};
    auto& left=p.eye[0];
    auto& right=p.eye[1];
    left.optical.position.x=-.032f;
    right.optical.position.x=.032f;
    left.l=-1.2f; left.r=.8f; left.u=1.2f; left.d=-.8f;
    right.l=-.7f; right.r=1; right.u=.7f; right.d=-1.2f;

    // Actual optical axes and FOVs, independent of the parallel render camera.
    auto bars=projectMarker(p,{0,.5f,2},enemyHp);
    if(!bars[0] || !bars[1] || !equal(bars[0]->anchor.x,.608f) || !equal(bars[0]->anchor.y,.475f) ||
       !equal(bars[1]->anchor.x,.684f/1.7f) || !equal(bars[1]->anchor.y,.45f/1.9f)) return false;
    for(auto& bar:bars){
        auto r=bar->destinationUV;
        if(!equal((r.left+r.right)*.5f,bar->anchor.x) || !equal(r.bottom,bar->anchor.y)) return false;
    }
    auto large=projectMarker(p,{0,0,5},{2,.4f});
    for(int i=0;i<2;++i){
        if(!large[i]) return false;
        auto r=large[i]->destinationUV;
        auto& e=p.eye[i];
        if(!equal((r.right-r.left)*(e.r-e.l),.14f) || !equal((r.bottom-r.top)*(e.u-e.d),.028f)) return false;
    }

    // The left anchor is just outside the right edge. Its visible quarter still
    // belongs there, while the other eye sees the full icon.
    auto edge=projectMarker(p,{.778f,0,1},{.04f,.04f});
    if(!edge[0] || !edge[1] || !equal(edge[0]->anchor.x,1.005f) ||
       !equal(edge[0]->destinationUV.left,.995f) || edge[0]->destinationUV.right!=1 ||
       !equal(edge[0]->sourceUV.right,.25f) || edge[1]->sourceUV.right!=1) return false;
    auto corner=projectMarker(p,{-1.242f,1.21f,1},{.04f,.04f});
    if(!corner[0] || corner[1] || !equal(corner[0]->sourceUV.left,.75f) ||
       !equal(corner[0]->sourceUV.top,.75f)) return false;
    if(!hidden(projectMarker(p,{0,0,-1},destination)) || !hidden(projectMarker(p,{0,0,0},destination)) ||
       !hidden(projectMarker(p,{8,0,1},destination)) || !hidden(projectMarker(p,{NAN,0,1},destination)) ||
       !hidden(projectMarker(p,{0,0,1},{INFINITY,.01f})) ||
       !hidden(projectMarker(p,{0,0,1},{.01f,.01f,{1.1f,0}}))) return false;

    // Vehicle faces +X. A head turn moves the sight in both images without steering it.
    Camera base{{0,0,-1},{0,1,0},{1,0,0},{3,4,5}};
    auto point=fcsPoint(base,10);
    auto offset=fcsPoint(base,10,{.1f,-.2f});
    if(!point || point->x!=13 || point->y!=4 || point->z!=5 ||
       !offset || !equal(offset->y,2) || !equal(offset->z,4) ||
       fcsPoint(base,0) || fcsPoint(base,10,{0,NAN})) return false;
    Seat seat;
    XrView views[2]{};
    for(int i=0;i<2;++i){
        views[i].pose={{0,0,0,1},{i?.032f:-.032f,0,0}};
        views[i].fov={-.8f,.8f,.8f,-.8f};
    }
    auto front=seat.locate(1,base,views,1);
    for(auto& v:views){
        v.pose.orientation={0,std::sin(.15f),0,std::cos(.15f)};
        v.pose.position=rotate(v.pose.orientation,v.pose.position);
    }
    auto turned=seat.locate(2,base,views,1);
    if(!front || !turned) return false;
    auto first=projectMarker(*front,*point,reticle),second=projectMarker(*turned,*point,reticle);
    for(int i=0;i<2;++i)
        if(!first[i] || !second[i] || second[i]->anchor.x-first[i]->anchor.x<.1f) return false;
    return true;
}
