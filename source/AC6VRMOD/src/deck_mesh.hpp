#pragma once
// The slab of each side deck in the mesh of the cabin (deck_slide.hpp): what stands on it is marked, the body of the deck is cut along
// the height of the rails, and both halves are closed. The vertex shader moves what is marked. u carries the mark: the stock mesh has
// 0..1 there. Only in the copy that is drawn; everything that goes by the number of a triangle has to be done before.
#include "purge_mount.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <span>
#include <vector>

namespace ac6 {
struct DeckMesh {
    using Vertex=PurgeMount::Vertex;
    static constexpr float mark=8;                      // added to u
    static constexpr float cut=.480f;                   // the slab is 29 mm thick; seat metres
    static constexpr unsigned moved=10193,opened=301;   // triangles of AC6CAB03 that stand on the slabs, and of the body that is cut
    static constexpr unsigned room=3*1200;              // vertices that are added at most
    // Adds the new triangles at `shell`, the end of the stock cabin in `mesh`, and moves `shell` behind them. False, and nothing is
    // changed: not this cabin.
    static bool split(std::vector<Vertex>& mesh,unsigned& shell){
        constexpr unsigned stock=PurgeMount::stockVertices;
        if(shell!=stock || mesh.size()<stock) return false;
        std::vector<unsigned> goes,body;
        for(unsigned t=0;t<stock/3;++t){
            const Vertex* v=&mesh[size_t(t)*3];
            float low=9;
            bool in=true;
            for(int k=0;k<3;++k){
                const float x=std::abs(v[k].pos.x);
                in=in && x>.3000f && x<.4990f && v[k].pos.y>.4035f && v[k].pos.y<.80f && v[k].pos.z>-.0220f && v[k].pos.z<.3557f;
                low=std::min(low,v[k].pos.y);
            }
            if(!in) continue;
            if(t>=18142 && t<20022 || t>=20409 && t<20411 || t>=21771 && t<21789) body.push_back(t);
            // Not the wall of the cabin beside it (the first ones), the lever PITCH LOCK on its own panel, and the side screens.
            else if(t>=10000 && (t<34254 || t>=34360) && v[0].part!=4 && low>.4795f) goes.push_back(t);
        }
        if(goes.size()!=moved || body.size()!=opened) return false;
        const float worn[2]{mesh[30616*3].u,mesh[30616*3].v};           // bare steel: a screw of the left plate
        for(const unsigned t:goes) for(int k=0;k<3;++k) mesh[size_t(t)*3+k].u+=mark;
        std::vector<Vertex> more;
        for(const unsigned t:body){
            const std::array<Vertex,3> was{mesh[size_t(t)*3],mesh[size_t(t)*3+1],mesh[size_t(t)*3+2]};
            unsigned n=0;
            for(const float side:{1.f,-1.f}){
                Vertex p[4];
                int c=0;
                for(int k=0;k<3;++k){
                    const Vertex &a=was[k],&b=was[(k+1)%3];
                    const float da=side*(a.pos.y-cut),db=side*(b.pos.y-cut);
                    if(da>=0) p[c++]=a;
                    if((da>=0)!=(db>=0)) p[c++]=between(a,b,da/(da-db));
                }
                for(int k=1;k+1<c;++k){
                    const Vertex one[]{p[0],p[k],p[k+1]};
                    for(int i=0;i<3;++i){
                        Vertex w=one[i];
                        if(side>0) w.u+=mark;
                        if(n==0) mesh[size_t(t)*3+i]=w; else more.push_back(w);
                    }
                    ++n;
                }
            }
        }
        for(const float s:{1.f,-1.f}) close(more,s,worn);
        if(more.size()>room) return false;      // checked by tests/deck_slide.cpp: it never is
        mesh.insert(mesh.begin()+stock,more.begin(),more.end());
        shell+=unsigned(more.size());
        return true;
    }
private:
    static Vertex between(const Vertex& a,const Vertex& b,float f){
        const auto mix=[&](float x,float y){return x+f*(y-x);};
        return {{mix(a.pos.x,b.pos.x),mix(a.pos.y,b.pos.y),mix(a.pos.z,b.pos.z)},
                {mix(a.normal.x,b.normal.x),mix(a.normal.y,b.normal.y),mix(a.normal.z,b.normal.z)},mix(a.u,b.u),mix(a.v,b.v),a.part};
    }
    // A flat piece as seen at the right side; at the left the same in a mirror. In the paint of a bare plate of the atlas, as large as that
    // of the deck: the place under the slab in the paint of the deck itself has its print.
    static void face(std::vector<Vertex>& out,float s,std::initializer_list<Vec> corners,Vec n,bool slides,const float* metal=nullptr){
        const Vec* c=corners.begin();
        const bool turn=(dot(cross(minus(c[1],c[0]),minus(c[2],c[0])),n)<0)!=(s<0);
        const auto put=[&](Vec p){
            out.push_back({{s*p.x,p.y,p.z},{s*n.x,n.y,n.z},(metal?metal[0]:.1480f+.1840f*(p.z+.0216f))+(slides?mark:0),
                           metal?metal[1]:.3624f+.1840f*(.4984f-p.x),0});
        };
        for(size_t k=1;k+1<corners.size();++k){put(c[0]);put(c[turn?k+1:k]);put(c[turn?k:k+1]);}
    }
    static void bar(std::vector<Vertex>& out,float s,Vec low,Vec high,const float* metal){
        const auto [x0,y0,z0]=low;
        const auto [x1,y1,z1]=high;
        face(out,s,{{x0,y1,z0},{x1,y1,z0},{x1,y1,z1},{x0,y1,z1}},{0,1,0},false,metal);
        for(const float z:{z0,z1}) face(out,s,{{x0,y0,z},{x1,y0,z},{x1,y1,z},{x0,y1,z}},{0,0,z==z0?-1.f:1.f},false,metal);
        for(const float x:{x0,x1}) face(out,s,{{x,y0,z0},{x,y0,z1},{x,y1,z1},{x,y1,z0}},{x==x0?-1.f:1.f,0,0},false,metal);
    }
    static void close(std::vector<Vertex>& out,float s,const float* metal){
        constexpr float y=cut,under=y+.0002f;
        // The outline of the slab from above.
        face(out,s,{{.3024f,y,-.0212f},{.4982f,y,-.0212f},{.4952f,y,.3549f},{.3315f,y,.3549f},{.3277f,y,.3533f},{.3024f,y,.3134f}},{0,1,0},false);
        face(out,s,{{.3024f,under,-.0212f},{.4982f,under,-.0212f},{.4952f,under,.3549f},{.3315f,under,.3549f},{.3277f,under,.3533f},{.3024f,under,.3134f}},{0,-1,0},true);
        face(out,s,{{.4952f,y,.3547f},{.3315f,y,.3547f},{.3315f,.5094f,.3547f},{.4952f,.5094f,.3547f}},{0,0,1},true);
        face(out,s,{{.3784f,y,-.0214f},{.4982f,y,-.0214f},{.4982f,.4970f,-.0214f},{.4279f,.4870f,-.0214f}},{0,0,-1},true);
        face(out,s,{{.4980f,y,-.0212f},{.4950f,y,.3547f},{.4950f,.5088f,.3547f},{.4980f,.5088f,-.0212f}},{1,0,0},true);
        // The walls of the bay that it leaves: in front, behind up to the armrest, and outside.
        face(out,s,{{.3300f,y,.3553f},{.4982f,y,.3553f},{.4982f,.5094f,.3553f},{.3300f,.5094f,.3553f}},{0,0,-1},false);
        face(out,s,{{.3784f,y,-.0216f},{.4982f,y,-.0216f},{.4982f,.4970f,-.0216f},{.4279f,.4870f,-.0216f}},{0,0,1},false);
        face(out,s,{{.4984f,y,-.0216f},{.4984f,y,.3553f},{.4984f,.5096f,.3553f},{.4984f,.5096f,-.0216f}},{-1,0,0},false);
        // Two rails across, and the rack between them.
        for(const float z:{.045f,.285f}){
            bar(out,s,{.3060f,y,z-.0090f},{.4940f,y+.0050f,z+.0090f},metal);
            bar(out,s,{.3060f,y+.0050f,z-.0045f},{.4940f,y+.0085f,z+.0045f},metal);
        }
        for(int k=0;k<30;++k){const float x=.3110f+.0060f*k;bar(out,s,{x,y,.1520f},{x+.0032f,y+.0045f,.1680f},metal);}
    }
};
}  // namespace ac6
