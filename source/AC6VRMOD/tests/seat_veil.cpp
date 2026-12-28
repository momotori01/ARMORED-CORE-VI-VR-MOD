// The back of the seat gets thin when it comes to the eyes of a pilot who looks level (seat_veil.hpp, BACKLOG 177): all of it, and equally. Without a lean
// nothing goes, wherever the head is. The squab and the walls are not marked, or the panels would leave a hole that nobody fills. Nothing comes or goes at a
// stroke, neither with the lean nor with the way of the head. With the mesh of the cabin the same for the seat that is drawn.
#include "seat_veil.hpp"
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("seat_veil line %d: %s\n",__LINE__,#c);return 1;}}while(0)
#define CHECKED(c) do{if(!(c)){std::printf("seat_veil line %d: %s\n",__LINE__,#c);return false;}}while(0)
namespace {
using Corner=PurgeMount::Vertex;
Rot about(Vec axis,float degrees){const float a=degrees*.0087266463f,s=std::sin(a)/std::sqrt(dot(axis,axis));return {axis.x*s,axis.y*s,axis.z*s,std::cos(a)};}
void side(std::vector<Corner>& mesh,Vec a,Vec b,Vec c,Vec d,float part){
    for(const Vec& p:{a,b,c,a,c,d}) mesh.push_back({p,{0,0,1},0,0,part});
}
// A box, its corners `low` and `high`.
void box(std::vector<Corner>& mesh,Vec l,Vec h,float part){
    side(mesh,{l.x,l.y,l.z},{h.x,l.y,l.z},{h.x,h.y,l.z},{l.x,h.y,l.z},part);side(mesh,{l.x,l.y,h.z},{h.x,l.y,h.z},{h.x,h.y,h.z},{l.x,h.y,h.z},part);
    side(mesh,{l.x,l.y,l.z},{l.x,h.y,l.z},{l.x,h.y,h.z},{l.x,l.y,h.z},part);side(mesh,{h.x,l.y,l.z},{h.x,h.y,l.z},{h.x,h.y,h.z},{h.x,l.y,h.z},part);
    side(mesh,{l.x,l.y,l.z},{h.x,l.y,l.z},{h.x,l.y,h.z},{l.x,l.y,h.z},part);side(mesh,{l.x,h.y,l.z},{h.x,h.y,l.z},{h.x,h.y,h.z},{l.x,h.y,h.z},part);
}
// The nearest place, asked in the plain way.
float slowly(const std::vector<Corner>& own,Vec p){
    float most=1e9f;
    for(size_t t=0;t<own.size();t+=3) for(int j=0;j<=40;++j) for(int k=0;j+k<=40;++k){
        const Vec q=plus(own[t].pos,plus(scale(minus(own[t+1].pos,own[t].pos),j/40.f),scale(minus(own[t+2].pos,own[t].pos),k/40.f)));
        const Vec d=minus(p,q);
        most=std::min(most,std::sqrt(dot(d,d)));
    }
    return most;
}
}
int main(int argc,char** argv){
    std::mt19937 dice(177);
    const auto in=[&](float a,float b){return std::uniform_real_distribution<float>(a,b)(dice);};
    std::vector<Corner> mesh;
    box(mesh,{-.4f,.2f,-.2f},{-.3f,.8f,.6f},0);                     // a wall: it stays, however near
    box(mesh,{-.25f,.17f,-.30f},{.25f,.396f,.27f},SeatVeil::seat);  // the squab: it stays as well
    const size_t stays=mesh.size();
    box(mesh,{-.14f,.95f,-.72f},{.14f,1.17f,-.60f},SeatVeil::seat); // the headrest
    box(mesh,{-.29f,.30f,-.80f},{.29f,.95f,-.62f},SeatVeil::seat);  // the back
    std::vector<Corner> given=mesh;
    std::reverse(mesh.begin(),mesh.end());                          // in any order (draw_order.hpp)
    SeatVeil veil;
    auto own=veil.take(mesh);
    CHECK(own.size()==mesh.size()-stays);
    std::reverse(mesh.begin(),mesh.end());
    for(size_t i=0;i<mesh.size();++i){
        CHECK(mesh[i].part==(i<stays?given[i].part:SeatVeil::mark));
        mesh[i].part=given[i].part;
        CHECK(!std::memcmp(&mesh[i],&given[i],sizeof(Corner)));     // the mark and nothing else
    }
    for(const Corner& c:own) CHECK(c.part==SeatVeil::mark);

    // Upright: nothing, not even with the eyes in the middle of the headrest.
    for(int n=0;n<20000;++n){
        veil.follow({0,0,0,1},{in(-.3f,.3f),in(.8f,1.3f),in(-.8f,0)});
        CHECK(veil.share({0,0,0})==0);
    }
    // And with nothing that says where the eyes are.
    veil.follow(about({1,0,0},40),{NAN,0,0});
    CHECK(veil.share({0,0,0})==0);

    // As much goes as the nearest place says, with the seat in any place.
    int all=0,some=0,none=0;
    const auto measure=[&](int times){
        for(int n=0;n<times;++n){
            const size_t t=3*(size_t(dice())%(own.size()/3));
            const Vec way{0,in(-.15f,.15f),in(-.15f,.15f)};
            Vec d{in(-1,1),in(-1,1),in(-1,1)};d=scale(d,1/std::sqrt(dot(d,d)+1e-9f));
            const Vec eyes=plus(own[t+n%3].pos,scale(d,in(0,.3f)));
            veil.follow(about({in(-1,1),0,in(-1,1)},in(3.1f,170)),plus(way,eyes));
            const float share=veil.share(way),r=slowly(own,eyes);
            CHECKED(std::abs(veil.nearest(eyes,1)-r)<.011f && veil.nearest(eyes,1)<=r+1e-4f);
            CHECKED(share>=0 && share<=1);
            if(r<SeatVeil::gone){++all;CHECKED(share==1);}
            else if(r>SeatVeil::full+.011f){++none;CHECKED(share==0);}
            else {++some;CHECKED(std::abs(share-(1-SeatVeil::whole(r)))<.25f);}
        }
        return true;
    };
    if(measure(3000)!=true) return 1;
    CHECK(all>300 && some>300 && none>300);
    // Home, in the seat: nothing is thin, whatever the lean.
    veil.follow(about({1,0,0},60),{0,1.05f,-.28f});
    CHECK(veil.share({0,0,0})==0);

    // It comes in with the lean and with the way: no more than a hundredth in a hundredth of a degree, or a sixth in 5 mm.
    float last=0;
    for(float a=0;a<=6;a+=.01f){
        veil.follow(about({1,0,0},a),{0,1.05f,-.55f});
        const float share=veil.share({0,0,0});
        CHECK(share>=last-1e-4f && share-last<.01f);
        last=share;
    }
    CHECK(last==1);
    CHECK(SeatVeil::whole(SeatVeil::full)==1 && SeatVeil::whole(1)==1 && SeatVeil::whole(SeatVeil::gone)==0 && SeatVeil::whole(0)==0);
    const auto smooth=[&](Vec from,Vec to){
        float was=-1;
        for(int k=0;k<=400;++k){
            const Vec at=plus(from,scale(minus(to,from),k/400.f));
            veil.follow(about({1,0,0},45),at);
            const float share=veil.share({0,0,0});
            const Vec step=scale(minus(to,from),1/400.f);
            if(was>=0 && std::abs(share-was)>1.5f/(SeatVeil::full-SeatVeil::gone)*std::sqrt(dot(step,step))+1e-3f) return false;
            was=share;
        }
        return true;
    };
    for(int n=0;n<500;++n) CHECK(smooth({in(-.4f,.4f),in(.6f,1.4f),in(-.9f,.1f)},{in(-.4f,.4f),in(.6f,1.4f),in(-.9f,.1f)}));

    // The seat that is drawn.
    if(argc>1){
        std::ifstream file(argv[1],std::ios::binary);
        char name[8]{};unsigned count=0;
        CHECK(file.read(name,8) && file.read(reinterpret_cast<char*>(&count),4) && count>1000 && count<4000000);
        std::vector<Corner> cabin(count);
        static_assert(sizeof(Corner)==36);
        CHECK(file.read(reinterpret_cast<char*>(cabin.data()),std::streamsize(count)*36));
        own=veil.take(cabin);
        float low=9,high=0,left=0,rest=9;
        const Vec home{0,1.05f,-.28f};
        for(const Corner& c:cabin){
            const Vec d=minus(c.pos,home);
            if(c.part==SeatVeil::seat){left=std::max(left,c.pos.y);rest=std::min(rest,std::sqrt(dot(d,d)));}
            if(c.part==SeatVeil::mark){low=std::min(low,c.pos.y);high=std::max(high,c.pos.y);}
        }
        std::printf("the seat that is drawn: %d triangles of the back, from %.3f to %.3f; what stays ends at %.3f, %.0f cm from the resting eyes; the back %.1f cm\n",
                    int(own.size()/3),double(low),double(high),double(left),double(rest*100),double(veil.nearest(home,1)*100));
        CHECK(own.size()/3>1500 && high>1.1f && low<.3f);
        // A clear gap between the two, and what stays is out of reach.
        CHECK(left<SeatVeil::above-.08f && rest>.50f+SeatVeil::full);
        CHECK(veil.nearest(home,1)>SeatVeil::full+.05f);
        for(int n=0;n<300;++n) CHECK(smooth({in(-.3f,.3f),in(.7f,1.3f),in(-.8f,-.1f)},{in(-.3f,.3f),in(.7f,1.3f),in(-.8f,-.1f)}));
        if(measure(60)!=true) return 1;
    }
    std::printf("%d times at the eyes, %d thin, %d out of reach\nPASS seat veil\n",all,some,none);
    return 0;
}
