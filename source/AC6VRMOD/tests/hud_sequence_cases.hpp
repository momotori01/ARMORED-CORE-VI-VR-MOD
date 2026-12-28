#pragma once
#include "../src/hud_sequence.hpp"
#include <chrono>
#include <cstring>
#include <iostream>
#include <vector>

namespace hud_checks {
using namespace ac6::hud;

inline bool empty(Observation o){return !o.fraction && !o.reticle;}

inline bool timeline(Frame frame){
    Sequence run;
    auto submit=[&](Stamp t,Screen screen){
        const Capture capture{t,frame};
        run.update(t,screen,{&capture,1});
        auto observed=run.current(t,Screen::battle);
        return observed.fraction && observed.reticle;
    };
    const Stamp first{1,50};
    if(!submit(first,Screen::battle) || !empty(run.current({1,51},Screen::battle)) ||
       !empty(run.current(first,Screen::menu))) return false;
    if(submit(first,Screen::battle) || !empty(run.current(first,Screen::battle))) return false;
    if(!submit({1,51},Screen::battle)) return false;
    run.update({1,52},Screen::battle,{});
    if(!empty(run.current({1,51},Screen::battle)) || !empty(run.current({1,52},Screen::battle))) return false;
    if(submit({1,53},Screen::unknown) || submit({1,54},Screen::cinematic) ||
       submit({1,55},Screen::menu) || submit({1,55},Screen::battle)) return false;
    // A new session may start on an earlier clock. Even a newer timestamp
    // from the old session must never be associated with this view.
    if(!submit({2,1},Screen::battle) || submit({1,80},Screen::battle) ||
       !empty(run.current({2,1},Screen::battle))) return false;
    return submit({2,2},Screen::battle);
}

// Keep the UI reference as background. Move only the FCS tile and simulate
// different bar lengths. The reference glyphs remain unchanged (no OCR).
inline int motion(Frame reference){
    if(reference.width!=1916 || reference.height!=1080 || !reference.valid()) return 20;
    using Clock=std::chrono::steady_clock;
    const auto stride=reference.pitch;
    std::vector<std::uint8_t> work(reference.rgba.size());
    Frame frame{work,stride,1916,1080};
    Sequence run;
    std::uint64_t epoch=1;
    Stamp previous{};
    for(int i=0;i<144;++i){
        std::memcpy(work.data(),reference.rgba.data(),work.size());
        auto at=[&](int x,int y){return work.data()+y*stride+x*4;};
        auto place=[&](int x,int y){
            for(int row=0;row<360;++row)
                std::memcpy(at(x-180,y-180+row),reference.rgba.data()+(462+row)*stride+1252*4,360*4);
        };
        int x=245+(i*379)%1400,y=235+(i*83)%386;
        for(int row=462;row<822;++row) std::memset(at(1252,row),0,360*4);
        place(x,y);
        const int phase=i%48;
        int remaining=phase<=25?100-3*phase:25+3*(phase-25);
        int end=130+(remaining*342+50)/100;
        for(int row=892;row<900;++row) std::memset(at(end,row),0,(473-end)*4);
        Screen screen=Screen::battle;
        bool ap=true,reticle=true;
        const char* event="ok";
        if(phase==19 || phase==22) ++epoch;
        Stamp pair{epoch,(i+1)*11111111LL};
        Capture input{pair,frame};
        std::size_t count=1;
        switch(phase){
        case 4: event="missing";count=0;break;
        case 7: event="duplicate";count=2;break;
        case 10: event="late";input.stamp=previous;break;
        case 13: event="future";++input.stamp.time;break;
        case 16: event="duplicate_pair";pair=previous;input.stamp=pair;break;
        case 19: case 20: event="menu";screen=Screen::menu;break;
        case 21: event="unknown";screen=Screen::unknown;break;
        case 22: event="previous_view";--input.stamp.epoch;break;
        case 25: event="cinema";screen=Screen::cinematic;break;
        case 28: event="empty_bar";ap=false;
            for(int j=892;j<900;++j) std::memset(at(129,j),0,(473-129)*4);
            break;
        case 31: event="hidden_arc";reticle=false;
            for(int j=y-5;j<y+150;++j) std::memset(at(x-180,j),0,180*4);
            break;
        case 34: event="two_sights";reticle=false;place(x>950?350:1510,445);break;
        case 37: event="bad_frame";input.pixels.pitch=1;break;
        case 40: event="flash";ap=reticle=false;std::memset(work.data(),255,work.size());break;
        case 43: event="wrong_clock";pair.time-=22222222LL;input.stamp=pair;break;
        default: break;
        }
        if(count!=1 || screen!=Screen::battle || input.stamp!=pair ||
           pair.time<=previous.time || !input.pixels.valid()) ap=reticle=false;
        const Capture sources[]={input,input};
        const auto start=Clock::now();
        run.update(pair,screen,{sources,count});
        const auto elapsed=std::chrono::duration<double,std::micro>(Clock::now()-start).count();
        auto result=run.current(pair,Screen::battle);
        const int px=result.reticle?int(std::lround(result.reticle->u*1916-.5)):-1;
        const int py=result.reticle?int(std::lround(result.reticle->v*1080-.5)):-1;
        if(ap!=bool(result.fraction) || reticle!=bool(result.reticle) ||
           (ap && std::abs(*result.fraction-remaining*.01f)>.005f) ||
           (reticle && (std::abs(px-x)>1 || std::abs(py-y)>1)) ||
           (previous!=pair && !empty(run.current(previous,Screen::battle)))){
            std::cerr<<"Frame "<<i<<" "<<event<<" AP "<<result.fraction.value_or(-1)
                     <<" center "<<px<<","<<py<<" expected "<<x<<","<<y<<"\n";
            return 21;
        }
        std::cout<<i<<' '<<event<<' '<<remaining<<' '<<result.fraction.value_or(-1)
                 <<' '<<x<<' '<<y<<' '<<px<<' '<<py<<' '<<elapsed<<'\n';
        previous=pair;
    }
    return 0;
}
} // namespace hud_checks
