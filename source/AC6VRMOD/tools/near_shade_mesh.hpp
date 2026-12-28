// The cabin as the light meets it: the mesh of cockpit.ac6mesh after the same mapping as Cockpit::open, without the
// floor that the pixel shader discards, in three groups (cabin, seat, moving parts), with a BVH for rays and distances.
#pragma once
#include "purge_mount.hpp"
#include "scan_mesh.hpp"
#include "seat_mount.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <functional>
#include <thread>
#include <vector>

namespace nearbake {
using ac6::Vec; using ac6::plus; using ac6::minus; using ac6::scale; using ac6::dot; using ac6::cross;
using Vertex=ac6::PurgeMount::Vertex;
enum Group {Cabin,Seat,Moving};

inline Group groupOf(int part){
    if(part==2) return Seat;
    // sticks with trigger and hat, start-up switches, starter, purge and scan caps, radio, BYPASS and ECM, seat ring
    if(part==1 || part==3 || (part>=12 && part<16) || part==20 || part==24 || (part>=26 && part<=30) || part==34 ||
       part==35 || part==39 || part==46 || part==47 || (part>=48 && part<56)) return Moving;
    return Cabin;
}
// Cockpit::open, up to CoreCover::append. Keep the two in step: the hash of the result is what the game compares.
inline bool load(const char* path,std::vector<Vertex>& mesh){
    std::ifstream in(path,std::ios::binary); char tag[8]{}; unsigned count=0;
    if(!in.read(tag,8) || memcmp(tag,"AC6CAB03",8) || !in.read(reinterpret_cast<char*>(&count),4) || count!=ac6::PurgeMount::stockVertices) return false;
    mesh.resize(count); if(!in.read(reinterpret_cast<char*>(mesh.data()),std::streamsize(36)*count)) return false;
    struct Range {unsigned first,end; int part;};
    constexpr Range ranges[]={{25999,26125,48},{26125,26251,49},{26251,26377,50},{31690,31728,51},{31728,31766,52},
        {32662,32680,53},{32818,32836,54},{32800,32818,55},{61228,61266,24},{31490,31530,56},{31530,31570,57},{31570,31610,58},
        {31610,31650,59},{31650,31690,60},{32680,32720,61},{32720,32760,62},{32760,32800,63},{32278,32296,34},{32368,32464,35},
        {34162,34208,46},{34208,34254,47}};
    if(!ac6::ScanMount::map(mesh) || !ac6::PurgeMount::map(mesh)) return false;
    for(auto r:ranges) for(unsigned j=r.first*3;j<r.end*3;++j) mesh[j].part=float(r.part);
    return ac6::SeatMount::map(mesh);
}
struct Tri {Vec a,b,c,na,nb,nc; int part;};
// src/cockpit.cpp, ps(): "if(v.part==0 || v.part==5)" ... discard
inline bool discarded(const Vec& p){
    const float x=std::abs(p.x),y=p.y,z=p.z;
    if(!(y<.463f && z>.30f && x<.274f)) return false;
    const bool rail=(x>.134f && x<.162f) || (x>.219f && x<.246f);
    const bool pedals=x>.109f && y>.018f && y<.28f && z<.916f && (z>.70f || rail);
    return !pedals && (x<.112f || y<.29f || z>.915f);
}
inline bool discarded5(const Vec& p){
    const float x=std::abs(p.x);
    return p.y<.463f && p.z>.30f && x<.274f && (x<.112f || p.y<.29f || p.z>.915f);
}
inline void split(const Tri& t,std::vector<Tri>& out,int depth=0){
    const float lox=std::min({t.a.x,t.b.x,t.c.x}),hix=std::max({t.a.x,t.b.x,t.c.x});
    if(std::min({t.a.y,t.b.y,t.c.y})>=.463f || std::max({t.a.z,t.b.z,t.c.z})<=.30f || lox>=.274f || hix<=-.274f){ out.push_back(t); return; }
    const float e[3]={dot(minus(t.b,t.a),minus(t.b,t.a)),dot(minus(t.c,t.b),minus(t.c,t.b)),dot(minus(t.a,t.c),minus(t.a,t.c))};
    const int k=int(std::max_element(e,e+3)-e);
    if(e[k]<.008f*.008f || depth>24){
        const Vec m=scale(plus(plus(t.a,t.b),t.c),1/3.f);
        if(!(t.part==5?discarded5(m):discarded(m))) out.push_back(t);
        return;
    }
    const auto half=[](Vec p,Vec q){return scale(plus(p,q),.5f);};
    Tri u=t,v=t;
    if(k==0){ u.b=v.a=half(t.a,t.b); u.nb=v.na=half(t.na,t.nb); }
    if(k==1){ u.c=v.b=half(t.b,t.c); u.nc=v.nb=half(t.nb,t.nc); }
    if(k==2){ u.a=v.c=half(t.c,t.a); u.na=v.nc=half(t.nc,t.na); }
    split(u,out,depth+1); split(v,out,depth+1);
}
inline void triangles(const std::vector<Vertex>& mesh,std::vector<Tri> (&out)[3]){
    for(size_t i=0;i+2<mesh.size();i+=3){
        const auto &a=mesh[i],&b=mesh[i+1],&c=mesh[i+2]; const int part=int(a.part);
        const Tri t{a.pos,b.pos,c.pos,a.normal,b.normal,c.normal,part};
        const Vec n=cross(minus(t.b,t.a),minus(t.c,t.a)); if(!(dot(n,n)>1e-20f)) continue;
        if(part==0 || part==5) split(t,out[Cabin]); else out[groupOf(part)].push_back(t);
    }
}
struct Hit {float t=1e9f; int tri=-1; float u=0,v=0;};
struct Bvh {
    struct Node {float lo[3],hi[3]; int first,count;}; // count 0: children first, first+1
    std::vector<Node> nodes; std::vector<Tri> tris;
    void build(std::vector<Tri> source){
        tris=std::move(source); nodes.clear(); if(tris.empty()) return;
        nodes.reserve(tris.size()*2+2); nodes.push_back({}); fill(0,0,int(tris.size()));
    }
    static float at(const Vec& v,int k){return k==0?v.x:k==1?v.y:v.z;}
    void fill(int n,int first,int count){
        float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f},cl[3]={1e9f,1e9f,1e9f},ch[3]={-1e9f,-1e9f,-1e9f};
        for(int i=first;i<first+count;++i) for(int k=0;k<3;++k){
            const float a=at(tris[i].a,k),b=at(tris[i].b,k),c=at(tris[i].c,k),m=(a+b+c)/3;
            lo[k]=std::min({lo[k],a,b,c}); hi[k]=std::max({hi[k],a,b,c}); cl[k]=std::min(cl[k],m); ch[k]=std::max(ch[k],m); }
        for(int k=0;k<3;++k){nodes[n].lo[k]=lo[k]-1e-6f;nodes[n].hi[k]=hi[k]+1e-6f;}
        nodes[n].first=first; nodes[n].count=count;
        if(count<=4) return;
        // binned surface area
        float best=1e30f; int axis=-1,cut=0; constexpr int bins=16;
        const auto area=[](const float* l,const float* h){const float x=h[0]-l[0],y=h[1]-l[1],z=h[2]-l[2];return x*y+y*z+z*x;};
        for(int k=0;k<3;++k){
            if(!(ch[k]-cl[k]>1e-7f)) continue;
            struct B {float lo[3]={1e9f,1e9f,1e9f},hi[3]={-1e9f,-1e9f,-1e9f}; int n=0;} b[bins];
            const float f=bins/(ch[k]-cl[k]);
            for(int i=first;i<first+count;++i){
                const auto& t=tris[i]; auto& o=b[std::min(bins-1,int(((at(t.a,k)+at(t.b,k)+at(t.c,k))/3-cl[k])*f))]; ++o.n;
                for(int j=0;j<3;++j){o.lo[j]=std::min({o.lo[j],at(t.a,j),at(t.b,j),at(t.c,j)});o.hi[j]=std::max({o.hi[j],at(t.a,j),at(t.b,j),at(t.c,j)});} }
            float right[bins]; B r; for(int i=bins-1;i>0;--i){ for(int j=0;j<3;++j){r.lo[j]=std::min(r.lo[j],b[i].lo[j]);r.hi[j]=std::max(r.hi[j],b[i].hi[j]);} r.n+=b[i].n; right[i]=r.n?area(r.lo,r.hi)*r.n:0; }
            B l; for(int i=0;i<bins-1;++i){ for(int j=0;j<3;++j){l.lo[j]=std::min(l.lo[j],b[i].lo[j]);l.hi[j]=std::max(l.hi[j],b[i].hi[j]);} l.n+=b[i].n;
                if(!l.n || l.n==count) continue; const float cost=area(l.lo,l.hi)*l.n+right[i+1]; if(cost<best){best=cost;axis=k;cut=i;} }
        }
        int mid;
        if(axis<0) mid=first+count/2;
        else{
            const float f=bins/(ch[axis]-cl[axis]);
            mid=int(std::partition(tris.begin()+first,tris.begin()+first+count,[&](const Tri& t){return std::min(bins-1,int(((at(t.a,axis)+at(t.b,axis)+at(t.c,axis))/3-cl[axis])*f))<=cut;})-tris.begin());
            if(mid==first || mid==first+count) mid=first+count/2;
        }
        const int child=int(nodes.size()); nodes.push_back({}); nodes.push_back({});
        nodes[n].first=child; nodes[n].count=0;
        fill(child,first,mid-first); fill(child+1,mid,first+count-mid);
    }
    bool ray(const Vec& o,const Vec& d,float tmax,Hit& hit,bool any=false) const {
        if(nodes.empty()) return false;
        const float org[3]={o.x,o.y,o.z},inv[3]={1/(std::abs(d.x)<1e-12f?1e-12f:d.x),1/(std::abs(d.y)<1e-12f?1e-12f:d.y),1/(std::abs(d.z)<1e-12f?1e-12f:d.z)};
        hit.t=std::min(hit.t,tmax); int stack[96],top=0; stack[top++]=0; bool found=false;
        while(top){
            const Node& n=nodes[stack[--top]]; float a=0,b=hit.t;
            for(int k=0;k<3;++k){ float x=(n.lo[k]-org[k])*inv[k],y=(n.hi[k]-org[k])*inv[k]; if(x>y) std::swap(x,y); a=std::max(a,x); b=std::min(b,y); }
            if(a>b) continue;
            if(!n.count){ const bool swap=d.x*0==1; (void)swap; stack[top++]=n.first; stack[top++]=n.first+1; continue; }
            for(int i=n.first;i<n.first+n.count;++i){
                const Tri& t=tris[i]; const Vec e1=minus(t.b,t.a),e2=minus(t.c,t.a),p=cross(d,e2); const float det=dot(e1,p);
                if(std::abs(det)<1e-14f) continue;
                const Vec s=minus(o,t.a); const float u=dot(s,p)/det; if(u<0 || u>1) continue;
                const Vec q=cross(s,e1); const float v=dot(d,q)/det; if(v<0 || u+v>1) continue;
                const float r=dot(e2,q)/det; if(r>0 && r<hit.t){ hit={r,i,u,v}; found=true; if(any) return true; }
            }
        }
        return found;
    }
    static float toTriangle(const Vec& p,const Tri& t){ // squared, Ericson 5.1.5
        const Vec ab=minus(t.b,t.a),ac=minus(t.c,t.a),ap=minus(p,t.a);
        const auto len=[&](const Vec& q){const Vec d=minus(p,q);return dot(d,d);};
        const float d1=dot(ab,ap),d2=dot(ac,ap); if(d1<=0 && d2<=0) return len(t.a);
        const Vec bp=minus(p,t.b); const float d3=dot(ab,bp),d4=dot(ac,bp); if(d3>=0 && d4<=d3) return len(t.b);
        const float vc=d1*d4-d3*d2; if(vc<=0 && d1>=0 && d3<=0) return len(plus(t.a,scale(ab,d1/(d1-d3))));
        const Vec cp=minus(p,t.c); const float d5=dot(ab,cp),d6=dot(ac,cp); if(d6>=0 && d5<=d6) return len(t.c);
        const float vb=d5*d2-d1*d6; if(vb<=0 && d2>=0 && d6<=0) return len(plus(t.a,scale(ac,d2/(d2-d6))));
        const float va=d3*d6-d5*d4; if(va<=0 && d4-d3>=0 && d5-d6>=0) return len(plus(t.b,scale(minus(t.c,t.b),(d4-d3)/((d4-d3)+(d5-d6)))));
        const float f=1/(va+vb+vc); return len(plus(t.a,plus(scale(ab,vb*f),scale(ac,vc*f))));
    }
    float distance(const Vec& p,float limit) const {
        if(nodes.empty()) return limit;
        float best=limit*limit; const float q[3]={p.x,p.y,p.z}; int stack[96],top=0; stack[top++]=0;
        const auto box=[&](const Node& n){float s=0;for(int k=0;k<3;++k){const float d=std::max({n.lo[k]-q[k],0.f,q[k]-n.hi[k]});s+=d*d;}return s;};
        while(top){
            const Node& n=nodes[stack[--top]]; if(box(n)>=best) continue;
            if(n.count){ for(int i=n.first;i<n.first+n.count;++i) best=std::min(best,toTriangle(p,tris[i])); continue; }
            const float a=box(nodes[n.first]),b=box(nodes[n.first+1]);
            if(a<b){stack[top++]=n.first+1;stack[top++]=n.first;}else{stack[top++]=n.first;stack[top++]=n.first+1;}
        }
        return std::sqrt(best);
    }
};
// Half of the processor at most, as agreed for this PC.
template<class F> void parallel(int count,F&& f){
    std::atomic<int> next{0}; std::vector<std::thread> pool; const int n=std::max(1u,std::thread::hardware_concurrency()/2);
    for(int i=0;i<n;++i) pool.emplace_back([&]{ for(int k;(k=next++)<count;) f(k); });
    for(auto& t:pool) t.join();
}
inline Vec unit(Vec v){return scale(v,1/std::sqrt(dot(v,v)));}
} // namespace nearbake
