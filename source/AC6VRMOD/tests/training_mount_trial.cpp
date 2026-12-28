#include "training_mount_trial.hpp"
#include <iostream>
#include <stdexcept>
#include <string>
using namespace ac6;
using namespace ac6::trainingview;
#define CHECK(x) do { if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x); }while(false)
namespace {
constexpr float fov=.7853982f;
constexpr Camera pad{{-1,0,0},{0,1,0},{0,0,-1},{-.01f,7.260576f,.323f}};
constexpr Camera game{{-1,0,0},{0,.999848f,-.0174524f},{0,-.0174524f,-.999848f},{0,12.8f,27.173f}};
MountFrame model(unsigned frame,bool same=true){
    MountFrame sample{{frame,61,2,8070},84,3,Evidence::unresolved,{}};
    if(same){
        sample.evidence=Evidence::same;
        auto& v=sample.measured.emplace();
        v.eye=mountTarget();v.lowerEye=v.eye.position;
        v.b4Eye=pad.position;v.pan={-.007f,8.655f,.223f};
    }
    return sample;
}
MountTrial acquire(){
    MountTrial trial;
    for(unsigned f=100;f<150;++f)
        CHECK(!trial.update(f,2500+(f-100)*30,2500+(f-100)*30,game,fov,pad,model(f,f%3==0),true,0));
    return trial;
}
void test(){
    CHECK(comparisonHeight(L"9100")==9100 && comparisonHeight(L"9150")==9150 &&
          comparisonHeight(L"9300")==9300 && comparisonHeight(L"9375")==9375 && comparisonHeight(L"9424")==9424);
    CHECK(!comparisonHeight(L"") && !comparisonHeight(L"9350") &&
          !comparisonHeight(L" 9150") && !comparisonHeight(L"9150.0"));
    for(unsigned h:{9100u,9150u,9300u,9375u,9424u}){
        MountTrial p;
        CHECK(p.heightMm()==9424 && !p.configureHeight(8999) && p.configureHeight(h));
        Camera original=game;
        original.position.z=27.19965f;
        const float dz=padShift(original.position.z);
        Camera translatedRoot=pad;
        translatedRoot.position.z+=dz;
        auto sample=[&](unsigned f){
            auto v=model(f);
            auto& b=*v.measured;
            b.eye.position.z+=dz;b.lowerEye=b.eye.position;b.pan.z+=dz;
            b.b4Eye=translatedRoot.position;
            return v;
        };
        for(unsigned i=0;i<50;++i){
            CHECK(!p.update(100+i,2500+i*30,2500+i*30,original,fov,translatedRoot,sample(100+i),true,0));
        }
        CHECK(!p.finished() && p.samples()==50 && !p.configureHeight(9424));
        auto cmd=p.update(150,4000,4000,original,fov,translatedRoot,sample(150),true,0);
        CHECK(cmd && cmd->allowed() && cmd->comparisonMm==h);
        CHECK(cmd->lowNativeZ==0 && cmd->movingUntil==0 && cmd->mountNativeZ==original.position.z);
        auto mixed=*cmd;
        mixed.lowNativeZ=original.position.z;
        CHECK(!mixed.allowed() && !mixed.take(4020,original,fov));
        mixed=*cmd;mixed.movingUntil=4500;
        CHECK(!mixed.allowed() && !mixed.take(4020,original,fov));
        mixed=*cmd;mixed.seat=translatedRoot;
        CHECK(!mixed.allowed());
        for(bool moving:{false,true}){
            Trial low;
            for(unsigned i=0;i<32;++i)
                CHECK(!low.update(i+1,3000+30*i,3000+30*i,8070,original,fov,translatedRoot,true,false,moving));
            auto initial=low.update(33,4000,4000,8070,original,fov,translatedRoot,true,false,moving);
            CHECK(initial && initial->allowed() && initial->lowNativeZ==original.position.z &&
                  initial->mountNativeZ==0 && initial->mountUntil==0 && initial->comparisonMm==referenceHeight);
            auto clash=*initial;clash.comparisonMm=9150;
            CHECK(!clash.allowed() && !clash.take(4020,original,fov));
            clash=*initial;clash.mountNativeZ=original.position.z;CHECK(!clash.allowed());
            clash=*initial;clash.seat=cmd->seat;CHECK(!clash.allowed());
            auto value=initial->take(4020,original,fov);
            CHECK(value && matches(*value,translatedRoot));
            auto following=low.update(34,4030,4030,8070,*value,fov,translatedRoot,true,true,moving);
            CHECK(following && following->allowed() && !following->mountUntil &&
                  following->lowNativeZ==(moving?0.f:original.position.z));
            clash=*following;clash.comparisonMm=9375;CHECK(!clash.allowed());
        }
        CHECK(std::abs(cmd->seat.position.y-h/1000.f)<.000001f &&
              std::abs(cmd->seat.position.z-(.343f+dz))<.000001f);
        auto bad=*cmd;bad.comparisonMm=9999;CHECK(!bad.allowed());
        bad=*cmd;bad.seat.position.y+=.01f;CHECK(!bad.allowed());
        auto applied=cmd->take(4020,original,fov);
        CHECK(applied && !cmd->take(4021,original,fov) && !p.restored(*applied,fov));
        auto clone=p;
        auto wrong=*applied;wrong.position.y-=.02f;
        CHECK(!clone.update(151,4030,4030,wrong,fov,translatedRoot,sample(151),true,150) && clone.finished());
        if(h!=9424){
            clone=p;auto fake=sample(151);fake.measured->eye=*applied;fake.measured->lowerEye=applied->position;
            CHECK(!clone.update(151,4030,4030,*applied,fov,translatedRoot,fake,true,150) && clone.finished());
        }
        auto next=p.update(151,4030,4030,*applied,fov,translatedRoot,sample(151),true,150);
        CHECK(next && next->allowed() && !next->take(4111,original,fov));
        CHECK(!p.update(152,9000,9000,*applied,fov,translatedRoot,sample(152),true,151));
        CHECK(p.finished() && p.restored(original,fov));
    }
    Camera offset=game;
    offset.position.z=27.19965f; // observed throughout 60328
    CHECK(!native(offset,fov));
    MountTrial fixed;
    CHECK(!fixed.update(99,2520,2520,game,fov,pad,{},false,0) && !fixed.anchorZ());
    for(unsigned f=100;f<150;++f)
        CHECK(!fixed.update(f,2550+(f-100)*29,2550+(f-100)*29,offset,fov,pad,model(f),true,0));
    CHECK(fixed.anchorZ()==offset.position.z && fixed.restored(offset,fov) && !fixed.restored(game,fov));
    Camera drift=offset;drift.position.z+=.0015f;
    auto lost=fixed;
    CHECK(!lost.update(150,4000,4000,drift,fov,pad,model(150),true,0) && lost.finished());
    auto cmd=fixed.update(150,4000,4000,offset,fov,pad,model(150),true,0);
    CHECK(cmd && cmd->allowed());
    const auto shiftedTarget=mountTarget(offset.position.z);
    CHECK(matches(cmd->seat,shiftedTarget) && !matches(cmd->seat,mountTarget()));
    auto wrongTarget=*cmd;
    wrongTarget.seat=mountTarget();
    CHECK(!wrongTarget.allowed());
    auto movedPad=pad;
    movedPad.position.z+=.036f; // outside fixed coordinates, inside translated pad
    MountTrial translated;
    auto projected=model(100);
    projected.measured->eye=shiftedTarget;
    projected.measured->lowerEye=shiftedTarget.position;
    projected.measured->pan.z+=padShift(offset.position.z);
    projected.measured->b4Eye=movedPad.position;
    CHECK(!translated.update(100,2610,2610,offset,fov,movedPad,projected,true,0));
    CHECK(!translated.finished() && translated.samples()==1);
    projected.key.frame=101;
    projected.measured->pan.z+=.036f;
    CHECK(!translated.update(101,2640,2640,offset,fov,movedPad,projected,true,0) && translated.finished());
    auto changedZ=*cmd, shifted=*cmd;
    CHECK(cmd->take(4015,offset,fov) && !changedZ.take(4015,game,fov) && !shifted.take(4015,drift,fov));
    for(unsigned i=0;i<5;++i){
        MountTrial reject;
        Camera bad=offset;
        if(i==0)bad.position.z=27.2035f;
        if(i==1)bad.position.z=27.142f;
        if(i==2)bad.position.x=.021f;
        if(i==3)bad.forward.y=.1f;
        CHECK(!reject.update(100,2700,2700,bad,i==4?1.f:fov,pad,model(100),true,0));
        CHECK(reject.finished() && !reject.anchorZ());
    }
    MountTrial slow;
    CHECK(!slow.update(99,2531,2531,game,fov,pad,{},false,0) && !slow.finished());
    for(unsigned f=100;f<150;++f)
        CHECK(!slow.update(f,2700+(f-100)*26,2700+(f-100)*26,game,fov,pad,model(f),true,0));
    CHECK(slow.update(150,4000,4000,game,fov,pad,model(150),true,0));
    CHECK(!slow.update(151,4030,4030,mountTarget(),fov,pad,model(151),false,150) && slow.finished());
    auto t=acquire();
    CHECK(!t.update(150,4000,4000,game,fov,pad,model(150,false),true,0));
    auto a=t.update(151,4030,4030,game,fov,pad,model(151),true,0);
    CHECK(a && a->mountUntil==4530 && !a->movingUntil);
    auto late=*a,wrong=*a,ambiguous=*a,changed=*a;
    CHECK(a->take(4040,game,fov) && !a->take(4041,game,fov));
    ambiguous.movingUntil=4300;
    changed.seat.position.y+=.01f;
    CHECK(!late.take(4111,game,fov) && !wrong.take(4031,pad,fov) &&
          !ambiguous.allowed() && !changed.allowed());
    for(unsigned i=0;i<13;++i){
        auto copy=t;
        auto sample=model(152);
        auto root=pad;
        if(i==0) sample.key.model=1010;
        if(i==1) ++sample.key.generation;
        if(i==2) ++sample.otherTicket;
        if(i==3) ++sample.key.ticket;
        if(i==4) sample.evidence=Evidence::invalid;
        if(i==5) sample.measured->eye.forward.y=.03f;
        if(i==6) root.position.x+=.01f;
        if(i==7) sample.measured->independentGap=.04f;
        if(i==8) sample.measured.reset();
        if(i==9) ++sample.key.frame;
        CHECK(!copy.update(152,4060,4060,mountTarget(),i==10?1.f:fov,root,sample,i!=11,i==12?0:151));
        CHECK(copy.finished() && !copy.update(153,4090,4090,game,fov,pad,model(153),true,0));
    }
    auto missing=t;
    for(unsigned i=1;i<5;++i){
        auto c=missing.update(151+i,4030+i*100,4030+i*100,mountTarget(),fov,pad,model(151+i,false),true,150+i);
        CHECK(c && c->mountUntil==4530 && missing.lastCheck()==4030);
    }
    CHECK(!missing.update(156,4530,4530,mountTarget(),fov,pad,model(156,false),true,155));
    CHECK(missing.finished());
    auto dropped=t;
    CHECK(dropped.update(152,4060,4060,game,fov,pad,model(152),true,151));
    CHECK(!dropped.update(153,4090,4090,game,fov,pad,model(153),true,152) && dropped.finished());
    unsigned f=152;
    for(unsigned ms=4060;ms<9000;ms+=30,++f){
        auto c=t.update(f,ms,ms,mountTarget(),fov,pad,model(f,f%4==0),true,f-1);
        CHECK(c && c->mountUntil<=9000 && c->take(ms+1,game,fov));
    }
    CHECK(!t.update(f,9000,9000,mountTarget(),fov,pad,model(f),true,f-1) && t.finished());
    MountTrial never;
    for(f=1;f<=270;++f)
        CHECK(!never.update(f,2500+f*25,2500+f*25,game,fov,pad,model(f,false),true,0));
}
}
int main()try{
    test();
    std::cout<<"PASS stationary gate, one-shot, unresolved, stop, restore and no-restart\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
