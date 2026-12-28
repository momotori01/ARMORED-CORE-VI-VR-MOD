#include "coop_invite.hpp"
#include "coop_messages.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
using Gate=ac6::CoopInvite;
using Id=Gate::Id;
using Entry=Gate::Entry;
using Member=ac6::CoopLobby::Member;
namespace wire=ac6::coopwire;
constexpr Id room=0x2000000000011ULL,h=0x1000000000001ULL,g=h+1,t=h+2;
constexpr Entry first{room,1},next{room,2},foreign{room+1,1};
constexpr Member host{h,true,true},guest{g,true,true},third{t,true,true};

#define CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"coop_invite.cpp:%d failed: %s\n",__LINE__,#expr); \
    std::exit(1); } } while(false)

struct FakeSteam final : Gate::Source {
    Gate::Snapshot state{first,h,h,true,true,{host},1};
    unsigned reads{};
    Gate::Snapshot read() noexcept override {++reads;return state;}
    void pair(){
        state.members={host,guest};
        state.count=2;
    }
    void asGuest(){
        pair();
        state.local=g;
        state.members[1].friendConfirmed=false;
    }
};
Gate::Invitation invitation(Id serial,Entry e=first,Id target=g){
    return {e,serial,h,target,true,true,true};
}

void badReceipts(){
    for(unsigned i=0;i<11;++i){
        auto bad=invitation(1);
        switch(i){
        case 0: bad.serial=0;break;
        case 1: bad.manual=false;break;
        case 2: bad.confirmed=false;break;
        case 3: bad.friendConfirmed=false;break;
        case 4: bad.from=0;break;
        case 5: bad.to=0;break;
        case 6: bad.from=t;break;
        case 7: bad.to=h;break;
        case 8: bad.entry=foreign;break;
        case 9: bad.entry.generation=0;break;
        case 10: bad.entry.room=0;break;
        }
        FakeSteam local,remote;
        remote.asGuest();
        Gate a(local),b(remote);
        CHECK(a.created(first,h) && !a.sent(bad));
        local.pair();
        CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
        CHECK(a.memberCount(first)==2 && a.memberCount(foreign)==0);
        CHECK(!a.sent(invitation(2))); // no retroactive authorization
        CHECK(!b.entered(bad) && !b.guest(first) && !b.host(first));
    }
    FakeSteam remote;
    remote.asGuest();
    Gate b(remote);
    CHECK(!b.entered(invitation(1,first,t))); // invite intended for another user
    CHECK(!b.entered(invitation(2))); // failed generation cannot be repaired
}

void invalidRooms(){
    for(unsigned i=0;i<14;++i){
        FakeSteam local,remote;
        remote.asGuest();
        Gate a(local),b(remote);
        CHECK(a.created(first,h) && b.entered(invitation(1)));
        CHECK(a.sent(invitation(1)));
        local.pair();
        CHECK(a.refresh(first) && a.host(first)->session().pilot(g));
        for(auto* s:{&local.state,&remote.state}){
            switch(i){
            case 0: s->owner=g;break;
            case 1: s->owner=0;break;
            case 2: s->local=t;break;
            case 3: s->local=0;break;
            case 4: s->loggedIn=false;break;
            case 5: s->inviteOnly=false;break;
            case 6: s->members[0].authenticated=false;break;
            case 7: s->members[0]=third;break;
            case 8: s->members[1]=host;break;
            case 9: s->members[1].id=0;break;
            case 10: s->count=5;break;
            case 11: s->entry=next;break;
            case 12: s->entry=foreign;break;
            case 13: *s={};break;
            }
        }
        CHECK(!a.refresh(first) && !b.refresh(first));
        CHECK(!a.host(first) && !b.guest(first) && !a.memberCount(first) && !b.memberCount(first));
        local=FakeSteam{};
        remote=FakeSteam{};
        remote.asGuest();
        CHECK(!a.created(first,h) && !b.entered(invitation(2)));
        CHECK(!a.refresh(first) && !b.refresh(first));
    }
    for(unsigned i=0;i<3;++i){
        FakeSteam remote;
        remote.asGuest();
        if(i==0) remote.state.members[0].friendConfirmed=false;
        if(i==1) remote.state.members[1].authenticated=false;
        if(i==2) remote.state.count=1;
        Gate b(remote);
        CHECK(!b.entered(invitation(1)) && !b.guest(first));
    }
}

