// CPU only. No hook, foreground, real input, runtime or GPU.
#include "training_view.hpp"
#include "ac_test_strafe.hpp"
#include "seat_hud_window.hpp"
#include <fstream>
#include <iostream>
#include <cstdlib>

using namespace ac6;
using namespace ac6::trainingview;
using namespace ac6::actest;
#define CHECK(x) do{if(!(x)){std::cerr<<"failure "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
static constexpr float vf=.7853982f;
static const Camera game{{-1,0,0},{0,.999848f,-.0174524f},{0,-.0174524f,-.999848f},{0,12.8f,27.1725f}};
static const Camera anchor{{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.323f}};

static void guards(){
    Trial t;
    NativeReceipt empty;
    for(unsigned k=1;k<=32;++k)
        CHECK(!t.update(k,3000+30*k,3000+30*k,8070,game,vf,anchor,true,false,true,&empty));
    auto command=t.update(33,4000,4000,8070,game,vf,anchor,true,false,true,&empty);
    CHECK(command && command->observeOnly && command->movingUntil==9000);
    auto late=*command;
    CHECK(!late.take(4081,game,vf));
    auto invalid=*command;
    invalid.movingUntil=0;
    CHECK(!invalid.allowed());
    auto mounted=command->take(4080,game,vf);
    CHECK(mounted && !command->take(4080,game,vf));
    NativeReceipt good{33,game,*mounted,vf};
    CHECK(t.nativeSpawn(game,vf,anchor,34,good));
    CHECK(!t.nativeSpawn(game,vf,anchor,34,empty));
    for(unsigned i=0;i<10;++i){
        auto trial=t;
        auto proof=good;
        auto read=game;
        auto seat=anchor;
        if(i==0)proof={};
        if(i==1)proof.source=32;
        if(i==2)proof.original.position.x+=.01f;
        if(i==3)proof.fov+=.0004f;
        if(i==4)proof.checkedSeat.position.x+=.02f;
        if(i==5)seat.position.x=28.01f;
        if(i==6)seat.position.x+=2.1f;
        if(i==7)read=anchor;
        CHECK(!trial.update(34,4080,4080,8070,read,vf,seat,i!=8,i==9,true,&proof));
        CHECK(trial.finished());
    }
    CHECK(t.update(34,4080,4080,8070,game,vf,anchor,true,false,true,&good));
    StrafeSeat gate;
    CHECK(gate.accept(4040,34,33,true));
    CHECK(!gate.accept(4060,35,0,false));
    CHECK(!gate.accept(4080,36,34,true));
    CHECK(!gate.accept(4100,37,36,false));
    StrafeSeat absent;
    CHECK(!absent.accept(5000,2,1,true));
}

static std::istream& pose(std::istream& in,Camera& c){
    for(Vec* v:{&c.right,&c.up,&c.forward,&c.position})in>>v->x>>v->y>>v->z;
    return in;
}
static void replay(const char* name){
    std::ifstream in(name);
    Trial trial;
    Strafe motion;
    StrafeSeat gate;
    SeatHudWindow timer(5900);
    unsigned frame,elapsed,prior,checks=0,sample=0;
    std::optional<Command> pending;
    while(in>>frame>>elapsed>>prior){
        Camera native{},seat{};
        CHECK(pose(pose(in,native),seat));
        const uint64_t now=100000+elapsed;
        NativeReceipt receipt;
        if(pending){
            CHECK(prior && pending->observeOnly);
            auto observed=pending->take(now,native,vf);
            CHECK(observed);
            receipt={pending->sourceFrame,native,*observed,vf};
            CHECK(receipt.confirmed(frame,native,vf,seat));
            ++checks;
        }else CHECK(!prior);
        CHECK(gate.accept(elapsed,frame,receipt.source,receipt.confirmed(frame,native,vf,seat)));
        bool spawn=trial.nativeSpawn(native,vf,seat,frame,receipt);
        pending=trial.update(frame,now,elapsed,8070,native,vf,seat,true,false,true,&receipt);
        CHECK(!trial.finished());
        motion.update(now,elapsed,frame,8070,true,spawn,native.position.x,seat.position.x);
        CHECK(!motion.closed);
        const int pulse=motion.read(now,true);
        CHECK(!pulse || (pulse==-1 && ((5000<=elapsed && elapsed<5140) ||
              (5600<=elapsed && elapsed<5950))) || (pulse==1 &&
              ((6800<=elapsed && elapsed<6940) || (7400<=elapsed && elapsed<7750))));
        // Tests only timing. No assumption that a trainer draw exists here.
        const auto action=timer.step(frame,now,elapsed,true,
            receipt.source && pending && motion.consumed==3);
        if(action==SeatHudWindow::Action::sample)sample=frame;
    }
    CHECK(in.eof() && checks>100 && sample && motion.consumed==15);
    motion.update(107950,7950,frame+1,8070,true,false,0,0);
    CHECK(motion.closed && !motion.read(107950,true));
    std::cout<<"replay "<<name<<" nativeChecks="<<checks<<" timerOnly="<<sample<<"\n";
}
int main(int argc,char** argv){
    guards();
    for(int i=1;i<argc;++i)replay(argv[i]);
    std::cout<<"PASS native-view proof and fail-closed cases\n";
}
