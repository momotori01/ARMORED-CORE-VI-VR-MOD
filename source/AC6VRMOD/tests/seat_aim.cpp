// Standalone SeatProbe comparison. Optional input is check_seat_probe.py's
// seat-input.txt. Output goes to stdout, never to the raw seat-probe.tsv.
#include "camera.hpp"
#include "core_training_pose.hpp"
#include "markers.hpp"
#include "midhook.h"
#include "log.h"
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace ervr {
void* MidHookInstall(void*,MidHookFn,void*){std::abort();}
void MidHookRemove(void*){std::abort();}
void Log(LogLevel,const char*,...){std::abort();}
}

namespace {
using namespace ac6;
#define CHECK_AIM(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
constexpr float rad=.01745329252f;
bool same(Vec a,Vec b,float tolerance=.00003f){
    Vec d=minus(a,b);
    return dot(d,d)<tolerance*tolerance;
}
Rot spin(Vec axis,float degrees){
    float t=degrees*rad*.5f;
    Vec a=scale(axis,std::sin(t));
    return {a.x,a.y,a.z,std::cos(t)};
}
Camera basis(float yaw,float pitch,float roll){
    auto axis=[&](Vec v){
        return rotate(spin({0,1,0},yaw),rotate(spin({-1,0,0},pitch),rotate(spin({0,0,1},roll),v)));
    };
    return {axis({1,0,0}),axis({0,1,0}),axis({0,0,1}),{5,10,-3}};
}
corepose::Candidate fixture(uint64_t k,Camera s){
    rig::Joints j{{0,7,0},{0,8,0},{0,9.6f,-.1f},{0,9.9f,-.2f},{-1.7f,9,-.25f},{1.7f,9,-.25f}};
    auto point=[&](Vec a){
        Vec d=minus(a,j.spine);
        return plus(s.position,s.fromXR({d.x,d.y,-d.z}));
    };
    return {k,8070,s,point({0,8.42f,-.06f}),point(j.neck),point(j.head),point(j.left),point(j.right),j};
}
Tracking views(XrTime t,Rot q,Vec lean={},bool cant=false){
    Tracking v{};
    v.time=t;v.aspect=16.f/9;
    for(int i=0;i<2;++i){
        v.eyes[i].pose={cant?spin({0,1,0},i?3.f:-3.f):q,
                        plus(lean,rotate(q,{i?.0335f:-.0335f,0,0}))};
        v.eyes[i].fov={i?-.72f:-.95f,i?.95f:.72f,.86f,-.78f};
    }
    return v;
}
void compare(const SeatReading& r,const Camera& game){
    CHECK_AIM(r.preview);
    const auto& p=*r.preview;
    auto equal=[](const Camera& a,const Camera& b){
        return same(a.position,b.position) && same(a.right,b.right) &&
               same(a.up,b.up) && same(a.forward,b.forward);
    };
    CHECK_AIM(equal(p.seat,r.seat) && equal(p.eyes[0],r.eyes[0]) && equal(p.eyes[1],r.eyes[1]));
    const auto d=p.aimDirection;
    CHECK_AIM(same(game.forward,p.seat.fromXR({d.x,d.y,-d.z}),.003f));
    CHECK_AIM(p.aim.has_value()==(d.z>.0001f));
    if(p.aim){
        auto point=fcsPoint(p.seat,10,*p.aim);
        CHECK_AIM(point);
        Vec v=minus(*point,p.seat.position);
        CHECK_AIM(same(scale(v,1/std::sqrt(dot(v,v))),game.forward,.003f));
    }
}
void check(){
    SeatProbe probe;
    Observed o{};
    o.fov=1.1f;o.reads=o.writes=1;
    uint64_t k=0;
    auto next=[&](Camera body,Tracking* t=nullptr){
        auto c=fixture(++k,body);
        auto r=probe.measure(k,10*k,o,&c,t);
        if(r){
            CHECK_AIM(same(r->seat.position,c.eye) && same(r->seat.forward,body.forward));
            if(r->preview) compare(*r,o.base);
        }
        return r;
    };
    for(float yaw:{-179.99f,0.f,179.99f})
    for(float roll:{-30.f,0.f,18.f,30.f})
    for(float pitch:{-65.f,-45.f,-44.99f,0.f,44.99f,45.f,65.f,90.f})
    for(float offset:{-90.f,0.f,90.f,180.f}){
        o.base=basis(yaw,pitch,0);
        auto body=basis(yaw+offset,12,roll);
        auto r=next(body);
        CHECK_AIM(r && r->preview && !r->xrTime);
        auto& p=*r->preview;
        CHECK_AIM(same(p.seat.up,body.up) && same(p.eyes[0].forward,body.forward));
        CHECK_AIM(same(minus(p.eyes[1].position,p.eyes[0].position),scale(body.right,.064f)));
    }
    for(float sign:{-1.f,1.f}){
        o.base=basis(0,sign*65,0);
        auto body=basis(0,sign*45,18);
        auto r=next(body);
        CHECK_AIM(r && r->preview && r->preview->aim);
        auto slope=*r->preview->aim;
        CHECK_AIM(std::abs(slope.x-sign*std::sin(18*rad)*std::tan(20*rad))<.00001f);
        CHECK_AIM(std::abs(slope.y-sign*std::cos(18*rad)*std::tan(20*rad))<.00001f);
        // The same command without any body motion leaves the full residual.
        auto flat=next(basis(0,0,0));
        CHECK_AIM(flat && flat->preview && flat->preview->aim &&
                  std::abs(flat->preview->aim->y-sign*std::tan(65*rad))<.00001f);
    }
    for(float yaw:{-90.f,90.f,180.f}){
        o.base=basis(0,0,0);
        auto r=next(basis(yaw,0,0));
        CHECK_AIM(r && r->preview && !r->preview->aim);
    }
    auto vertical=next(basis(90,90,0));
    CHECK_AIM(vertical && vertical->preview);
    // A Spine1-centred pose already includes translation. Apply only the
    // eye-minus-spine offset, then keep the seat fixed across camera cuts.
    auto posed=basis(122,-27,32);
    posed.position={-31,4,18};
    o.base=basis(122,-27,0);
    auto aligned=next(posed);
    CHECK_AIM(aligned && aligned->preview && same(aligned->preview->aimDirection,{0,0,1}));
    const Vec expected=plus(posed.position,posed.fromXR({0,.42f,.06f}));
    CHECK_AIM(same(aligned->seat.position,expected));
    o.base=basis(-20,56,-44);
    o.base.position={150,-70,10};
    auto cut=next(posed);
    CHECK_AIM(cut && cut->preview && same(cut->seat.position,expected));
    for(unsigned i=0;i<2;++i){
        CHECK_AIM(same(cut->eyes[i].position,aligned->eyes[i].position));
        CHECK_AIM(same(cut->eyes[i].forward,aligned->eyes[i].forward));
    }
    const Vec shift{4,2,-.7f};
    posed.position=plus(posed.position,shift);
    auto moved=next(posed);
    CHECK_AIM(moved && moved->preview && same(moved->seat.position,plus(expected,shift)));
    CHECK_AIM(same(moved->preview->aimDirection,cut->preview->aimDirection));
    for(int i=0;i<4;++i){
        auto saved=o;
        if(i==0) o.fov=NAN;
        if(i==1) o.drawn.emplace();
        if(i==2) o.reads=2;
        if(i==3) o.writes=0;
        auto r=next(basis(90,0,0));
        CHECK_AIM(r && !r->preview);
        o=saved;
    }
    ++k;
    auto stale=fixture(k-1,Camera{});
    CHECK_AIM(!probe.measure(k,10*k,o,&stale));
    o.base=basis(0,65,0);
    Camera body=basis(0,45,0);
    auto t=views(100,spin({1,0,0},0));
    auto neutral=next(body,&t);
    CHECK_AIM(neutral && neutral->preview && neutral->xrTime==100);
    t=views(101,spin({1,0,0},30));
    auto look=next(body,&t);
    CHECK_AIM(look && look->preview && look->xrTime==101);
    for(auto& eye:look->preview->eyes) CHECK_AIM(same(eye.forward,basis(0,75,0).forward));
    CHECK_AIM(same(look->preview->aimDirection,neutral->preview->aimDirection));
    o.base=basis(-85,0,0);
    body=basis(25,0,0);
    t=views(102,spin({0,-1,0},70),{.12f,0,0});
    auto turn=next(body,&t);
    CHECK_AIM(turn && turn->preview && same(turn->preview->eyes[1].forward,basis(95,0,0).forward));
    auto& p=*turn->preview;
    CHECK_AIM(!p.aim && same(scale(plus(p.eyes[0].position,p.eyes[1].position),.5f),
                   plus(p.seat.position,scale(p.seat.right,.12f))));
    CHECK_AIM(!next(body,&t));
    ++t.time;t.recenter=true;
    auto reset=next(body,&t);
    CHECK_AIM(reset && reset->preview && same(reset->preview->eyes[0].forward,body.forward));
    t=views(104,spin({0,1,0},0),{},true);t.recenter=true;
    auto pair=next(body,&t);
    CHECK_AIM(pair && pair->preview);
    auto& eyes=pair->preview->eyes;
    CHECK_AIM(!same(eyes[0].forward,eyes[1].forward));
    CHECK_AIM(same(minus(eyes[1].position,eyes[0].position),scale(body.right,.067f)));
    t.time++;t.eyes[1].pose.orientation.w=NAN;
    CHECK_AIM(!next(body,&t));
    CHECK_AIM(probe.flush());
}
void replay(const char* path){
    std::ifstream input(path);
    std::string line;
    SeatProbe probe;
    unsigned count=0,turned=0,behind=0;
    std::cout<<std::setprecision(9)<<"frame\tqpc\tmodel\taimRight\taimUp\taimForward\taimX\taimY";
    for(auto label:{"seat","left","right"}) for(auto vec:{"P","R","U","F"})
        for(char axis:{'X','Y','Z'}) std::cout<<'\t'<<label<<vec<<axis;
    std::cout<<'\n';
    while(std::getline(input,line)){
        std::istringstream row(line);
        corepose::Candidate c{};
        int64_t qpc;
        unsigned valid;
        Observed o{};
        CHECK_AIM(row>>c.frame>>qpc>>valid);
        auto v=[&](Vec& a){CHECK_AIM(row>>a.x>>a.y>>a.z);};
        auto camera=[&](Camera& a){v(a.position);v(a.right);v(a.up);v(a.forward);};
        if(valid){o.reads=o.writes=1;camera(o.base);CHECK_AIM(row>>o.fov);}
        CHECK_AIM(row>>c.model);
        if(c.model){
            for(auto a:{&c.bind.root,&c.bind.spine,&c.bind.neck,&c.bind.head,&c.bind.left,&c.bind.right}) v(*a);
            camera(c.spine);v(c.eye);v(c.neck);v(c.head);v(c.left);v(c.right);
        }
        CHECK_AIM((row>>std::ws).eof());
        auto r=probe.measure(c.frame,qpc,o,c.model?&c:nullptr);
        if(!c.model){CHECK_AIM(!r);continue;}
        CHECK_AIM(r && r->preview && r->frame==c.frame && r->qpc==qpc);
        auto& p=*r->preview;
        CHECK_AIM(same(c.eye,p.seat.position,.001f) && same(r->seat.position,p.seat.position));
        CHECK_AIM(same(plus(p.eyes[0].position,p.eyes[1].position),scale(p.seat.position,2),.0001f));
        CHECK_AIM(same(minus(p.eyes[1].position,p.eyes[0].position),scale(p.seat.right,.064f),.0001f));
        auto difference=[&](Vec f){
            Vec g=o.base.forward;
            return std::abs(std::atan2(f.x*g.z-f.z*g.x,f.x*g.x+f.z*g.z))/rad;
        };
        if(difference(r->seat.forward)>=60) ++turned;
        compare(*r,o.base);
        CHECK_AIM(same(c.spine.forward,p.seat.forward) && same(c.spine.up,p.seat.up));
        std::cout<<c.frame<<'\t'<<qpc<<'\t'<<c.model;
        for(float a:{p.aimDirection.x,p.aimDirection.y,p.aimDirection.z})std::cout<<'\t'<<a;
        if(p.aim) std::cout<<'\t'<<p.aim->x<<'\t'<<p.aim->y;
        else{++behind;std::cout<<"\t\t";}
        for(auto& a:{p.seat,p.eyes[0],p.eyes[1]})for(Vec x:{a.position,a.right,a.up,a.forward})
            std::cout<<'\t'<<x.x<<'\t'<<x.y<<'\t'<<x.z;
        std::cout<<'\n';
        ++count;
    }
    CHECK_AIM(input.eof() && count && std::cout);
    std::cerr<<"mock candidates="<<count<<" raw >=60 deg="<<turned<<" no forward slope="<<behind<<"\n";
}
}
int main(int argc,char** argv)try{
    CHECK_AIM(argc==1 || argc==2);
    check();
    if(argc==2)replay(argv[1]);
    std::cerr<<"seat aim OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
