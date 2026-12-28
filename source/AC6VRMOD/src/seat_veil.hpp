#pragma once
// PITCH LOCK (view_level.hpp, BACKLOG 177): the cabin leans about the resting eyes and the pilot sits upright. How far the head may go is asked for a cabin that
// does not lean (headroom::keep), so the headrest can come to the eyes and through them. It does not go out at a stroke there: the nearer it is the thinner it
// gets, from `full` on, and at `gone` it is not there at all.
//
// It gets thin as one: the back of the seat with its headrest, its frame and its wings, everywhere the same. If only what is near went, there would be a round
// hole with an edge, and in it the inside of the headrest. What is that back is told by its form: the seat is made of pieces that do not touch, and those of the
// back stand up past `above`. The squab with its straps and buckles ends 10 cm below that; it stays, and the eyes would have to go down 50 cm to it.
//
// Of all else that is fixed in the cabin nothing comes that near. From the resting eyes it is 35 cm to the headrest, for a pilot of any size and with the seat
// anywhere in its travel (the eyes go along), and 57 cm and more to everything else. The lean changes none of that, only a head that is away from its rest does.
//
// The pass of the panels leaves the back out, and what is behind it is drawn as ever. After the hands the back comes alone: its depth, so that no more than the
// first of its layers shows, and then its colours over the rest. Without a lean `share` is 0: nothing is left out, nothing is drawn twice, not a bit is other
// than before.
//
// The distance is from the middle of both eyes, for both. So it is as thin for the one as for the other.
#include "purge_mount.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numeric>
#include <span>
#include <vector>

namespace ac6 {
class SeatVeil {
public:
    static constexpr float gone=.08f,full=.15f;     // metres from the middle of the eyes to the nearest place of the back
    static constexpr float lean=.0524f;             // 3 degrees: from upright up to there it comes in, so that it is not there all at once
    static constexpr float seat=2;                  // the part of the mesh
    static constexpr float mark=2.5f;               // and of the back from `take` on. The vertex shader makes 2 of it again (cockpit.cpp)
    static constexpr float above=.50f;
private:
    struct Face {Vec a,b,c,middle; float round;};   // round: from `middle` to the furthest corner
    std::vector<Face> faces;
    Vec eyes{};
    float amount{};
    static float length(Vec v) noexcept {return std::sqrt(dot(v,v));}
public:
    // The triangles of the back. They are drawn from a buffer of their own, and are marked in `mesh`.
    std::vector<PurgeMount::Vertex> take(std::span<PurgeMount::Vertex> mesh){
        faces.clear();
        // Pieces: triangles that have a corner in common.
        std::vector<size_t> own,up;
        std::map<std::array<int,3>,size_t> corners;
        for(size_t i=0;i+2<mesh.size();i+=3) if(mesh[i].part==seat) own.push_back(i);
        up.resize(own.size());
        std::iota(up.begin(),up.end(),size_t{});
        const auto top=[&](size_t k){while(up[k]!=k) k=up[k]=up[up[k]];return k;};
        for(size_t k=0;k<own.size();++k) for(int j=0;j<3;++j){
            const Vec& p=mesh[own[k]+j].pos;
            const auto [at,fresh]=corners.try_emplace({int(std::lround(p.x*2000)),int(std::lround(p.y*2000)),int(std::lround(p.z*2000))},k);
            if(!fresh) up[top(k)]=top(at->second);
        }
        std::vector<char> high(own.size());
        for(size_t k=0;k<own.size();++k) for(int j=0;j<3;++j) if(mesh[own[k]+j].pos.y>above) high[top(k)]=1;
        std::vector<PurgeMount::Vertex> back;
        for(size_t k=0;k<own.size();++k) if(high[top(k)]){
            Face f{mesh[own[k]].pos,mesh[own[k]+1].pos,mesh[own[k]+2].pos,{},0};
            f.middle=scale(plus(f.a,plus(f.b,f.c)),1/3.f);
            f.round=std::max({length(minus(f.a,f.middle)),length(minus(f.b,f.middle)),length(minus(f.c,f.middle))});
            faces.push_back(f);
            for(int j=0;j<3;++j){mesh[own[k]+j].part=mark;back.push_back(mesh[own[k]+j]);}
        }
        return back;
    }
    // Once for a pair of pictures. `tilt`: Pair::tilt. `middle`: between the eyes, in the cabin as it is drawn.
    void follow(Rot tilt,Vec middle) noexcept {
        const float s=std::sqrt(tilt.x*tilt.x+tilt.y*tilt.y+tilt.z*tilt.z);
        amount=0;
        if(!(s>0) || !finite(middle)) return;
        eyes=middle;
        const float t=std::clamp(2*std::atan2(s,std::abs(tilt.w))/lean,0.f,1.f);
        amount=t*t*(3-2*t);
    }
    // How much of the back goes, which stands `way` from its stock place. 1: all of it.
    float share(Vec way) const noexcept {return amount>0?amount*(1-whole(nearest(minus(eyes,way),full))):0;}
    // From `p` to the back, or `most` if it is further.
    float nearest(Vec p,float most) const noexcept {
        for(const Face& f:faces){
            const Vec d=minus(p,f.middle);
            const float r=f.round+most;
            if(dot(d,d)<r*r) most=std::min(most,length(minus(p,on(f,p))));
        }
        return most;
    }
    static float whole(float distance) noexcept {
        const float t=std::clamp((distance-gone)/(full-gone),0.f,1.f);
        return t*t*(3-2*t);
    }
private:
    // The place of a triangle that is nearest to `p`: a corner, on a side, or in its face.
    static Vec on(const Face& f,Vec p) noexcept {
        const Vec ab=minus(f.b,f.a),ac=minus(f.c,f.a),ap=minus(p,f.a),bp=minus(p,f.b),cp=minus(p,f.c);
        const float d1=dot(ab,ap),d2=dot(ac,ap),d3=dot(ab,bp),d4=dot(ac,bp),d5=dot(ab,cp),d6=dot(ac,cp);
        if(d1<=0 && d2<=0) return f.a;
        if(d3>=0 && d4<=d3) return f.b;
        if(d6>=0 && d5<=d6) return f.c;
        const float vc=d1*d4-d3*d2,vb=d5*d2-d1*d6,va=d3*d6-d5*d4;
        if(vc<=0 && d1>=0 && d3<=0) return plus(f.a,scale(ab,d1-d3>0?d1/(d1-d3):0));
        if(vb<=0 && d2>=0 && d6<=0) return plus(f.a,scale(ac,d2-d6>0?d2/(d2-d6):0));
        if(va<=0 && d4>=d3 && d5>=d6){const float all=(d4-d3)+(d5-d6);return plus(f.b,scale(minus(f.c,f.b),all>0?(d4-d3)/all:0));}
        const float all=va+vb+vc;
        return all>0?plus(f.a,plus(scale(ab,vb/all),scale(ac,vc/all))):f.a;
    }
};
}
