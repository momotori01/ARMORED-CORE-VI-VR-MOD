#include "seat_heading_review.hpp"
#include <fstream>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <string>
using namespace ac6;
using namespace ac6::seat_heading_review;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
namespace {
constexpr float aspect=16.f/9,deg=57.29577951f;
float yaw(const Camera& a){return deg*std::atan2(a.forward.x,-a.forward.z);}
float pitch(const Camera& a){return deg*std::asin(std::clamp(a.forward.y,-1.f,1.f));}
void unit(){
    Camera tilted{{1,0,0},{0,.8f,-.6f},{0,.6f,.8f},{1,4,-3}};
    auto a=align(tilted,{-1,.2f,0});CHECK(a);
    CHECK(error(a->position,tilted.position)==0 && error(a->forward,{-.8f,.6f,0})<1.e-5f);
    CHECK(a->up.y==tilted.up.y && std::abs(pitch(*a)-pitch(tilted))<.0001f);
    Camera rolled{{.8f,.6f,0},{-.6f,.8f,0},{0,0,1},{-3,2,4}};
    auto b=align(rolled,{0,.25f,-1});CHECK(b);
    CHECK(error(b->forward,{0,0,-1})<.00001f && b->right.y==rolled.right.y && b->up.y==rolled.up.y);
    CHECK(!align(rolled,{0,1,0}));
    Camera pole{{1,0,0},{0,0,-1},{0,1,0},{}};
    CHECK(!align(pole,{0,0,-1}));
    Frame f{2,1,21,10,11,12,tilted,rolled,tilted,.7853982f};
    auto review=compare(f,aspect);CHECK(review);
    CHECK(review->nativeAxes.position.z==tilted.position.z && review->headingOnly.forward.y==tilted.forward.y);
    for(int i=0;i<8;++i){
        auto r=f;
        if(i==0)r.source=0;
        if(i==1)r.source=r.frame;
        if(i==2)r.writeQpc=r.sourceQpc;
        if(i==3)r.readQpc=r.writeQpc-1;
        if(i==4)r.qpc=r.readQpc;
        if(i==5)r.readback.position.x+=.01f;
        if(i==6)r.original.forward={};
        if(i==7)r.vertical=0;
        CHECK(!compare(r,aspect));
    }
    CHECK(!inside(project({},Vec{0,0,-2},.7854f,aspect)));
    CHECK(!inside(project({},Vec{1,0,1},.7854f,aspect)));
    CHECK(inside(project({},Vec{0,0,1},.7854f,aspect)));
}
void read(std::istream& in,Vec& v){CHECK(in>>v.x>>v.y>>v.z);}
void read(std::istream& in,Camera& c){
    for(Vec* p:{&c.right,&c.up,&c.forward,&c.position})read(in,*p);
}
void replay(){
    std::ifstream input("heading-input.txt");CHECK(input);
    std::ofstream out("heading.tsv");CHECK(out);
    out<<"frame\tsource\tms\tageMs\tseatX\tseatY\tseatZ\thalfFov\ttargetRecorded\tupperEvidence";
    for(auto s:{"readback","original","bodyTilt","upper","upperTilt"})
        for(auto n:{"Yaw","Pitch","RefInside","ObservedInside","RefU","RefV"})out<<'\t'<<s<<n;
    out<<'\n';
    out<<std::setprecision(9);
    unsigned count=0,actual=0,strict=0;
    unsigned valid[5]{},insideRef[5]{},insideObs[5]{};
    Frame f{};
    float maxIpd=0,maxCentre=0;
    // An explicit, stationary geometry test point. No target observation is
    // manufactured in frames where the trainer was not drawn.
    constexpr Vec ref{0,0,-164.488007f};
    while(input>>f.frame){
        CHECK(input>>f.source>>f.qpc>>f.sourceQpc>>f.writeQpc>>f.readQpc);
        read(input,f.body);read(input,f.original);read(input,f.readback);
        int ms,level,got;long long freq;
        CHECK(input>>f.vertical>>ms>>freq>>level && freq>0 && level>=0 && level<=2);
        auto r=compare(f,aspect);CHECK(r);
        std::optional<Camera> upper,corrected;
        if(level){
            Camera raw=f.body;
            read(input,raw.right);read(input,raw.up);read(input,raw.forward);
            CHECK(raw.usable());
            upper=raw;
            corrected=align(raw,f.original.forward);
            CHECK(corrected && corrected->forward.y==upper->forward.y);
            strict+=level==2;
        }
        CHECK(input>>got && (got==0 || got==1));Vec target{};
        if(got){read(input,target);++actual;CHECK(finite(target));}
        ++count;
        out<<f.frame<<'\t'<<f.source<<'\t'<<ms<<'\t'<<1000.*(f.writeQpc-f.sourceQpc)/freq
           <<'\t'<<f.body.position.x<<'\t'<<f.body.position.y<<'\t'<<f.body.position.z
           <<'\t'<<deg*r->halfWidth<<'\t'<<got<<'\t'<<level;
        std::optional<Camera> candidates[]{r->recorded,r->nativeAxes,r->headingOnly,upper,corrected};
        for(int i=0;i<5;++i){
            if(!candidates[i]){out<<"\t\t\t\t\t\t";continue;}
            Camera c=*candidates[i];
            CHECK(error(c.position,f.body.position)<.0001f);
            auto uv=project(c,ref,f.vertical,aspect);
            bool shown=inside(uv);++valid[i];insideRef[i]+=shown;
            out<<'\t'<<yaw(c)<<'\t'<<pitch(c)<<'\t'<<shown<<'\t';
            if(got){
                auto vis=inside(project(c,target,f.vertical,aspect));
                insideObs[i]+=vis;out<<vis;
            }
            if(uv)out<<'\t'<<uv->x<<'\t'<<uv->y;
            else out<<"\t\t";
            // Relative head motion is applied exactly once after the comparison.
            Seat head;XrView views[2]{};
            for(int pass=0;pass<2;++pass){
                Vec shift=pass?Vec{.04f,.07f,.05f}:Vec{};
                Rot q=pass?Rot{0,std::sin(.25f),0,std::cos(.25f)}:Rot{0,0,0,1};
                for(int e=0;e<2;++e){
                    views[e].pose={q,plus(shift,rotate(q,{e?.032f:-.032f,0,0}))};
                    views[e].fov=e?XrFovf{-.74f,.95f,.76f,-.93f}:XrFovf{-.96f,.735f,.77f,-.925f};
                }
                auto pair=head.locate(pass+1,c,views,aspect);CHECK(pair);
                auto l=pair->eye[0].optical,rr=pair->eye[1].optical;
                maxIpd=std::max(maxIpd,std::abs(error(l.position,rr.position)-.064f));
                maxCentre=std::max(maxCentre,error(scale(plus(l.position,rr.position),.5f),
                                              plus(c.position,c.fromXR(shift))));
                CHECK(error(l.forward,c.fromXR(rotate(q,{0,0,-1})))<.00001f &&
                      error(rr.forward,l.forward)<.00001f);
            }
        }
        out<<'\n';
    }
    CHECK(input.eof() && count && maxIpd<.0001f && maxCentre<.0001f);
    std::cout<<"rows="<<count<<" observed="<<actual<<" upper same refs="<<strict
             <<" max ipd m="<<maxIpd<<" centre m="<<maxCentre<<"\n";
    for(int i=0;i<5;++i)std::cout<<"axis "<<i<<" n="<<valid[i]<<" fixed point in view="
        <<insideRef[i]<<" observed point in view="<<insideObs[i]<<"\n";
}
}
int main(int argc,char** argv)try{
    unit();if(argc>1 && std::string(argv[1])=="--replay")replay();
    std::cout<<"PASS seat heading review\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
