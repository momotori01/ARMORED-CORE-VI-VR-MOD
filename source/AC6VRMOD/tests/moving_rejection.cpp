#include "training_view.hpp"
#include "seat_presentation.hpp"
#include <stdexcept>
#include <string>
#include <iostream>
using namespace ac6;
#define CHECK(x) do{if(!(x))throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)
void presentation(){
    SeatPresentation state;
    CHECK(state.flat(1,false,false,false,false,false)); // garage
    CHECK(!state.flat(2,true,true,false,false,false));
    CHECK(!state.needsMount());
    CHECK(!state.flat(3,true,true,true,true,true)); // confirmed seated pair
    CHECK(state.needsMount());
    CHECK(!state.flat(4,true,false,true,false,false)); // unsteady, permit still on
    CHECK(!state.flat(103,true,false,false,false,false));
    CHECK(state.flat(104,true,false,false,false,false)); // pause or garage transition
    CHECK(state.flat(105,true,true,false,false,false)); // rearmed, no fresh bind
    CHECK(!state.flat(106,true,true,true,false,true)); // left eye failed readback
    CHECK(!state.flat(107,true,true,true,true,true)); // current stereo or cinema
    CHECK(!state.flat(108,true,true,true,false,false)); // new loss
    CHECK(!state.flat(109,true,true,true,true,true)); // immediate recovery
    CHECK(!state.flat(250,true,true,true,false,false));
    CHECK(state.flat(350,true,true,true,false,false)); // sustained missing feed
    CHECK(!state.flat(351,true,true,true,true,true));
    CHECK(!state.flat(352,true,false,true,false,false));
    CHECK(state.flat(353,false,false,true,false,false)); // explicit F8 off, no delay
    CHECK(!state.needsMount());
    CHECK(!state.flat(354,true,true,true,true,true));
    CHECK(!state.flat(355,false,false,true,false,true)); // never use an overridden source
    CHECK(!state.needsMount());
    CHECK(state.flat(356,false,false,false,false,false));
    state={}; // device exit
    CHECK(!state.needsMount());
    MountedStep turn;
    const Vec first{.0012471544f,0,-.9999992f},next{.99613345f,0,-.0878529f};
    CHECK(turn.allow(11,first) && turn.allow(11,first));
    CHECK(!turn.allow(12,next) && !turn.allow(12,next));
    CHECK(!turn.allow(11,first) && !turn.allow(13,{}));
    CHECK(turn.allow(14,next));
    CHECK(!turn.allow(15,first) && !turn.allow(16,next)); // alternating outliers
    std::cout<<"PASS seat presentation gap, clean flat recovery, disarm, abrupt turn and duplicate tickets\n";
}
int main(){
    presentation();
    Camera native{{-1,0,0},{0,.9998477f,-.0174524f},{0,-.0174524f,-.9998477f},{0,12.8f,27.173f}};
    Camera seed{{-1,0,0},{0,1,0},{0,0,-1},{-.010f,7.260576f,.323f}};
    constexpr float fov=.7853982f;
    for(unsigned variant=0;variant<4;++variant){
        trainingview::Trial trial;
        for(unsigned i=0;i<32;++i){
            auto cmd=trial.update(10288+i,20000+i*30,3070+i*30,8070,native,fov,seed,true,false,true);
            CHECK(bool(cmd)==(i==31));
        }
        Camera last{{-.99143773f,0,-.13058013f},{0,1,0},{.13058013f,0,-.99143773f},
                    {-.0014323704f,7.2605762f,.30824447f}};
        CHECK(trial.update(10320,20970,4040,8070,seed,fov,last,true,true,true));
        Camera next{{.0073971413f,0,-.99997264f},{0,1,0},{.99997264f,0,.0073971413f},
                    {-.020880759f,7.2605762f,.062112607f}};
        if(variant==1)next=last;
        if(variant==2)next.position.x+=3.f,next.forward=last.forward,next.right=last.right;
        if(variant==3)next=last;
        auto cmd=trial.update(10321,variant==3?21071:21001,4071,8070,last,fov,next,true,true,true);
        if(variant==1){CHECK(cmd && !trial.finished() && !trial.rejection().reason);continue;}
        CHECK(!cmd && trial.finished());
        const auto& stop=trial.rejection();
        CHECK(stop.frame==10321 && stop.prior==10320 && stop.dt==(variant==3?101u:31u));
        CHECK(std::string_view(stop.reason)==(variant==0?"forward-step":variant==2?"position-step":"gap"));
        if(!variant)CHECK(std::abs(stop.forward-1.3242033f)<1.e-5f);
    }
    std::cout<<"AC TEST moving-seat rejection checks passed\n";
}
