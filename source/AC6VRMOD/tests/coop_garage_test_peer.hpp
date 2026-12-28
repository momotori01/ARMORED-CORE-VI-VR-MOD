#pragma once
#include "coop_garage_invite.hpp"
#include <deque>
#include <vector>
#include <iostream>
#include <cstdlib>
namespace {
using namespace ac6;
using Link=CoopGarageInvite;
using Step=Link::Step;
using K=Link::Row::Key;
using P=Link::Row::Paint;
using R=Link::Row::Route;
using Page=CoopMenu::Page;
using A=CoopMenu::Action;
using Id=CoopInvite::Id;
using Entry=CoopInvite::Entry;
using Event=control::Event;
constexpr Id room=42,ownerId=10,viewer=11;
#define REQUIRE(c) do{if(!(c)){std::cerr<<__LINE__<<" failed "<<#c<<'\n';std::exit(1);}}while(0)

// Independent local read models. No API attachment, network, pads or window.
struct Mock final:CoopInviteSteam::Api,CoopInviteSteam::Checks {
    Id localId,ownerNow=ownerId;
    bool trusted=true,friends=true,locked=true;
    int members=2;
    explicit Mock(Id who):localId(who){}
    Id local() noexcept override{return localId;}
    int relationship(Id who) noexcept override{return friends && who!=localId ? 3 : 0;}
    Id owner(Id id) noexcept override{return id==room?ownerNow:0;}
    int count(Id id) noexcept override{return id==room?members:0;}
    Id member(Id,int i) noexcept override{return i==0?localId:(localId==viewer?ownerId:viewer);}
    bool inviteOnlyNow(Entry,Id,Id) noexcept override{return locked;}
    bool authenticated(Entry,Id,Id) noexcept override{return trusted;}
};
using Bytes=std::vector<std::uint8_t>;
struct Queue:control::Transport {
    std::deque<Bytes> q;
    bool enqueue(control::Route,control::Input b) override{
        q.emplace_back(b.begin(),b.end());
        return true;
    }
    Bytes pop(){REQUIRE(!q.empty());auto b=q.front();q.pop_front();return b;}
};
struct Side {
    Mock mock;
    CoopInviteSteam source{mock,&mock};
    CoopInvite gate{source};
    explicit Side(Id user):mock(user){}
};
struct Trial {
    Side h{ownerId},g{viewer};
    CoopPrep prep{viewer};
    Link ui{viewer,prep,g.source,g.gate,Link::InputMode::LocalCallbacks};
    Link::Row::Sample sample{1,4800,Link::Row::Native::Operation,true,true,true,true,true};
    Entry he{room,1},ge{room,20};
    control::Route hr{he,ownerId,viewer,81},gr{ge,viewer,ownerId,81};
    Queue toGuest,toHost;
    control::Host host{hr,toGuest,h.gate};
    Link::Offer offer{ge,4,ownerId,viewer};
    CoopInvite::Invitation receipt{ge,4,ownerId,viewer,true,true,true};
    explicit Trial(bool open=true){
        auto& a=h.source;
        h.mock.members=1;
        REQUIRE(a.select(he,ownerId,ownerId));
        REQUIRE(a.duringEnter(he,room,1,true,[&]{return h.gate.created(he,ownerId);}));
        REQUIRE(h.gate.sent({he,2,ownerId,viewer,true,true,true}));
        h.mock.members=2;
        REQUIRE(h.gate.refresh(he));
        if(!open) return;
        openRow();
    }
    void openRow(){
        REQUIRE(!ui.offer(offer));
        REQUIRE(key(K::Neutral).paint==P::Idle);
        REQUIRE(key(K::Up).paint==P::Selected);
        key(K::Neutral);
        REQUIRE(key(K::Accept).paint==P::Entry);
        REQUIRE(key(K::Accept).route==R::Consumed);
        key(K::Neutral);
        REQUIRE(!key(K::Down).canAccept);
        key(K::Neutral);
    }
    Link::Display key(K k){++sample.frame;return ui.input(sample,k);}
    void draw();
    void choose(){
        REQUIRE(ui.offer(offer) && !ui.offer(offer));
        REQUIRE(key(K::Down).step==Step::Accept);
        draw();
        REQUIRE(key(K::Accept).step==Step::Accept); // no release
        key(K::Neutral);
        REQUIRE(key(K::Accept).step==Step::Entering);
        REQUIRE(ui.intent()==offer);
        REQUIRE(key(K::Accept).route==R::Consumed);
        key(K::Neutral);
    }
    void join(){
        choose();
        REQUIRE(ui.entered(receipt,room,1,true,gr,toHost));
        REQUIRE(!ui.entered(receipt,room,1,true,gr,toHost));
        REQUIRE(ui.step()==Step::WaitingView && prep.ui().page()==Page::Entry);
        draw();
        REQUIRE(toHost.q.empty()); // Access::Invited never sends Join
    }
    static std::optional<unsigned> kits(Id who,Id gear){
        if(who==viewer && gear==210) return 2;
        return {};
    }
    Event receive(std::optional<Link::Receipt> ack={}){
        return ui.receive(gr,toGuest.pop(),kits,ack);
    }
    Event hostPoll(){
        return host.receive(hr,toHost.pop(),[](CoopLobby::Request r,Id gear,unsigned count){
            return r.pilot==viewer && gear==210 && count==2;
        });
    }
};
}
