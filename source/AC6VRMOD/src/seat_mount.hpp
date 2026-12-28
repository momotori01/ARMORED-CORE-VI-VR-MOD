#pragma once
#include "cabin_eject.hpp"
#include "purge_mount.hpp"
#include "seat_home.hpp"
#include <span>

namespace ac6 {
// Split the stock CAB03 seat group in place. The seat slides, the lever and
// the floor mounts stay with the cabin, the ejection ring can be pulled out of
// the seat. Zero-based triangle spans of the locally converted model; the ring is
// told from its four bolts by its bounds.
struct SeatMount {
    static constexpr int seat=2,fixed=4,lever=19,ring=20,pedal=84;
    struct Span {unsigned first,end;};
    static constexpr Span levers[]={{40842,40924},{41200,41328}};
    static constexpr Span mounts[]={{40924,41076}};
    static constexpr Span rings{39730,40354},stand{39672,40354}; // with the base plate
    static constexpr unsigned ringTriangles=560;
    // Both pedals with their brackets, without the rails and the plates of the floor that they stand on. They slide on the
    // rails (Pilot::seated). By the number of a triangle, so before anything that sorts them.
    static constexpr Span pedals[]={{8673,8951},{8975,9003},{9027,9055},{17743,18021},{18045,18073},{18097,18125}};
    template<class Vertex> static bool mapPedals(std::vector<Vertex>& mesh){
        for(int pass=0;pass<2;++pass) for(auto s:pedals) for(unsigned j=s.first*3;j<s.end*3;++j){
            if(j>=mesh.size()) return false;
            auto& v=mesh[j];
            if(pass) v.part=float(pedal);
            else if(v.part!=0 || !(std::abs(v.pos.x)>.110f && std::abs(v.pos.x)<.270f && v.pos.y>.029f && v.pos.y<.271f &&
                                   v.pos.z>.708f && v.pos.z<.908f)) return false;
        }
        return true;
    }
    static bool map(std::vector<PurgeMount::Vertex>& mesh){
        if(mesh.size()!=PurgeMount::stockVertices) return false;
        auto within=[&](Span s,Vec lo,Vec hi){
            for(unsigned j=s.first*3;j<s.end*3;++j){
                const auto& v=mesh[j];
                if(v.part!=seat || !(v.pos.x>=lo.x && v.pos.x<=hi.x && v.pos.y>=lo.y && v.pos.y<=hi.y &&
                                     v.pos.z>=lo.z && v.pos.z<=hi.z)) return false;
            }
            return true;
        };
        if(!within(levers[0],{.274f,.173f,-.109f},{.287f,.368f,.189f}) ||
           !within(levers[1],{.268f,.298f,-.073f},{.293f,.397f,.197f}) ||
           !within(mounts[0],{-.296f,.057f,-.233f},{.296f,.222f,.338f}) ||
           !within(stand,{-.0511f,.170f,.122f},{.0511f,.3302f,.2212f})) return false;
        std::vector<unsigned> loop;
        for(unsigned t=rings.first;t<rings.end;++t){
            bool in=true;
            for(unsigned j=t*3;j<t*3+3;++j){
                const auto& v=mesh[j];
                in&=v.part==seat && std::abs(v.pos.x)<=.051f && v.pos.y>=.2245f && v.pos.y<=.3302f &&
                    v.pos.z>=.1885f && v.pos.z<=.2063f;
            }
            if(in) loop.push_back(t);
        }
        if(loop.size()!=ringTriangles) return false;
        auto paint=[&](unsigned first,unsigned end,int part){
            for(unsigned j=first*3;j<end*3;++j) mesh[j].part=float(part);
        };
        for(auto s:levers){
            paint(s.first,s.end,lever);
            // Only the foot of the rear post is below .25 m: it stays bolted.
            for(unsigned j=s.first*3;j<s.end*3;++j) if(mesh[j].pos.y>.25f) mesh[j].pos.y+=SeatHome::raised;
        }
        for(auto s:mounts) paint(s.first,s.end,fixed);
        for(auto t:loop) paint(t,t+1,ring);
        return true;
    }
    // cockpit.ac6near was worked out while the ring stood 25 mm further ahead with its base plate and the bolts, and knows the cabin by
    // the places of all corners (NearField::shapeOf). The ring is not in it: moving it back takes nothing from the shade.
    static void asShaded(std::vector<PurgeMount::Vertex>& mesh){
        for(unsigned j=stand.first*3;j<stand.end*3 && j<mesh.size();++j) mesh[j].pos.z+=.025f;
    }
};

// SEAT POSITION SETTING over the stock MANUAL OVERRIDE HANDLE legend. Drawn in
// the atlas space of the lever: 1 u = 3.148 m, 1 v = 3.050 m on the bar, the
// letters stand on the smaller v. Glyph IDs of purgeLabelShader.
inline constexpr char seatLabelShader[]=R"AC6(
static const uint seatLetters[19]={0,8,2,1, 14,9,0,11,1,11,9,3, 0,8,1,1,11,3,15};
static const float seatOffsets[19]={0,132,264,396, 588,720,852,984,1020,1152,1188,1320,
                                    1512,1644,1776,1908,2040,2076,2208};
bool seatPlate(float2 uv){
    return uv.x>.6070 && uv.x<.6752 && uv.y>.2027 && uv.y<.2079;
}
float seatInk(float2 uv,float2 wide){
    float2 p=float2(1160+(uv.x-.6408)*3148/.0845,50-(uv.y-.2054)*3050/.090);
    float2 foot=wide*float2(3148/.0845,3050/.090);
    float aa=max(.25,max(foot.x,foot.y));
    if(any(p<float2(-20,-20)) || p.x>2340 || p.y>120) return 0;
    float dist=200;
    [loop] for(uint i=0;i<19;++i){
        float x=p.x-seatOffsets[i];
        if(x>-20 && x<132) dist=min(dist,purgeGlyphDistance(float2(x,p.y),seatLetters[i]));
    }
    return saturate(.5+(8.5-dist)/aa)*min(1,17/aa);
}
)AC6";
} // namespace ac6