void pending(){
    FakeSteam local;
    Gate a(local);
    CHECK(!a.sent(invitation(1)) && a.created(first,h));
    CHECK(a.sent(invitation(1)) && !a.sent(invitation(2)));
    CHECK(a.cancel(first,g) && !a.sent(invitation(1)));
    CHECK(a.sent(invitation(3)) && a.left(first,g));
    local.pair();
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.state.count=1;
    CHECK(a.sent(invitation(4)));
    local.pair();
    local.state.members[1].authenticated=false;
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.state.count=1;
    CHECK(a.refresh(first));
    local.pair();
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.state.count=1;
    CHECK(a.sent(invitation(5)));
    local.pair();
    local.state.members[1].friendConfirmed=false;
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.pair();
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.state.count=1;
    CHECK(a.sent(invitation(6)));
    local.pair();
    local.state.members[1].authenticated=false;
    CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
    local.pair();
    CHECK(a.refresh(first) && a.host(first)->session().pilot(g));
}

void fourPlayers(){
    constexpr Id fourth=t+1;
    FakeSteam local,remote;
    remote.asGuest();
    Gate a(local),b(remote);
    CHECK(a.created(first,h) && b.entered(invitation(1)));
    for(Id peer:{g,t,fourth}) CHECK(a.sent(invitation(peer-h,first,peer)));
    CHECK(!a.sent(invitation(4,first,fourth+1)));
    local.state.members={host,third,guest,Member{fourth,true,true}};
    local.state.count=4;
    remote.state.members={Member{fourth,false,false},guest,host,Member{t,true,false}};
    remote.state.count=4;
    CHECK(a.refresh(first) && b.refresh(first) && !b.guest(first));
    remote.state.members[0].authenticated=true;
    CHECK(b.refresh(first) && b.guest(first));
    auto deploy=[&](Id session){
        auto& server=*a.host(first);
        CHECK(server.session().size()==4 && server.selectMission(1) && server.equipHost(1,1));
        for(Id peer:{g,t,fourth})
            CHECK(server.equipGuest(peer,{room,peer,server.session().revision(),1},peer,2));
        Id plan=server.session().revision();
        for(Id peer:{g,t,fourth})
            CHECK(wire::receiveReady(server,peer,wire::ready({room,peer,plan,1},true)));
        CHECK(server.launch(plan,session));
        auto message=wire::launch(server);
        CHECK(message && wire::receiveLaunch(*b.guest(first),h,session,plan,*message));
        CHECK(b.guest(first)->roster()==server.roster());
    };
    deploy(1);
    remote.state.members[0].authenticated=false;
    CHECK(b.refresh(first) && !b.guest(first));
    remote.state.members[0].authenticated=true;
    CHECK(b.refresh(first) && b.guest(first) && !b.guest(first)->roster());
    CHECK(a.host(first)->returnToGarage(1));
    deploy(2);
    CHECK(a.left(first,t) && b.left(first,t));
    CHECK(!a.host(first)->roster() && !b.guest(first)->roster());
    CHECK(!a.host(first)->session().pilot(t));
    local.state.members[1]=local.state.members[3];
    local.state.count=3;
    CHECK(a.sent(invitation(5,first,t)));
    local.state.members[3]=third;
    local.state.count=4;
    CHECK(a.refresh(first));
    deploy(3);
    local.state.owner=remote.state.owner=g;
    CHECK(!a.refresh(first) && !b.refresh(first));
    CHECK(!a.host(first) && !b.host(first) && !b.guest(first));
    CHECK(!b.created(first,g)); // no promotion on ownership transfer
}

