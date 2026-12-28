#include "seat_control.hpp"
#include <fstream>
#include <iomanip>
#include <iostream>
#include <stdexcept>
#include <string>

using namespace ac6;
using namespace ac6::seat_control;
using namespace ac6::seat_heading_review;
#define REQUIRE(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
namespace {
constexpr float deg=57.29577951f;
float yaw(const Camera& c){return std::atan2(c.forward.x,-c.forward.z)*deg;}
void invariants(Camera a,Camera b){
    REQUIRE(a.usable() && b.usable() && error(a.position,b.position)==0);
    REQUIRE(a.up.y==b.up.y && a.right.y==b.right.y && a.forward.y==b.forward.y);
}
void stereo(Camera c){
    Seat seat;
    for(int i=0;i<2;i++){
        Vec drift=i?Vec{.061f,.018f,-.03f}:Vec{};
        Rot q=i?Rot{0,std::sin(.22f),0,std::cos(.22f)}:Rot{0,0,0,1};
        XrView views[2]{};
        for(int e=0;e<2;e++){
            views[e].pose={q,plus(drift,rotate(q,{e?.032f:-.032f,0,0}))};
            views[e].fov=e?XrFovf{-.74f,.95f,.76f,-.93f}:XrFovf{-.96f,.735f,.77f,-.925f};
        }
        auto p=seat.locate(i+1,c,views,16.f/9);REQUIRE(p);
        auto l=p->eye[0].optical,r=p->eye[1].optical;
        REQUIRE(error(scale(plus(l.position,r.position),.5f),plus(c.position,c.fromXR(drift)))<.00001f);
        REQUIRE(std::abs(error(l.position,r.position)-.064f)<.00001f);
        REQUIRE(error(l.forward,r.forward)<.00001f && error(l.forward,c.fromXR(rotate(q,{0,0,-1})))<.00001f);
    }
}
Sample make(unsigned i){
    Sample s;
    s.frame=500+i;s.ms=3008+32*i;s.qpc=10000000+320000*i;
    s.raw={{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.323f}};
    s.fov=s.originalFov=.7853982f;
    s.original={{-1,0,0},{0,.9998477f,-.0174524f},{0,-.0174524f,-.9998477f},{0,12.8f,27.173f}};
    s.optical=s.original;
    if(i>=32){
        s.source=s.frame-1;s.sourceQpc=s.qpc-320000;s.frequency=10000000;
        s.writeQpc=s.qpc-2000;s.readQpc=s.qpc-1000;s.optical=s.raw;
    }
    return s;
}
void unit(){
    Camera c{{.8f,.48f,-.36f},{-.6f,.64f,-.48f},{0,.6f,.8f},{1,4,-3}};
    for(Vec v:{Vec{1,.7f,0},Vec{-.8f,-.1f,-.6f},Vec{.001f,0,-1}}){
        auto a=align(c,v);REQUIRE(a);invariants(c,*a);stereo(*a);
        REQUIRE(std::abs(yaw(*a)-deg*std::atan2(v.x,-v.z))<.001f);
    }
    REQUIRE(!align(c,{0,1,0}));
    for(auto mode:{Mode::Body,Mode::NativeYawProxy}){
        Replay warm(mode);
        for(unsigned i=0;i<=32;i++){
            auto r=warm.step(make(i));
            REQUIRE(!r.closed && r.next==(i>=31) && bool(r.comparison)==(i==32));
        }
        for(float angle:{81.f,81.1f,-81.f,-81.1f}){
            auto run=warm;auto s=make(33);
            s.raw=*align(s.raw,{std::sin(angle/deg),0,-std::cos(angle/deg)});
            auto r=run.step(s);
            REQUIRE(r.next==(std::abs(angle)<81.05f) && r.closed!=r.next);
        }
        for(int k=0;k<16;k++){
            auto run=warm;auto s=make(33);
            switch(k){
            case 0:s.raw=*align(s.raw,{.9932f,0,-.1163f});break;
            case 1:s.source--;break;
            case 2:s.sourceQpc--;break;
            case 3:s.readQpc=s.writeQpc-1;break;
            case 4:s.ms+=49;break;
            case 5:s.qpc+=600000;s.writeQpc+=600000;s.readQpc+=600000;break;
            case 6:s.valid=false;break;
            case 7:s.original=s.optical;break;
            case 8:s.raw.position.x+=2.1f;break;
            case 9:s.model=1010;break;
            case 10:s.optical.position.x+=.01f;break;
            case 11:s.raw.up.y=0;break;
            case 12:s.source=0;break;
            case 13:s.originalFov+=.04f;break;
            case 14:s.frame++;break;
            case 15:s.ms=9000;break;
            }
            auto a=run.step(s),b=run.step(make(34));
            REQUIRE(a.closed && b.closed && !a.next && !b.next && !a.comparison && !b.comparison);
        }
        auto a=make(33);a.raw=*align(a.raw,{.8f,0,-.6f});a.raw.position.x+=.3f;
        REQUIRE(warm.step(a).next);
        auto b=make(34);b.raw=b.optical=a.raw;
        b.original=*align(b.original,{.005f,0,-1});
        auto test=warm.step(b);REQUIRE(test.comparison);
        invariants(a.raw,*test.comparison);
        REQUIRE(std::abs(yaw(*test.comparison)-yaw(mode==Mode::Body?a.raw:b.original))<.001f);
    }
}
void read(std::istream& in,Vec& v){REQUIRE(in>>v.x>>v.y>>v.z);}
void read(std::istream& in,Camera& c){for(auto p:{&c.right,&c.up,&c.forward,&c.position})read(in,*p);}
void replay(std::string pid){
    std::ifstream in(pid+".dat");REQUIRE(in);
    std::ofstream out(pid+".tsv");REQUIRE(out);
    out<<"frame\tms\tsource\tnext\tclosed\tbodyX\tbodyYaw\topticalYaw\topticalY\toriginalYaw\tchord\tstepM\tproxyYaw\tsourceX\tobserved\tbodyInside\tproxyInside\n";
    out<<std::setprecision(9);
    Replay body,proxy(Mode::NativeYawProxy);
    unsigned reads=0,pairs=0,observed=0,base=0,alternative=0,firstClosed=0;
    Camera prev{};Sample s{};float lo=1e5f,hi=-1e5f,maxTurn=0;
    while(in>>s.frame){
        bool next,has;Vec target{};
        REQUIRE(in>>s.ms>>s.qpc>>s.source>>next);
        read(in,s.raw);read(in,s.optical);REQUIRE(in>>s.fov);
        if(s.source){
            REQUIRE(in>>s.sourceQpc>>s.writeQpc>>s.readQpc>>s.frequency);
            read(in,s.original);REQUIRE(in>>s.originalFov);reads++;
        }
        REQUIRE(in>>has);if(has)read(in,target);
        auto a=body.step(s),b=proxy.step(s);
        if(a.next!=next)std::cerr<<"F"<<s.frame<<" expected next="<<next<<" got "<<a.next<<"\n";
        REQUIRE(a.next==next && a.next==b.next && a.closed==b.closed && bool(a.comparison)==bool(b.comparison));
        if(a.closed && !firstClosed)firstClosed=unsigned(s.frame);
        float chord=error(s.raw.forward,prev.forward),distance=error(s.raw.position,prev.position);
        if(s.frame==10083 && pid=="19392"){
            REQUIRE(a.closed && !b.comparison && chord>1.3f && distance<2 && trainingview::groundSeat(s.raw));
            REQUIRE(trainingview::matches(s.optical,prev) && std::abs(yaw(s.raw)-yaw(prev)-83.32f)<.01f);
            std::cout<<"F10083 raw turn="<<yaw(s.raw)-yaw(prev)<<" chord="<<chord<<" step="<<distance
                     <<" readback yaw="<<yaw(s.optical)<<" source="<<s.source<<"\n";
        }
        if(s.frame==10084 && pid=="19392")REQUIRE(!s.source && a.closed && trainingview::groundNative(s.optical,s.fov,s.raw));
        out<<s.frame<<'\t'<<s.ms<<'\t'<<s.source<<'\t'<<next<<'\t'<<a.closed<<'\t'<<s.raw.position.x
           <<'\t'<<yaw(s.raw)<<'\t'<<yaw(s.optical)<<'\t'<<s.optical.position.y<<'\t';
        if(s.source)out<<yaw(s.original);
        out<<'\t';
        if(s.source)out<<chord<<'\t'<<distance;else out<<'\t';
        out<<'\t';
        if(b.comparison){
            const auto& x=*a.comparison;const auto& y=*b.comparison;
            REQUIRE(s.source && a.next && !a.closed && trainingview::matches(x,s.optical));
            invariants(prev,y);stereo(y);stereo(x);
            REQUIRE(std::abs(yaw(y)-yaw(s.original))<.0001f);
            lo=std::min(lo,y.position.x);hi=std::max(hi,y.position.x);
            maxTurn=std::max(maxTurn,std::abs(yaw(x)-yaw(y)));
            pairs++;
            out<<yaw(y)<<'\t'<<y.position.x<<'\t'<<has<<'\t';
            if(has){
                bool i=inside(project(x,target,s.fov,16.f/9)),j=inside(project(y,target,s.fov,16.f/9));
                if(pid=="53260" && s.frame==9708)REQUIRE(!i && j);
                observed++;base+=i;alternative+=j;out<<i<<'\t'<<j;
            }else out<<'\t';
        }else out<<"\t\t\t\t";
        out<<'\n';prev=s.raw;
    }
    REQUIRE(in.eof() && out && (pid=="19392"?(firstClosed==10083 && reads==35 && pairs==34):
            (firstClosed==9851 && reads==182 && pairs==182)));
    REQUIRE(pid=="19392"?(observed==34 && base==34 && alternative==34):
             (observed==40 && base==39 && alternative==40 && hi-lo>11.9f));
    std::cout<<pid<<" reads="<<reads<<" acceptedPairs="<<pairs<<" firstClosed="<<firstClosed
             <<" acceptedX=["<<lo<<","<<hi<<"] maxYawDiff="<<maxTurn<<" observed1010="<<observed
             <<" inside body/proxy="<<base<<"/"<<alternative<<"\n";
}
}
int main(int argc,char** argv)try{
    unit();if(argc==2 && std::string(argv[1])=="--replay"){replay("19392");replay("53260");}
    std::cout<<"PASS offline raw gate and native yaw proxy\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
