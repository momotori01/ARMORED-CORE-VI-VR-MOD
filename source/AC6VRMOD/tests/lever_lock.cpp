// The lock under each stick (BACKLOG 160, src/lever_lock.hpp): out of the pieces of the cabin it is made whole or not at all, the two are
// each other in a mirror, its clasps turn about their pins and leave the way of the stick free, it stays off the deck however the stick
// leans and off the keys before it, and its lamps flash no more than twice in a second. CPU only.
// lever_lock_test cockpit.ac6mesh
#include "deck_mesh.hpp"
#include "desk_keys.hpp"
#include "lever_lock.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"lever_lock line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
using namespace ac6;
using L=LeverLock;
using V=PurgeMount::Vertex;
namespace {
float length(Vec v){return std::sqrt(dot(v,v));}
struct Place {float r,h;};
// From the column of its stick, in millimetres.
Place of(Vec p){
    const Vec d=minus({std::abs(p.x),p.y,p.z},L::foot);
    const float h=dot(d,L::column);
    return {1000*length(minus(d,scale(L::column,h))),1000*h};
}
// As withLever() of the cabin leans what stands on a stick: `slope` of controls.hpp, about the pivot of the right one.
Vec leant(Vec p,float x,float z){
    const Vec up=scale(Vec{x,1,z},1/length({x,1,z})),a=cross(up,{0,0,1}),right=scale(a,1/length(a)),on=cross(right,up),d=minus(p,leverPivot(1));
    return plus(leverPivot(1),plus(plus(scale(right,d.x),scale(up,d.y)),scale(on,d.z)));
}
Vec round(Vec p,float angle){
    const Vec d=minus(p,L::foot);
    const float s=std::sin(angle),c=std::cos(angle);
    return plus(L::foot,plus(plus(scale(d,c),scale(cross(L::column,d),s)),scale(L::column,dot(L::column,d)*(1-c))));
}
std::vector<V> read(const char* file){
    std::ifstream in(file,std::ios::binary);
    char tag[8]{};
    unsigned n{};
    CHECK(in.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8) && in.read(reinterpret_cast<char*>(&n),4) && n==PurgeMount::stockVertices);
    std::vector<V> mesh(n);
    CHECK(in.read(reinterpret_cast<char*>(mesh.data()),std::streamsize(n*sizeof(V))));
    return mesh;
}
void whole(const std::vector<V>& stock,const std::vector<V>& shown,unsigned from){
    int parts[4]{},lamps=0;
    for(unsigned i=0;i<L::room;++i){
        const V& v=shown[from+i];
        const int k=int(v.part)-L::Fixed;
        CHECK(k>=0 && k<4 && v.part==float(int(v.part)));
        ++parts[k];
        CHECK((k&1)==(v.pos.x>0));
        CHECK(finite(v.pos) && std::abs(length(v.normal)-1)<.002f);
        lamps+=v.v>4;
        CHECK(v.v==L::lampMark || v.v>=-.01f && v.v<=1.01f && v.u>=-.01f && v.u<=1.01f);
        const Place at=of(v.pos);
        CHECK(at.r<37.85f && at.h>11.9f && at.h<33.7f);      // 37.78 and 33.55: the outer corners of the closed clasps, as in the shape that the room for the fingers was counted with
    }
    CHECK(parts[0]==parts[1] && parts[2]==parts[3] && parts[2]==3*3*(58+18+38));
    CHECK(lamps==2*3*(3*20+3*38));
    // In a mirror, corner by corner, turned the other way round.
    for(unsigned t=0;t<L::room/2;t+=3) for(unsigned k=0;k<3;++k){
        const V &a=shown[from+t+k],&b=shown[from+L::room/2+t+(3-k)%3];
        CHECK(length(minus({-a.pos.x,a.pos.y,a.pos.z},b.pos))<1e-6f && length(minus({-a.normal.x,a.normal.y,a.normal.z},b.normal))<1e-5f && a.u==b.u && a.v==b.v);
    }
    // Its steel is the steel of the cabin, whatever has been marked in the copy that is drawn.
    CHECK(std::abs(shown[from].u-stock[30616*3].u)<.005f);
    std::printf("PASS two locks of %u triangles, %d of them lamps\n",L::pieces,lamps/6);
}
void moves(const std::vector<V>& shown,unsigned from){
    float least=1e9f,high=0,wide=0;
    for(unsigned t=0;t<L::room;t+=3){
        if(shown[from+t].part<L::Clasp) continue;
        const bool left=shown[from+t].part==L::Clasp;
        for(const float open:{0.f,.25f,.5f,.75f,1.f}){
            Vec now[3];
            for(int k=0;k<3;++k){
                const Vec was=shown[from+t+unsigned(k)].pos;
                now[k]=L::swung(was,left,open);
                if(open==0) CHECK(length(minus(now[k],was))<2e-6f);
                const Vec other=L::swung({-was.x,was.y,was.z},!left,open);
                CHECK(length(minus({-now[k].x,now[k].y,now[k].z},other))<2e-6f);
                const Place at=of(now[k]);
                high=std::max(high,at.h);wide=std::max(wide,at.r);
                CHECK(at.h>28.4f);
                if(open==1) least=std::min(least,at.r);
            }
            for(int k=0;k<3;++k){
                const Vec a=shown[from+t+unsigned(k)].pos,b=shown[from+t+unsigned((k+1)%3)].pos;
                CHECK(std::abs(length(minus(now[k],now[(k+1)%3]))-length(minus(a,b)))<3e-6f);
            }
        }
    }
    std::printf("  open: nothing of a clasp nearer than %.1f mm to the column, up to %.1f mm along it, out to %.1f mm\n",double(least),double(high),double(wide));
    CHECK(least>33 && high<43 && wide<43);        // the collar of the stick and the cone are inside of that
    CHECK(L::eased(-1)==0 && L::eased(0)==0 && L::eased(1)==1 && L::eased(2)==1);
    for(float t=0;t<1;t+=.05f) CHECK(L::eased(t+.05f)>L::eased(t));
    std::puts("PASS the clasps");
}
void room(const std::vector<V>& shown,unsigned from){
    float low=9,near_=9;
    for(unsigned i=L::room/2;i<L::room;++i){
        const V& v=shown[from+i];
        const bool clasp=v.part>=L::Clasp;
        if(of(v.pos).r<32.8f && !clasp) continue;                 // over the ring of the stick itself
        for(const float open:{0.f,.5f,1.f}){
            if(open>0 && !clasp) continue;
            const Vec q=clasp?L::swung(v.pos,false,open):v.pos;
            const auto rest=leverSlope({0,0});
            near_=std::min(near_,DeskKeys::z-.0122f-leant(q,rest.x,rest.y).z);
            for(const float twist:{-.44f,0.f,.44f}){             // TWIST STICK, as far as it goes: only a stick that is on its mount
                if(twist!=0 && open>0) continue;
                const Vec p=round(q,twist);
                for(int a=0;a<24;++a) for(const float m:{.5f,1.f}){
                    const float at=float(a)*6.2831853f/24;
                    const auto s=leverSlope({m*std::sin(at),m*std::cos(at)});
                    low=std::min(low,leant(p,s.x,s.y).y);
                }
            }
        }
    }
    std::printf("  leant over any way it stays %.1f mm over the deck; at rest %.1f mm before the keys\n",double(1000*(low-.5200f)),double(1000*near_));
    CHECK(low>.5210f);
    CHECK(near_>.050f);
    std::puts("PASS its room");
}
void refused(const std::vector<V>& stock){
    const auto no=[&](auto spoil){
        auto broken=stock;
        spoil(broken);
        auto shown=broken;
        unsigned shell=PurgeMount::stockVertices;
        const size_t was=shown.size();
        CHECK(!L::append(broken,shown,shell) && shell==PurgeMount::stockVertices && shown.size()==was);
        CHECK(!std::memcmp(shown.data(),broken.data(),was*sizeof(V)));
    };
    no([](auto& m){m.resize(3000);});
    for(const unsigned t:{55454u,55011u,26669u,56596u,49273u,62450u}) no([&](auto& m){for(int k=0;k<3;++k) m[size_t(t)*3+size_t(k)].pos.y+=.05f;});
    no([](auto& m){m[49273*3].pos.x=std::nanf("");});
    std::puts("PASS another cabin gets none");
}
void lamps(){
    using Lamp=LeverDetach::Lamp;
    for(unsigned long long t=0;t<4000;t+=7) CHECK(L::shine(Lamp::Dark,t)==0 && L::shine(Lamp::Locked,t)==1 && L::shine(Lamp::Away,t)==L::shine(Lamp::Away,0) && L::shine(Lamp::Away,t)<-.3f);
    for(const Lamp lamp:{Lamp::Ready,Lamp::Waits}){
        const float sign=lamp==Lamp::Ready?1.f:-1.f;
        int flashes=0;
        bool on=false;
        float before=sign*L::shine(lamp,99999);
        for(unsigned long long t=100000;t<110000;++t){
            const float x=sign*L::shine(lamp,t);
            CHECK(x>0 && x<=1 && std::abs(x-before)<.02f);        // both eyes are drawn within a few milliseconds
            before=x;
            if(on?x<.3f:x>.7f){on=!on;flashes+=on;}
        }
        std::printf("  %s: %d flashes in 10 s\n",lamp==Lamp::Ready?"ready":"waits",flashes);
        CHECK(flashes>=9 && flashes<=20);
    }
    std::puts("PASS the lamps");
}
}
int main(int argc,char** argv){
    CHECK(argc==2);
    lamps();
    const auto stock=read(argv[1]);
    auto shown=stock;
    unsigned shell=PurgeMount::stockVertices;
    CHECK(DeckMesh::split(shown,shell));                         // as in Cockpit::open: that one marks and cuts
    shown.push_back({{1,2,3},{0,1,0},.1f,.2f,65});                // the cover of the core stands behind the cabin
    const auto was=shown;
    const unsigned from=shell;
    CHECK(L::append(stock,shown,shell));
    CHECK(shell==from+L::room && shown.size()==was.size()+L::room);
    CHECK(!std::memcmp(shown.data(),was.data(),from*sizeof(V)) && !std::memcmp(&shown[shell],&was[from],sizeof(V)));
    whole(stock,shown,from);
    moves(shown,from);
    room(shown,from);
    refused(stock);
    std::puts("lever_lock: all passed");
    return 0;
}
