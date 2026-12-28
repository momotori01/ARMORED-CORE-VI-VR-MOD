// CPU only. Optional replay contains scalar observations, not HUD images.
#include "seat_hud_turn.hpp"
#include <fstream>
#include <iostream>
#include <sstream>
#include <cstdlib>

using namespace ac6;
using namespace ac6::actest;
using namespace ac6::actest::turn;
using A=SeatHudWindow::Action;
#define CHECK(x) do{if(!(x)){std::cerr<<"seat turn line "<<__LINE__<<" failed "<<#x<<"\n";std::exit(2);}}while(false)
static Camera pose(float degrees){
    float a=degrees*.01745329252f;
    return {{-std::cos(a),0,-std::sin(a)},{0,1,0},{std::sin(a),0,-std::cos(a)},{0,7.260576f,.31f}};
}
struct TestRow {
    unsigned sample=10,frame=110,model=8070;
    const char* lod="full";
    uint64_t generation=61,ticket=2;
    bool paired=true,ok=true;
    struct {int64_t b4Bind=10910,b5Bind=10912;} reads;
    struct {int64_t qpc=10990;uint64_t serial=500;} submit;
    bool valid()const{return ok;}
};
static Evidence pairAt(unsigned n){
    return {n,n-100,{61,2,n*2,100*n-70,100*n-10},{84,3,n*2+1,100*n-80,100*n-9}};
}
static Window ready(){
    Window w;w.selected=true;
    CHECK(w.step(108,10800,5020,true,true,107,pose(0),{pose(.02f),true},pairAt(108))==A::wait);
    CHECK(w.step(109,10900,5040,true,true,108,pose(.02f),{pose(.05f),true},pairAt(109))==A::wait);
    return w;
}
static Window arm(){
    auto w=ready();
    CHECK(w.step(110,11000,5060,true,true,109,pose(.05f),{pose(45),true},pairAt(110))==A::arm);
    CHECK(w.armed());
    return w;
}
static void negative(unsigned which){
    auto w=arm();
    unsigned core=111,source=110,ms=5080;
    int64_t clock=11100;
    auto rows=pairAt(111);
    auto eye=pose(45),next=pose(75);
    bool qualified=true,seated=true,timed=true;
    switch(which){
    case 0:rows={};break;
    case 1:rows=pairAt(110);break;
    case 2:rows.trainer.ticket=33;break;
    case 3:rows.player.generation++;break;
    case 4:rows.player.first=11000;break;
    case 5:rows.trainer.submit=11101;break;
    case 6:rows.trainer.serial=221;break;
    case 7:rows.sample++;break;
    case 8:source=109;break;
    case 9:clock=11000;break;
    case 10:core=112;break;
    case 11:ms=5050;break;
    case 12:ms=5161;break;
    case 13:ms=9000;break;
    case 14:qualified=false;break;
    case 15:seated=false;break;
    case 16:timed=false;break;
    case 17:eye=pose(.05f);break;
    case 18:eye=pose(-45);break;
    case 19:eye.position.x+=.01f;break;
    case 20:eye.up.y=NAN;break;
    case 21:next.position.y=0;break;
    }
    CHECK(w.step(core,clock,ms,qualified,seated,source,eye,{next,timed},rows)==A::reject);
    CHECK(!w.armed() && w.step(112,11200,5110,true,true,111,pose(75),{pose(15),true},pairAt(112))==A::reject);
}
static void replay(const char* path){
    std::ifstream in(path);
    CHECK(in);
    Window w;w.selected=true;
    std::string line;
    unsigned arms=0,samples=0;
    while(std::getline(in,line)){
        std::istringstream r(line);
        uint64_t elapsed,source; unsigned core; int64_t qpc;
        Camera read{},next{};
        CHECK(r>>core>>qpc>>elapsed>>source);
        for(auto* c:{&read,&next})for(auto p:{&c->right,&c->up,&c->forward,&c->position})
            CHECK(r>>p->x>>p->y>>p->z);
        Evidence rows{};
        CHECK(r>>rows.frame>>rows.sample);
        for(auto* a:{&rows.player,&rows.trainer})CHECK(r>>a->generation>>a->ticket>>a->serial>>a->first>>a->submit);
        CHECK((r>>std::ws).eof());
        auto action=w.step(core,qpc,elapsed,true,true,source,read,{next,true},rows);
        if(action==A::arm || action==A::sample){
            std::cout<<w.reason<<" frame="<<core<<" elapsed="<<elapsed<<" qpc="<<qpc<<"\n";
            if(action==A::arm){CHECK(core==10038);++arms;}
            else{CHECK(core==10039);++samples;}
        }
        CHECK(action!=A::reject);
    }
    CHECK(arms==1 && samples==1);
}
int main(int argc,char** argv){
    CHECK(Window::option(L"1",1,0,true,true));
    CHECK(!Window::option(L"01",2,0,true,true) && !Window::option(L"0",1,0,true,true));
    CHECK(!Window::option(L"1",1,4,true,true) && !Window::option(L"1",1,0,false,true));
    CHECK(!Window::option(L"1",1,0,true,false));
    TestRow rows[2]{};
    rows[1].model=1010;rows[1].lod="medium";rows[1].ticket=3;rows[1].submit.serial=501;
    CHECK(proof(rows,2).pair(110,10900,11000));
    std::swap(rows[0],rows[1]);
    CHECK(proof(rows,2).pair(110,10900,11000));
    CHECK(!proof(rows,1).frame);
    for(unsigned i=0;i<6;++i){
        auto r=rows[1];
        if(i==0)rows[1].ok=false;
        if(i==1)rows[1].paired=false;
        if(i==2)rows[1].sample++;
        if(i==3)rows[1].frame++;
        if(i==4)rows[1]=rows[0];
        if(i==5)rows[1].lod="low";
        CHECK(!proof(rows,2).frame);rows[1]=r;
    }
    auto w=arm();
    CHECK(w.step(111,11100,5080,true,true,110,pose(45),{pose(75),true},pairAt(111))==A::sample);
    CHECK(w.step(112,11200,5100,true,true,111,pose(75),{pose(15),true},pairAt(112))==A::drain);
    for(unsigned i=0;i<22;++i)negative(i);
    w=ready();
    CHECK(w.step(110,11000,5060,true,true,109,pose(.05f),{pose(-45),true},pairAt(110))==A::arm);
    w=ready();
    CHECK(w.step(110,11000,5060,true,true,109,pose(.05f),{pose(45),true},{})==A::reject);
    CHECK(std::string_view(w.reason)=="arm-pair");
    w=ready();
    CHECK(w.step(110,11000,9000,true,false,0,{},{},{})==A::reject);
    CHECK(std::string_view(w.reason)=="no-turn");
    SeatHudWindow timed(8300);
    CHECK(timed.step(200,20000,8300,true,true)==A::arm);
    CHECK(timed.step(201,20100,8328,true,true)==A::sample);
    if(argc==2)replay(argv[1]);
    std::cout<<"PASS turn gate, pair clocks, fail-closed, unchanged timer\n";
}
