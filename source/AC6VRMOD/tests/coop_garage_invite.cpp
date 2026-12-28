#include "coop_garage_invite.hpp"
#include "coop_garage_observation.hpp"
#include "../tools/coop_garage_preview.hpp"
#include <deque>
#include <vector>
#include <iostream>
#include <cstdlib>

#include "coop_garage_test_peer.hpp"
namespace {
garage_preview::ImageData neutral,operation;
bool recording{};
void Trial::draw(){
    if(recording) garage_preview::paint(*operation,*neutral,P::Entry,&prep,ui.step());
}
void route(){
    Trial t;
    t.join();
    REQUIRE(t.host.publish());
    auto first=t.toGuest.q.front();
    auto wrong=t.gr;wrong.connection++;
    REQUIRE(t.ui.receive(wrong,first,Trial::kits)==Event::Rejected);
    REQUIRE(t.ui.step()==Step::WaitingView);
    REQUIRE(t.receive()==Event::View && t.ui.step()==Step::Lobby);
    REQUIRE(t.prep.ui().page()==Page::Lobby && !t.prep.ui().host());
    t.draw();
    REQUIRE(t.key(K::Neutral).route==R::CoopMenu);
    REQUIRE(!t.prep.enabled(A::Mission) && !t.prep.enabled(A::Sortie));
    REQUIRE(!t.prep.enabled(A::Ready) && t.prep.status()==CoopPrep::Status::Mission);
    REQUIRE(t.ui.receive(t.gr,first,Trial::kits)==Event::Rejected);
    auto* h=t.h.gate.host(t.he);
    REQUIRE(h && h->selectMission(501) && h->equipHost(110,3));
    REQUIRE(t.host.publish() && t.receive()==Event::View);
    REQUIRE(t.prep.status()==CoopPrep::Status::Equipment && !t.prep.ui().state().loadout);
    CoopPrep::Catalog own{viewer,1,A::Garage,{{210,"local",2,true}}};
    auto handle=t.prep.show(own);
    REQUIRE(handle);
    t.prep.key(handle,CoopPrep::Key::Released);
    REQUIRE(t.prep.key(handle,CoopPrep::Key::Accept));
    auto req=t.ui.equipment(handle,own);
    REQUIRE(req && t.prep.waiting() && t.hostPoll()==Event::Equipment);
    REQUIRE(t.host.publish() && t.receive(Link::Receipt{*req,true})==Event::View);
    REQUIRE(t.prep.ui().state().loadout==210 && t.prep.enabled(A::Ready));
    t.draw();
    auto vote=t.ui.ready(own);
    REQUIRE(vote && t.prep.waiting() && !t.ui.ready(own));
    REQUIRE(t.hostPoll()==Event::Ready && t.host.publish());
    REQUIRE(t.receive()==Event::View && t.prep.waiting()); // projection is not an ack
    REQUIRE(t.prep.ui().checked() && !t.prep.confirmedReady());
    REQUIRE(t.host.publish() && t.receive(Link::Receipt{*vote,true})==Event::View);
    REQUIRE(!t.prep.waiting() && t.prep.ui().checked());
    REQUIRE(t.prep.confirmedReady());
    t.draw();
    recording=false;
    // Withdrawal must likewise retain the checked box until the decision.
    auto withdraw=t.ui.ready(own);
    REQUIRE(withdraw && t.hostPoll()==Event::Ready && t.host.publish());
    REQUIRE(t.receive()==Event::View && t.prep.waiting());
    REQUIRE(!t.prep.ui().checked() && t.prep.confirmedReady());
    REQUIRE(t.host.publish() && t.receive(Link::Receipt{*withdraw,true})==Event::View);
    REQUIRE(!t.prep.waiting() && !t.prep.confirmedReady());
    auto retry=t.ui.ready(own);
    REQUIRE(retry && t.hostPoll()==Event::Ready && t.host.publish());
    REQUIRE(t.receive(Link::Receipt{*retry,true})==Event::View && t.prep.confirmedReady());
    h=t.h.gate.host(t.he);
    REQUIRE(h && h->launch(h->session().revision(),61));
    REQUIRE(t.host.publish());
    REQUIRE(t.receive()==Event::Staged && t.prep.ui().page()==Page::Lobby);
    auto launch=t.toGuest.q.front();
    REQUIRE(t.receive()==Event::Launch && t.ui.step()==Step::Deployed);
    REQUIRE(t.prep.ui().page()==Page::Deployed && t.prep.ui().state().session==61);
    REQUIRE(t.ui.receive(t.gr,launch,Trial::kits)==Event::Rejected);
    REQUIRE(t.ui.expire(t.ge) && !t.ui.expire(t.ge));
    REQUIRE(t.prep.ui().page()==Page::Main && t.ui.receive(t.gr,launch,Trial::kits)==Event::Rejected);
    REQUIRE(t.key(K::Neutral).paint==P::Idle);
    REQUIRE(t.key(K::Up).paint==P::Selected);
    t.key(K::Neutral);
    REQUIRE(t.key(K::Accept).paint==P::Entry);
    t.key(K::Neutral);
    REQUIRE(!t.ui.offer(t.offer));
    t.ge.generation++;
    t.gr.entry=t.ge;
    ++t.gr.connection;
    t.offer={t.ge,5,ownerId,viewer};
    t.receipt={t.ge,5,ownerId,viewer,true,true,true};
    t.join();
    REQUIRE(t.ui.receive(t.gr,launch,Trial::kits)==Event::Rejected);
    REQUIRE(t.ui.step()==Step::WaitingView && t.prep.ui().page()==Page::Entry);
    REQUIRE(t.key(K::Back).paint==P::Selected && !t.g.gate.guest(t.ge));
}
void observation(){
    using Probe=CoopGarageObservation;
    using Result=Probe::Result;
    const Probe::Context c{1,2,3,10000000,1920,1080,24};
    // Constructed Present metadata; no claim of a captured garage HUD.
    const Probe::Frame start{c,100,500,100000,1,true,true,false,false};
    const Probe::Frame frame{c,101,501,600000,2,true,true,false,false};
    for(int i=0;i<18;++i){
        Probe p;
        REQUIRE(!p.arm(false,true,1,start) && !p.arm(true,false,1,start));
        REQUIRE(!p.arm(true,true,3,start) && p.arm(true,true,1,start));
        auto f=frame;
        switch(i){
            case 0:f.foreground=false;break;
            case 1:f.stopped=true;break;
            case 2:f.conflict=true;break;
            case 3:f.operationRoot=false;break;
            case 4:++f.context.queue;break;
            case 5:f.present++;break;
            case 6:f.qpc+=50000000;break;
            case 7:++f.context.width;break;
        }
        REQUIRE(p.observe(f,2)==(i>=8));
        REQUIRE(!p.arm(true,true,1,start));
        Probe::Trace trace{frame,300,0,0,true,true};
        switch(i){
            case 8:trace.origin.qpc++;break;
            case 9:trace.dropped=1;break;
            case 10:trace.overwritten=1;break;
            case 11:trace.finalChain=false;break;
            case 12:trace.origin.core++;break;
            case 13:f.back++;break;
            case 14:++f.context.generation;break;
            case 16:trace.separatePlane=false;break;
        }
        auto got=p.finish(trace,f,2,true,i!=15);
        REQUIRE(got==(i==16?Result::CommandsOnly:i==17?Result::Isolated:Result::Rejected));
        REQUIRE(p.finish(trace,f,2,true,true)==Result::Rejected);
    }
}
void faults(){
    for(int i=0;i<10;++i){
        Trial t;
        t.choose();
        unsigned response=1;
        Id result=room;
        bool locked=true;
        switch(i){
            case 0:t.receipt.manual=false;break;
            case 1:t.receipt.confirmed=false;break;
            case 2:t.receipt.friendConfirmed=false;break;
            case 3:t.receipt.from=viewer;break;
            case 4:response=2;break;
            case 5:locked=false;break;
            case 6:result=room+1;break;
            case 7:t.gr.peer=viewer;break;
            case 8:t.g.mock.friends=false;break;
            case 9:t.g.mock.trusted=false;break;
        }
        REQUIRE(!t.ui.entered(t.receipt,result,response,locked,t.gr,t.toHost));
        REQUIRE(t.ui.step()==Step::Browse && !t.g.gate.guest(t.ge));
    }
    for(int i=0;i<8;++i){
        Trial t;
        t.join();
        REQUIRE(t.host.publish());
        switch(i){
            case 0:t.sample.foreground=false;break;
            case 1:t.sample.exclusive=false;break;
            case 2:t.sample.verifiedRootPair=false;break;
            case 3:t.sample.row=Link::Row::Native::Design;break;
            case 4:t.sample.modEnabled=false;break;
            case 5:t.sample.slotClear=false;break;
            case 6:t.sample.session++;break;
            case 7:--t.sample.frame;break;
        }
        REQUIRE(t.key(K::Accept).route==R::Consumed);
        REQUIRE(t.key(K::Accept).route==R::Consumed);
        REQUIRE(t.receive()==Event::Rejected);
        REQUIRE(t.prep.ui().page()==Page::Main);
    }
    for(int i=0;i<4;++i){
        Trial t;t.join();REQUIRE(t.host.publish());
        switch(i){
            case 0:t.g.mock.ownerNow=viewer;break;
            case 1:t.g.mock.locked=false;break;
            case 2:t.g.mock.trusted=false;break;
            case 3:t.g.mock.friends=false;break;
        }
        REQUIRE(t.receive()==Event::Rejected && t.ui.step()==Step::Browse);
    }
    Trial t;
    auto direct=t.offer;direct.entry.access=CoopInvite::Access::Friends;
    REQUIRE(!t.ui.offer(direct));
    t.choose();
    auto stale=t.receipt;
    stale.entry.generation--;
    REQUIRE(!t.ui.entered(stale,room,1,true,t.gr,t.toHost) && t.ui.intent());
    REQUIRE(t.key(K::Back).paint==P::Selected);
    REQUIRE(!t.ui.entered(t.receipt,room,1,true,t.gr,t.toHost));
}
}
int main(int argc,char** argv){
    if(argc==2 && std::string_view(argv[1])=="--preview"){
        if(_setmode(_fileno(stdin),_O_BINARY)<0 || _setmode(_fileno(stdout),_O_BINARY)<0) return 4;
        Gdiplus::GdiplusStartupInput options;
        ULONG_PTR token{};
        if(Gdiplus::GdiplusStartup(&token,&options,nullptr)!=Gdiplus::Ok) return 5;
        neutral=garage_preview::read();
        operation=garage_preview::read();
        recording=true;
        route();
        Gdiplus::GdiplusShutdown(token);
        return 0;
    }
    if(argc!=1) return 2;
    route();
    faults();
    observation();
    std::cout<<"PASS garage -> invited entry -> verified View -> equipment -> Ready -> staged -> launch; "
                "cancel, stale, ownership, rejoin, rejection paths and 18 observation cases\n";
}
