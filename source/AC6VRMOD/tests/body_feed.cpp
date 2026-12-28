#include "body_feed.hpp"
#include "camera_filter.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>
using namespace ac6;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
using Rigs=std::map<unsigned,rig::Joints>;
Rigs readRigs(const char* path){
    Rigs rigs;
    std::ifstream input(path);
    std::string line;
    while(std::getline(input,line)){
        std::istringstream row(line);
        unsigned id;
        rig::Joints j{};
        REQUIRE(row>>id);
        for(auto p:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right})
            REQUIRE(row>>p->x>>p->y>>p->z);
        REQUIRE((row>>std::ws).eof() && rig::place(id,j) && rigs.emplace(id,j).second);
    }
    REQUIRE(input.eof() && rigs.size()>=2);
    return rigs;
}
struct Fixture {
    TorsoFrame p;
    TorsoConfirmation c;
    Fixture(unsigned model,const rig::Joints& j,uint64_t tick=100,uint64_t actor=33,uint64_t generation=7){
        Camera spine{};
        spine.position=j.spine;
        p={tick,actor,actor,model,1,spine,j.neck,j.head,j.left,j.right};
        TorsoStamp s{generation,15,tick,actor,model};
        c={s,s,s,s,generation,model,1,j,j.left,j.right};
    }
};
void reject(const Fixture& a,const rig::Joints& j){
    BodyFeed f;
    f.open(100);
    REQUIRE(!(f.confirm(a.c) && f.submitConfirmed(a.p,j)));
    REQUIRE(!f.seal() && !f.ticket() && !f.source(0).actor);
}
void verify(unsigned model,const rig::Joints& j){
    Fixture a(model,j);
    BodyFeed f;
    f.open(0);
    REQUIRE(!f.confirm(a.c) && !f.submitConfirmed(a.p,j) && !f.seal());
    f.open(100);
    REQUIRE(!f.submitConfirmed(a.p,j) && !f.seal());
    f.open(100);
    REQUIRE(f.confirm(a.c) && f.submitConfirmed(a.p,j));
    REQUIRE(!f.submitConfirmed(a.p,j) && !f.seal());
    f.open(100);
    REQUIRE(f.confirm(a.c) && f.submitConfirmed(a.p,j));
    REQUIRE(!f.confirm(a.c) && !f.seal());
    f.open(100);
    REQUIRE(f.confirm(a.c) && f.submitConfirmed(a.p,j));
    auto body=f.seal();
    REQUIRE(body && body->locate(100,1) && !body->locate(101,1));
    REQUIRE(!f.confirm(a.c) && !f.submitConfirmed(a.p,j));
    f.open(101);
    Fixture b(model,j,101);
    REQUIRE(!f.confirm(a.c) && !f.submitConfirmed(b.p,j) && !f.seal());
    for(int n=0;n<20;++n){
        auto bad=a;
        switch(n){
        case 0:bad.c.unique=0;break;
        case 1:bad.c.local.actor=0;break;
        case 2:bad.c.local.actor++;break;
        case 3:bad.c.left.actor++;break;
        case 4:bad.c.right.actor++;break;
        case 5:bad.c.left.update--;break;
        case 6:bad.c.right.update++;break;
        case 7:bad.c.left.tick--;break;
        case 8:bad.c.right.tick++;break;
        case 9:bad.c.torso.generation--;break;
        case 10:bad.c.bindGeneration--;break;
        case 11:bad.p.tick--;break;
        case 12:bad.p.localActor++;break;
        case 13:bad.p.actor++;break;
        case 14:bad.p.units=2;break;
        case 15:bad.p.left.x+=.001f;break;
        case 16:bad.p.right.y+=.001f;break;
        case 17:std::swap(bad.c.leftPoint,bad.c.rightPoint);break;
        case 18:bad.c.torso.tick--;break;
        case 19:bad.c.unique=2;break;
        }
        reject(bad,j);
    }
}
void ownerChange(unsigned id,const rig::Joints& j){
    CameraFilter filter;
    MountSource last{};
    BodyFeed f;
    for(int i=0;i<5;++i){
        XrTime t=1000000000LL+11111111LL*i;
        Fixture a(id,j,t,i<2?33:48,i<4?7:8);
        f.open(t);
        REQUIRE(f.confirm(a.c) && f.submitConfirmed(a.p,j));
        auto body=f.seal();
        REQUIRE(body);
        auto source=f.source(body->model);
        const bool reset=source!=last;
        REQUIRE(reset==(i%2==0));
        if(reset) filter.reset();
        last=source;
        auto base=body->locate(t,1);
        REQUIRE(base);
        base->position.x+=.01f*i;
        auto out=filter.apply(t,*base,true);
        REQUIRE((std::abs(out.position.x-base->position.x)<.00001f)==reset);
    }
    f.open(0);
    REQUIRE(!f.seal() && f.source(0)==MountSource{});
}
}
int main(int argc,char** argv)try{
    REQUIRE(argc<=2);
    rig::Joints j{{0,7,0},{0,8,0},{0,9.6f,-.1f},{0,9.9f,-.2f},{-1.7f,9,-.25f},{1.7f,9,-.25f}};
    auto twin=j;
    twin.head.x=.000001f;
    auto rigs=argc==2?readRigs(argv[1]):Rigs{{1010,j},{1011,twin}};
    unsigned combinations=0;
    for(auto& [id,bind]:rigs){
        verify(id,bind);
        ownerChange(id,bind);
        for(auto& [other,wrong]:rigs)if(id!=other){
            ++combinations;
            Fixture a(id,bind);
            auto b=a;b.c.left.model=other;reject(b,bind);
            b=a;b.c.right.model=other;reject(b,bind);
            b=a;b.c.bindModel=other;reject(b,bind);
            b=a;b.c.torso.model=other;reject(b,bind);
            b=a;b.p.model=other;reject(b,bind);
            // If all six points are bit-identical, only the source ID distinguishes them.
            if(std::memcmp(&bind,&wrong,sizeof(bind))!=0) reject(a,wrong);
        }
    }
    std::cout<<"rigs="<<rigs.size()<<" ordered pairs="<<combinations<<" owner and generation transitions OK\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<"\n";return 1;}