void cycles(){
    FakeSteam local,remote;
    Gate a(local),b(remote);
    CHECK(a.created(first,h) && !a.guest(first));
    wire::Packet oldLaunch{},oldReady{};
    Entry previous{};
    for(Id n=1;n<=512;++n){
        Entry now{room,n};
        local.state.count=1;
        auto invite=invitation(n);
        CHECK(a.sent(invite));
        local.pair();
        remote.asGuest();
        remote.state.entry=now;
        CHECK(a.refresh(first) && b.entered(invitation(n,now)) && !b.host(now));
        auto reads=remote.reads;
        CHECK(!b.left(previous,h) && !b.refresh(foreign) && !b.guest(previous));
        b.leave(previous);
        CHECK(remote.reads==reads && !b.sent(invite));
        auto& server=*a.host(first);
        auto& client=*b.guest(now);
        CHECK(server.session().size()==2 && !server.session().pilot(g)->ready);
        CHECK(server.selectMission(7) && server.equipHost(11,2));
        CHECK(server.equipGuest(g,{room,g,server.session().revision(),1},12,2));
        Id plan=server.session().revision();
        auto vote=wire::ready({room,g,plan,1},true);
        CHECK(!wire::receiveReady(server,g,oldReady) && wire::receiveReady(server,g,vote));
        CHECK(server.launch(plan,n));
        auto launch=wire::launch(server);
        CHECK(launch && !wire::receiveLaunch(client,h,n,plan,oldLaunch));
        CHECK(!wire::receiveLaunch(client,t,n,plan,*launch));
        CHECK(wire::receiveLaunch(client,h,n,plan,*launch));
        CHECK(client.roster() && client.roster()==server.roster());
        if(n<=2){
            // Authentication of an uninvited late arrival must neither add
            // a pilot nor interrupt an already verified pair.
            auto frozen=client.roster();
            local.state.count=remote.state.count=3;
            local.state.members[2]=remote.state.members[2]={t,n==2,true};
            CHECK(a.refresh(first) && b.refresh(now) && a.memberCount(first)==3);
            CHECK(a.host(first) && b.guest(now) && a.host(first)->roster()==frozen &&
                  b.guest(now)->roster()==frozen && !a.host(first)->participant(t,t,n,plan));
            CHECK(a.host(first)->resolve(n,plan,1,{}).accepted);
            auto status=wire::recovery(*a.host(first));
            CHECK(status && wire::receiveRecovery(*b.guest(now),h,*status));
            local.state.count=remote.state.count=2;
            CHECK(a.left(first,t) && b.left(now,t) && a.host(first) && b.guest(now));
            CHECK(a.host(first)->roster()==frozen && b.guest(now)->roster()==frozen &&
                  a.host(first)->status()==b.guest(now)->status());
        }
        oldLaunch=*launch;
        oldReady=vote;
        previous=now;
        switch(n%4){
        case 0:
            local.state.count=1;
            CHECK(a.left(first,g) && !b.left(now,g));
            break;
        case 1: // same ID is already visible again before the leave callback
            CHECK(a.left(first,g));
            b.leave(now);
            break;
        case 2:
            local.state.members[1].friendConfirmed=false;
            remote.state.members[0].friendConfirmed=false;
            CHECK(a.refresh(first) && !b.refresh(now));
            break;
        case 3:
            local.state.members[1].authenticated=false;
            CHECK(a.refresh(first) && !b.left(now,h));
            break;
        }
        CHECK(!b.guest(now) && !b.entered(invitation(n,now)));
        CHECK(a.host(first) && !a.host(first)->roster() && !a.host(first)->session().pilot(g));
        local.pair();
        CHECK(a.refresh(first) && !a.host(first)->session().pilot(g));
        local.state.count=1;
        CHECK(!a.sent(invite));
    }
    remote.asGuest();
    remote.state.entry={room,513};
    CHECK(!b.entered(invitation(512,remote.state.entry)));
    CHECK(!a.left(first,h) && !a.host(first));
}

void ownerChanges(){
    FakeSteam local,remote;
    Gate a(local),b(remote);
    Entry previous{};
    for(Id n=1;n<=64;++n){
        Entry e{room+n,n};
        local.state={e,h,h,true,true,{host},1};
        remote.asGuest();
        remote.state.entry=e;
        remote.state.owner=h;
        CHECK(a.created(e,h) && a.sent(invitation(n,e)));
        local.pair();
        CHECK(a.refresh(e) && b.entered(invitation(n,e)));
        CHECK(!a.left(previous,h) && !b.left(previous,g));
        CHECK(a.host(e) && b.guest(e));
        local.state.owner=remote.state.owner=g;
        CHECK(!a.refresh(e) && !b.refresh(e));
        CHECK(!a.host(e) && !b.guest(e) && !b.host(e));
        CHECK(!b.created(e,g));
        previous=e;
    }
}
} // namespace

int main(){
    badReceipts();
    invalidRooms();
    pending();
    fourPlayers();
    cycles();
    ownerChanges();
    std::puts("coop_invite OK: invalid receipts/rooms, pending, 4 players, 512 join-launch-leave cycles, 64 owner changes");
}
