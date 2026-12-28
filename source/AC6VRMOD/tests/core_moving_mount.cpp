#ifdef NDEBUG
#undef NDEBUG
#endif
#include "core_moving_mount.hpp"
#include "moving_mount_trace.hpp"
#include <iostream>
#include <fstream>
#include <iomanip>
#include <cassert>
using namespace ac6;
using namespace ac6::movingmount;
static_assert(!Overlay::ownerKnown && Overlay::hypothesisOnly);
struct Fix {
    Window w{};
    coreactors::Frame draws{};
    receipt::Sample early{};
    corepose::Candidate c{};
    uint64_t generation{};
    bool paired=true;
    Check test()const {return inspect(w,draws,paired,c,generation,early);}
};
void rejectCases(const Fix& src){
    unsigned count=0;
    auto fail=[&](auto mutate){
        auto f=src;mutate(f);auto x=f.test();
        assert(!x.overlay && x.reason!=Reject::ok);++count;
    };
    fail([](auto& f){f.w.operation=false;});
    fail([](auto& f){++f.w.frame;});
    fail([](auto& f){--f.w.previousFrame;});
    fail([](auto& f){++f.w.hz;});
    fail([](auto& f){f.w.previous=f.w.present;});
    fail([](auto& f){f.w.consume=f.w.present-1;});
    fail([](auto& f){f.w.consume+=f.w.hz;});
    fail([](auto& f){f.draws.rows[0].timing.b5Bind=f.w.previous;});
    fail([](auto& f){f.draws.rows[2].timing.b4End=f.w.present;});
    fail([](auto& f){++f.draws.rows[0].submission.serial;});
    fail([](auto& f){f.early.mountReady=f.w.present;});
    fail([](auto& f){f.early.finalSeat=false;});
    fail([](auto& f){f.early.finalStock=false;});
    fail([](auto& f){f.early.pair.player.sameRefs=false;});
    fail([](auto& f){++f.early.pair.trainer.ticket;});
    fail([](auto& f){f.early.seat.eye.x+=1;});
    fail([](auto& f){++f.generation;});
    fail([](auto& f){f.c.spine.right=scale(f.c.spine.right,-1);f.early.seat=f.c;});
    fail([](auto& f){f.c.left.z+=.001f;f.early.seat=f.c;});
    fail([](auto& f){f.c.eye.x+=.001f;f.early.seat=f.c;});
    fail([](auto& f){f.c.frame--;f.early.seat=f.c;});
    fail([](auto& f){f.paired=false;});
    fail([](auto& f){f.draws.rejected=true;});
    fail([](auto& f){f.draws.rows[0].stale=true;});
    fail([](auto& f){f.draws.rows[0].ambiguous=true;});
    fail([](auto& f){f.draws.rows[3].ticket++;});
    auto proof=[&](auto edit){
        fail([&](Fix& f){
            auto& p=f.draws.rows[0].hypothesis;
            auto q=std::make_shared<corecompare::Result>(*p);edit(*q);
            p=q;
        });
    };
    proof([](auto& p){p.pose.slots[1].index=11;});
    proof([](auto& p){p.pose.slots[1].pose.right.x+=1;});
    proof([](auto& p){p.pose.slots[1].pose.up.y=-1;});
    proof([](auto& p){p.pose.slots[2].pose.position.y+=.02f;});
    proof([](auto& p){p.tested=25;});
    proof([](auto& p){p.state="other-unresolved";});
    auto f=src;
    auto p=std::make_shared<corecompare::Result>(*f.draws.rows[0].hypothesis);
    p->state="other-unresolved";f.draws.rows[0].hypothesis=p;f.early.pair.player.sameRefs=false;
    assert(f.test().reason==Reject::selector && !f.test().overlay && src.test().overlay);
    std::cout<<"rejected "<<count+1<<" mutated fixtures\n";
}
void synthetic(const char* out=nullptr){
    Fix f;
    auto hz=actortiming::frequency();
    assert(hz>100000);
    auto build=[&](int64_t tick){
        f.w={44,43,tick-hz/40,tick,tick,hz,true};
        rig::Joints j{{0,5.84f,0},{0,6.06f,0},{0,7.83f,-.2f},{0,7.91f,-.18f},
                      {-1.73f,7.64f,-.50f},{1.73f,7.64f,-.50f}};
        for(unsigned i:{0,2}){
            auto& e=f.draws.rows[i];e.world.emplace();e.generation=i?83:61;e.ticket=i?3:2;
            e.main=e.other=e.valid=i?2:4;e.gbuffer=1;
            e.world->position=i?Vec{0,0,-164.488f}:Vec{2,0,.16f};
            e.submission={tick-80+i,11+i};
            e.timing={tick-140,tick-130,tick-120,tick-140,tick-110,tick-105};
            auto p=std::make_shared<corecompare::Result>();
            p->state=i?"other-unresolved":"same-references";
            p->tested=i?7:26;p->pose.matches=i?8:15;p->pose.ticket=e.ticket;p->pose.world=e.world;
            for(unsigned k=i?3:0;k<4;++k){
                auto& slot=p->pose.slots[k];slot.state="rigid";slot.index=corebones::wanted[k];
                slot.pose={{0,0,1},{0,1,0},{-1,0,0},{3,2.16f,4}};
            }
            e.hypothesis=p;
        }
        auto& b=f.draws.rows[2];auto& d=f.draws.rows[3];
        d.world=b.world;d.generation=b.generation;d.ticket=b.ticket;d.main=d.valid=d.other=1;
        f.generation=61;
        corepose::Frame draft;draft.begin(44);
        draft.observe(44,61,303728,44,0,82758,1,0,true,f.draws.rows[0].world);
        draft.observe(44,61,1665808,36,832656,240,1,0,false,{});
        auto c=draft.finish(44,8070,8070,j);assert(c);f.c=*c;
        auto& s=f.early;s.seat=f.c;s.stock=s.finalSeat=s.finalStock=true;
        s.generation=f.generation;s.seatSerial=11;s.pairSerial=13;s.pair=receipt::identify(f.draws);
        s.begin=tick-70;s.seatReady=tick-60;s.pairReady=tick-50;s.mountReady=tick-40;
    };
    build(2*hz);
    auto r=f.test();
    assert(r.overlay && std::abs(r.overlay->eye.position.x-2.84f)<.0001f &&
           std::abs(r.overlay->eye.position.y-9.42f)<.0001f &&
           r.overlay->eye.position.z==4 && r.overlay->eye.forward.x==1.f);
    rejectCases(f);
    f.w.consume=f.draws.rows[0].timing.b4End+hz*8/1000;
    assert(f.test().overlay);++f.w.consume;assert(f.test().reason==Reject::stale);
    unsigned calls=0;
    auto sink=[&](const Overlay&){++calls;};
    build(actortiming::now()-hz);
    assert(renderNow(f.w,f.draws,true,f.c,f.generation,f.early,sink)==Reject::stale);
    assert(calls==0);
    using namespace ac6::movingtrace;
    Cursor clock{};
    auto tick=f.w.present;
    assert(!clock.advance(false,true,true,42,tick).window.operation);
    assert(!clock.advance(true,true,false,43,tick-hz/40).window.operation);
    clock.pending={44,f.early.mountReady,r.overlay->eye};
    auto interval=clock.advance(true,true,true,44,tick);
    assert(interval.window.previousFrame==43 && interval.window.previous==tick-hz/40);
    assert(!clock.pending.frame && !clock.advance(true,false,false,45,tick+1).window.operation);
    assert(!clock.previousFrame && !clock.previousQpc);
    auto run=[&](){return measure(interval,f.draws,true,&f.c,f.generation,f.early);};
    assert(std::string_view(run().status)=="stale");
    assert(!measure(interval,f.draws,true,nullptr,0,f.early).overlay);
    auto fresh=[&](int bad){
        for(int tries=0;tries<5;++tries){
            build(actortiming::now());
            interval={f.w,{44,f.early.mountReady,r.overlay->eye}};
            if(bad==1)--interval.early.frame;
            if(bad==2)++interval.early.ready;
            if(bad==3)interval.early.eye.up.z+=.001f;
            if(bad==4)++interval.window.previousFrame;
            if(bad==5)f.early.seat.eye.y+=.1f;
            auto hit=run();
            if(std::string_view(hit.status)=="stale")continue;
            if(!bad)assert(hit.overlay && hit.sameSeat && hit.sameEye);
            else assert(!hit.overlay && !hit.sameEye);
            if(bad>=1 && bad<=3)assert(std::string_view(hit.status)=="early-mismatch");
            if(bad==4)assert(std::string_view(hit.status)=="window");
            if(bad==5)assert(!hit.sameSeat);
            if(out)record(std::filesystem::path(out).wstring(),interval,1+bad,f.draws,true,&f.c,f.generation,f.early);
            return;
        }
        assert(false);
    };
    for(int bad=0;bad<=5;++bad)fresh(bad);
    std::cout<<"PASS synthetic world pose, rotation, 8 ms cutoff and stale sink\n";
}
int main(int argc,char** argv){
    if(argc==1){synthetic();return 0;}
    if(argc==2){synthetic(argv[1]);return 0;}
    assert(argc==3);
    std::ifstream in(argv[1]);std::ofstream out(argv[2]);assert(in && out);
    auto vec=[&](Vec& p){in>>p.x>>p.y>>p.z;};
    auto mat=[&](Camera& m){vec(m.position);vec(m.right);vec(m.up);vec(m.forward);};
    rig::Joints j{};
    for(auto v:{&j.root,&j.spine,&j.neck,&j.head,&j.left,&j.right})vec(*v);
    uint64_t frame;unsigned total=0,accepted=0;
    out<<std::setprecision(10);
    while(in>>frame){
        Fix f;auto& s=f.early;
        auto& w=f.w;w.operation=true;w.frame=frame;w.previousFrame=frame-1;
        in>>w.previous>>w.present>>w.consume>>w.hz;
        in>>s.begin>>s.seatReady>>s.seatSerial>>s.generation>>s.pairReady>>s.pairSerial>>s.mountReady;
        s.finalSeat=s.finalStock=s.stock=true; // reconstructed only from finalMountMatch=1
        for(auto i:{0,2}){
            auto& actor=i?s.pair.trainer:s.pair.player;
            in>>actor.generation>>actor.ticket>>actor.serial>>actor.sameRefs;
            auto& e=f.draws.rows[i];auto& r=e.timing;
            in>>e.generation>>e.ticket>>e.submission.serial>>e.submission.qpc;
            in>>r.b4Bind>>r.b4Begin>>r.b4End>>r.b5Bind>>r.b5Begin>>r.b5End;
            mat(e.world.emplace());e.main=e.valid=e.other=i?2:4;e.gbuffer=1;
            auto p=std::make_shared<corecompare::Result>();
            p->state=actor.sameRefs?"same-references":"other-unresolved";
            p->tested=i?7:26;p->pose.matches=i?8:15;p->pose.ticket=e.ticket;p->pose.world=e.world;
            for(unsigned k=i?3:0;k<4;++k){
                auto& slot=p->pose.slots[k];slot.state="rigid";in>>slot.index;mat(slot.pose);
            }
            e.hypothesis=p;
        }
        auto& trainer=f.draws.rows[2];auto& low=f.draws.rows[3];
        low.world=trainer.world;low.generation=trainer.generation;low.ticket=trainer.ticket;
        in>>low.main;low.other=low.valid=low.main;
        const auto& self=f.draws.rows[0];f.generation=self.generation;
        corepose::Frame draw;draw.begin(frame);
        draw.observe(frame,f.generation,303728,44,0,82758,1,0,true,self.world);
        draw.observe(frame,f.generation,1665808,36,832656,240,1,0,false,{});
        const auto body=draw.finish(frame,8070,8070,j);assert(body);
        f.c=*body;mat(f.c.spine);f.c.eye=f.c.spine.position;f.c.spine.position=body->spine.position;
        s.seat=f.c;
        assert(in);
        auto result=f.test();
        out<<frame<<" "<<int(result.reason);
        if(auto& o=result.overlay){
            assert(o->key.frame==frame && o->pair==s.pair && o->present==w.present && o->consume==w.consume);
            auto emit=[&](Vec p){out<<" "<<p.x<<" "<<p.y<<" "<<p.z;};
            for(auto v:{o->eye.position,o->eye.right,o->eye.up,o->eye.forward,o->pan,o->neck,o->head,o->left,o->right})emit(v);
            out<<" "<<o->gap;
            if(!accepted++)rejectCases(f);
        }
        out<<"\n";++total;
    }
    assert(total && accepted && out && in.eof());
    std::cout<<"rows "<<total<<" overlays "<<accepted<<"\n";
}
