// Offline only. No hooks, OpenXR runtime, device, window or game.
#include "camera.hpp"
#include "core_training_pose.hpp"
#include "midhook.h"
#include "log.h"
#include <cstdlib>
#include <iostream>
#include <fstream>
#include <sstream>
#include <stdexcept>
using namespace ac6;
// The standalone target links camera.cpp but must never install a hook.
namespace ervr {
void* MidHookInstall(void*,MidHookFn,void*){std::abort();}
void MidHookRemove(void*){std::abort();}
void Log(LogLevel,const char*,...){std::abort();}
}
#define REQUIRE(x) do { if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x); } while(false)
namespace {
bool close(Vec a,Vec b,float eps=.00005f){
    auto d=minus(a,b);
    return dot(d,d)<=eps*eps;
}
corepose::Candidate fixture(uint64_t frame){
    rig::Joints j{{0,7,0},{0,8,0},{0,9.6f,-.1f},{0,9.9f,-.2f},{-1.7f,9,-.25f},{1.7f,9,-.25f}};
    Camera s{{.8f,.6f,0},{-.48f,.64f,.6f},{.36f,-.48f,.8f},{-8,11,23}};
    auto w=[&](Vec p){
        Vec d=minus(p,j.spine);
        return plus(s.position,plus(plus(scale(s.right,d.x),scale(s.up,d.y)),scale(s.forward,d.z)));
    };
    return {frame,8070,s,w({0,8.42f,-.06f}),w(j.neck),w(j.head),w(j.left),w(j.right),j};
}
void check(){
    SeatProbe probe;
    Observed obs{};
    obs.reads=obs.writes=1;obs.fov=1.15f;obs.base.position={22,14,-1};
    auto c=fixture(10);
    REQUIRE(!probe.measure(9,90,obs,nullptr));
    obs.base.position={15,3,9};
    auto p=probe.measure(10,100,obs,&c);
    REQUIRE(p && p->frame==10 && p->xrTime==0 && p->referenceFrame==9 && p->referenceQpc==90);
    REQUIRE(close(p->reference.position,{22,14,-1}) && close(c.eye,p->seat.position));
    REQUIRE(close(p->eyes[0].up,c.spine.up) && close(p->eyes[1].forward,c.spine.forward));
    REQUIRE(close(minus(p->eyes[1].position,p->eyes[0].position),scale(c.spine.right,.064f)));
    REQUIRE(!probe.measure(10,101,obs,&c));
    REQUIRE(!probe.measure(11,110,obs,&c));
    c.frame=13;
    p=probe.measure(13,130,obs,&c);
    REQUIRE(p && !p->referenceFrame);
    c.frame=14;obs.reads=2;
    REQUIRE(probe.measure(14,140,obs,&c));
    c.frame=15;obs.reads=1;
    p=probe.measure(15,150,obs,&c);
    REQUIRE(p && !p->referenceFrame);
    for(unsigned i=0;i<6;++i){
        auto bad=fixture(16+i);
        switch(i){
        case 0:bad.model=0;break;
        case 1:bad.eye.y+=.01f;break;
        case 2:bad.spine.up.x=NAN;break;
        case 3:std::swap(bad.left,bad.right);break;
        case 4:bad.head.z+=1;break;
        case 5:bad.bind.spine.y+=.03f;break;
        }
        REQUIRE(!probe.measure(bad.frame,160+10*i,obs,&bad));
    }
    Tracking t{};
    t.time=4000000;t.aspect=16.f/9;t.recenter=true;
    for(unsigned i=0;i<2;++i){
        float a=i?.035f:-.035f;
        t.eyes[i].pose={{0,std::sin(a),0,std::cos(a)},{i?.0335f:-.0335f,1.3f,0}};
        t.eyes[i].fov={i?-.72f:-.95f,i?.95f:.72f,.86f,-.78f};
    }
    c=fixture(22);
    p=probe.measure(22,220,obs,&c,&t);
    REQUIRE(p && p->xrTime==t.time && close(p->seat.position,c.eye));
    REQUIRE(!close(p->eyes[0].forward,p->eyes[1].forward));
    REQUIRE(close(minus(p->eyes[1].position,p->eyes[0].position),scale(c.spine.right,.067f)));
    SeatProbe sparse;
    REQUIRE(!sparse.measure(22,220,obs,nullptr,&t));
    t.recenter=false;t.time+=11111111;c.frame++;
    for(auto& v:t.eyes) v.pose.position.x+=.12f;
    p=probe.measure(23,230,obs,&c,&t);
    REQUIRE(p && close(scale(plus(p->eyes[0].position,p->eyes[1].position),.5f),
                       plus(c.eye,scale(c.spine.right,.12f))));
    auto delayed=sparse.measure(23,230,obs,&c,&t);
    REQUIRE(delayed && close(delayed->eyes[0].position,p->eyes[0].position) &&
            close(delayed->eyes[1].position,p->eyes[1].position));
    c.frame++;
    REQUIRE(!probe.measure(24,240,obs,&c,&t));
    c.frame++;t.time+=11111111;t.eyes[1].pose.orientation.w=NAN;
    REQUIRE(!probe.measure(25,250,obs,&c,&t));
    REQUIRE(probe.flush());
    c.frame++;
    p=probe.measure(26,260,obs,&c);
    REQUIRE(p && !p->referenceFrame && !p->xrTime);
}
void replay(const char* path){
    std::ifstream stream(path);
    std::string line;
    SeatProbe probe;
    unsigned good=0,total=0;
    while(std::getline(stream,line)){
        std::istringstream row(line);
        corepose::Candidate c{};
        Observed obs{};
        int64_t qpc;
        unsigned valid;
        REQUIRE(row>>c.frame>>qpc>>valid);
        auto v=[&](Vec& x){REQUIRE(row>>x.x>>x.y>>x.z);};
        auto camera=[&](Camera& x){v(x.position);v(x.right);v(x.up);v(x.forward);};
        if(valid){obs.reads=obs.writes=1;camera(obs.base);REQUIRE(row>>obs.fov);}
        REQUIRE(row>>c.model);
        if(c.model){
            for(auto j:{&c.bind.root,&c.bind.spine,&c.bind.neck,&c.bind.head,&c.bind.left,&c.bind.right})v(*j);
            camera(c.spine);v(c.eye);v(c.neck);v(c.head);v(c.left);v(c.right);
            ++good;
        }
        REQUIRE((row>>std::ws).eof());
        REQUIRE(probe.record(L".\\",c.frame,qpc,obs,c.model?&c:nullptr));
        ++total;
    }
    REQUIRE(stream.eof() && good && probe.flush());
    std::cout<<"frames="<<total<<" rigid candidates="<<good<<"\n";
}
}
int main(int argc,char** argv)try{
    check();
    REQUIRE(argc==1 || argc==2);
    if(argc==2)replay(argv[1]);
    std::cout<<"seat probe OK\n";
    return 0;
}catch(const std::exception& e){ std::cerr<<e.what()<<"\n";return 1; }
