#pragma once
#include "monitor_seams.hpp"
#include "stereo.hpp"
#include <algorithm>
#include <cmath>

// The display as a hand meets it (BACKLOG 156): the very surface that the lines between its panels lie on, core by core, from the
// trim of the canopy up, and `under` further down, where it can be seen beyond the trim (cockpit.cpp, ps(): .045).
// There is no box and no ball round it: further down, and wherever there are no panels, there is nothing.
// Beside the pilot the trim is wider than the foot of the display, by .125 m at the shoulders (cockpit.cpp, ps()). There the display
// starts at the edge of the trim, and is on its lines again `rise` higher up: nobody is to meet glass over a rail that he can see.
namespace ac6 {
class HandScreen {
public:
    static constexpr float rise=.15f,under=.045f;
    static constexpr float widest=.026f;        // further than this from it nobody asks (HandSolid::reach)
    // Which row of MonitorSeams, -1 no display. True where it is another one than before.
    bool follow(int to){
        if(to>=int(std::size(MonitorSeams::rows))) to=0;
        if(to==row) return false;
        row=to;
        if(row<0) return true;
        const auto of=MonitorSeams::span(MonitorSeams::rows[row].core);
        first=of.first;last=of.last;
        // Boxes that are nowhere near it. What keeps its distance from a convex wall is convex itself: the corners tell for all of it.
        for(Box& b:rooms) for(float part=1;part>.2f;part-=.03f){
            const Box& all=whole[&b-rooms];
            b={all.x*part,eyeY+(all.y-eyeY)*(all.y>eyeY?part:1),eyeZ+(all.front-eyeZ)*part,eyeZ+(all.back-eyeZ)*part};
            bool clear=true;
            for(int k=0;k<4;++k) clear=clear && probe({b.x,k&1?b.y:.40f,k&2?b.front:b.back},false,false).gap>widest+.004f;
            if(clear) break;
            b={};
        }
        return true;
    }
    bool on() const {return row>=0;}
    // The nearest point of the display, if it is nearer to p than `limit`: both ways, as with the panels of the cabin.
    bool nearest(Vec p,float limit,float& distance,Vec& at) const {
        if(row<0 || !(p.y>.40f)) return false;
        const float x=std::abs(p.x);
        for(const Box& b:rooms) if(x<b.x && p.y<b.y && p.z<b.front && p.z>b.back) return false;
        Side s=probe({x,p.y,p.z},true,false);
        if(std::abs(s.gap)>1.5f*limit+.004f) return false;
        const Vec from{x,p.y,p.z};
        Vec to=drop(from,false);
        if(to.y<sill(to.z)-under) to=drop(from,true);
        to.x=std::max(0.f,to.x);
        const Vec d=minus(from,to);
        distance=std::sqrt(dot(d,d));
        if(!(distance<limit)) return false;
        at={p.x<0?-to.x:to.x,to.y,to.z};
        return true;
    }
    // Metres before the display, about; under 0 beyond it. For the tests, and for who wants to know on which side something is.
    float before(Vec p) const {return row<0?9.f:probe({std::abs(p.x),p.y,p.z},true,false).gap;}
    // The upper edge of the trim (monitorPoint, `sill`).
    static float sill(float z){return .4894f+(.7371f-z)*slope;}
private:
    static constexpr float eyeY=MonitorSeams::eyeY,eyeZ=MonitorSeams::eyeZ,slope=.2146f;
    struct Box {float x,y,front,back;};         // to both sides, up from the trim
    static constexpr Box whole[]={{.56f,1.35f,.32f,-.62f},{.46f,.98f,.66f,-.50f},{.32f,1.60f,.48f,-.70f}};
    int row=-1;
    unsigned first{},last{};
    Box rooms[std::size(whole)]{};
    struct Side {float gap; Vec out;};      // how far to the display, along `out`
    // How far the foot is out over the rail, and how that changes with y and z.
    static Vec over(Vec p){
        const float to=std::clamp((.30f-p.z)/.68f,0.f,1.f),up=1-(p.y-sill(p.z))/rise,e=std::clamp(up,0.f,1.f);
        const bool slants=up>0 && up<1,wider=to>0 && to<1;
        return {.125f*to*e,slants?-.125f*to/rise:0.f,(wider?-.125f/.68f*e:0.f)-(slants?.125f*to*slope/rise:0.f)};
    }
    // x is not under 0. edge: along the lower edge of the display, where y goes by z.
    Side probe(Vec p,bool foot,bool edge) const {
        const Vec w=foot?over(p):Vec{};
        const float x=std::max(0.f,p.x-w.x);
        const auto side=[&](float value,Vec g){                 // the display is where value is 1; g: its slope with x, y, z
            g.y-=g.x*w.y;g.z-=g.x*w.z;
            if(edge){g.z-=slope*g.y;g.y=0;}
            const float size=std::sqrt(std::max(1e-6f,dot(g,g)));
            return Side{(1-value)/size,scale(g,1/size)};
        };
        if(last){
            Side best{9,{}};
            for(unsigned k=first;k<last;++k){
                const auto& q=MonitorSeams::plates[k];
                const Side s=side(q.x*x+q.y*(p.y-eyeY)+q.z*(p.z-eyeZ),{q.x,q.y,q.z});
                if(s.gap<best.gap) best=s;
            }
            return best;
        }
        const auto& s=MonitorSeams::rows[row].shape;
        const float h=std::max(0.f,p.y-MonitorSeams::foot),u=h/s.high,q=p.z-eyeZ+MonitorSeams::rake*h,deep=1/(q>0?s.ahead:s.behind),a=x/s.side,b=q*deep;
        const float value=a*a*a*a+b*b*b*b+s.lean*u+(1-s.lean)*u*u*u*u;
        const float root=std::sqrt(std::sqrt(std::max(1e-6f,value))),part=root/(4*std::max(1e-6f,value));
        const float dx=4*a*a*a/s.side*part,dq=4*b*b*b*deep*part,dh=h>0?(s.lean+4*(1-s.lean)*u*u*u)/s.high*part:0.f;
        return side(root,{dx,h>0?dh+MonitorSeams::rake*dq:0.f,dq});
    }
    static Vec step(Vec p,const Side& s,bool edge){
        p=plus(p,scale(s.out,s.gap));
        if(edge) p.y=sill(p.z)-under;
        return p;
    }
    // The foot of the shortest way from p to the display, or to its lower edge.
    Vec drop(Vec p,bool edge) const {
        Vec at=p;
        if(edge) at.y=sill(at.z)-under;
        const Vec start=at;
        for(int k=0;k<3;++k) at=step(at,probe(at,true,edge),edge);
        for(int k=0;k<2;++k){
            const Side s=probe(at,true,edge);
            at=step(minus(start,scale(s.out,dot(minus(start,at),s.out))),{},edge);
            at=step(at,probe(at,true,edge),edge);
            at=step(at,probe(at,true,edge),edge);
        }
        return at;
    }
};
} // namespace ac6
