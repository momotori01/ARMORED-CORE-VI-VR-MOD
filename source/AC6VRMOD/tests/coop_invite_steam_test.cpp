#include "coop_invite_steam.hpp"
#include "coop_invite_join.hpp"
#include "coop_messages.hpp"
#include <cstdio>
#include <cstdlib>

namespace {
using Reader=ac6::CoopInviteSteam;
using Gate=ac6::CoopInvite;
using Id=Reader::Id;
using Entry=Reader::Entry;
constexpr Id h=0x110000100000001ULL,g=h+1,t=h+2,room=0x18600000000001aULL;
constexpr Entry first{room,1},other{room+1,1},next{room,2};
constexpr Gate::Invitation accepted{first,1,h,g,true,true,true};
#define CHECK(expr) do { if(!(expr)){ \
    std::fprintf(stderr,"coop_invite_steam_test.cpp:%d failed: %s\n",__LINE__,#expr); \
    std::exit(1); } } while(false)

struct FakeApi final : Reader::Api {
    Id me=h,host=h,notFriend{};
    int size=2,relation=3;
    std::array<Id,4> ids{h,g,t,t+1};
    enum Change {None,Logout,Owner,Count,Replace,Revoke} change{};
    unsigned locals{},owners{},counts{},relationships{},members{};
    Id local() noexcept override {
        ++locals;
        return change==Logout && locals>1 ? 0 : me;
    }
    int relationship(Id peer) noexcept override {
        CHECK(peer && peer!=me);
        ++relationships;
        if(peer==notFriend || (me==g && peer==t) || (change==Revoke && relationships>1)) return 0;
        return relation;
    }
    Id owner(Id r) noexcept override {
        CHECK(r==room);
        ++owners;
        return change==Owner && owners>1 ? g : host;
    }
    int count(Id r) noexcept override {
        CHECK(r==room);
        ++counts;
        return change==Count && counts>1 ? size-1 : size;
    }
    Id member(Id r,int index) noexcept override {
        CHECK(r==room && counts && index>=0 && index<size && index<4);
        ++members;
        return change==Replace && counts>1 && index==1 ? t : ids[index];
    }
};
struct FakeChecks final : Reader::Checks {
    Entry entry=first;
    Id me=h,unverified{};
    bool privateRoom=false;
    bool inviteOnlyNow(Entry e,Id local,Id host) noexcept override {
        return privateRoom && e==entry && local==me && host==h;
    }
    bool authenticated(Entry e,Id local,Id peer) noexcept override {
        return e==entry && local==me && peer!=unverified;
    }
};

void identityAndFriends(){
    FakeApi api;
    Reader reader(api);
    CHECK(reader.local()==h && !reader.read().count && !api.owners);
    CHECK(!reader.isFriend(0,g) && !reader.isFriend(h,0) &&
          !reader.isFriend(h,h) && !reader.isFriend(g,t) && !api.relationships);
    for(int relation=-1;relation<=10;++relation){
        api.relation=relation;
        CHECK(reader.isFriend(h,g)==(relation==3));
    }
    api=FakeApi{};
    api.change=FakeApi::Logout;
    CHECK(!reader.isFriend(h,g));
    CHECK(!reader.select({},h,h) && !reader.select({0,1},h,h) &&
          !reader.select(first,0,h) && !reader.select(first,h,0));
    CHECK(reader.select(first,h,h) && !reader.select(next,h,h));
    reader.clear(other);
    CHECK(!reader.select(next,h,h));
    reader.clear(first);
    CHECK(!reader.select(first,h,h) && reader.select(next,h,h));
}

void entryOnly(){
    FakeApi api;
    api.size=1;
    Reader reader(api);
    Gate gate(reader);
    CHECK(reader.select(first,h,h));
    CHECK(!reader.read().count); // membership and sole ownership are insufficient
    auto create=[&]{return gate.created(first,h);};
    CHECK(!reader.duringEnter(other,room,1,true,create));
    CHECK(reader.duringEnter(first,room,1,true,create) && gate.host(first));
    CHECK(!reader.duringEnter(first,room,1,true,create));
    CHECK(!gate.refresh(first) && !gate.host(first)); // no current proof
    Reader once(api);
    CHECK(once.select(first,h,h));
    CHECK(once.duringEnter(first,room,1,true,[&]{
        return once.read().inviteOnly && !once.read().inviteOnly;
    }));
    for(unsigned i=0;i<4;++i){
        Reader source(api);
        CHECK(source.select(first,h,h));
        bool called=false;
        auto noop=[&]{called=true;return true;};
        CHECK(source.duringEnter(first,i==0?room+1:room,i==1?2:1,i!=2,noop)==(i==3));
        CHECK(called==(i==3));
        CHECK(!source.read().count); // unused evidence also expires
    }
    api.size=2;
    api.me=g;
    Reader noAuth(api);
    Gate visitor(noAuth);
    CHECK(noAuth.select(first,g,h));
    CHECK(!noAuth.duringEnter(first,room,1,true,[&]{return visitor.entered(accepted);}));
    CHECK(!visitor.guest(first)); // a friend in the roster is not an authenticated sender
    FakeChecks trusted;
    trusted.me=g;
    Reader source(api,&trusted);
    Gate guest(source);
    CHECK(source.select(first,g,h));
    CHECK(source.duringEnter(first,room,1,true,[&]{return guest.entered(accepted);}));
    CHECK(guest.guest(first) && !guest.refresh(first));
}

void invalidLists(){
    for(unsigned i=0;i<17;++i){
        FakeApi api;
        FakeChecks proof;
        proof.privateRoom=true;
        switch(i){
        case 0: api.me=0;break;
        case 1: api.me=g;break;
        case 2: api.host=g;break;
        case 3: api.host=0;break;
        case 4: api.size=-1;break;
        case 5: api.size=0;break;
        case 6: api.size=5;break;
        case 7: api.ids[0]=t;break;
        case 8: api.ids[1]=0;break;
        case 9: api.ids[1]=h;break;
        case 10: api.change=FakeApi::Logout;break;
        case 11: api.change=FakeApi::Owner;break;
        case 12: api.change=FakeApi::Count;break;
        case 13: api.change=FakeApi::Replace;break;
        case 14: api.change=FakeApi::Revoke;break;
        case 15: proof.entry=next;break;
        case 16: proof.privateRoom=false;break;
        }
        Reader source(api,&proof);
        Gate gate(source);
        CHECK(source.select(first,h,h) && !gate.created(first,h) && !gate.host(first));
        if(i<=6) CHECK(!api.members);
    }
}

void exercise(){
    FakeApi hostApi,guestApi;
    FakeChecks hostProof,guestProof;
    hostProof.privateRoom=guestProof.privateRoom=true;
    guestApi.me=guestProof.me=g;
    guestApi.size=4;
    Reader a(hostApi,&hostProof),b(guestApi,&guestProof);
    Gate server(a),client(b);
    for(Id n=1;n<=256;++n){
        Entry e{room,n};
        hostProof.entry=guestProof.entry=e;
        hostProof.unverified=g;
        hostApi.size=1;
        guestApi.host=h;
        guestApi.relation=3;
        guestProof.privateRoom=true;
        CHECK(a.select(e,h,h) && b.select(e,g,h));
        CHECK(server.created(e,h));
        Gate::Invitation invite{e,n*3,h,g,true,true,a.isFriend(h,g)};
        CHECK(server.sent(invite));
        CHECK(server.sent({e,n*3+1,h,t,true,true,a.isFriend(h,t)}));
        CHECK(server.sent({e,n*3+2,h,t+1,true,true,a.isFriend(h,t+1)}));
        hostApi.size=4;
        CHECK(server.refresh(e) && !server.host(e)->session().pilot(g));
        hostProof.unverified=0;
        CHECK(server.refresh(e) && server.host(e)->session().pilot(g));
        CHECK(server.host(e)->session().size()==4);
        CHECK(client.entered(invite) && client.guest(e) && client.memberCount(e)==4);
        auto snap=b.read();
        CHECK(snap.count==4 && snap.members[0].friendConfirmed && !snap.members[2].friendConfirmed);
        CHECK(!snap.members[1].friendConfirmed && snap.members[1].authenticated);
        hostApi.size=1;
        CHECK(server.left(e,g) && !server.host(e)->session().pilot(g));
        switch(n%4){
        case 0: guestProof.privateRoom=false;break;
        case 1: guestApi.relation=2;break;
        case 2: guestApi.host=g;break;
        case 3: guestProof.unverified=h;break;
        }
        CHECK(!client.refresh(e) && !client.guest(e));
        guestProof.unverified=0;
        server.leave(e);
        a.clear(e);
        b.clear(e);
        CHECK(!a.read().count && !b.read().count);
    }
}

namespace join=ac6::coopjoin;
namespace wire=ac6::coopwire;
struct FriendPeer {
    FakeApi api;
    FakeChecks checks;
    Reader reader{api,&checks};
    Gate gate{reader};
    Entry e{};
    void open(Id me,Id generation,int count){
        e={room,generation,Gate::Access::Friends};
        api.me=checks.me=me;
        api.size=count;
        checks.entry=e;
        CHECK(reader.select(e,me,h));
        CHECK(reader.duringEnter(e,room,1,false,[&]{return me!=h || gate.created(e,h);}));
        auto s=reader.read();
        CHECK(s.loggedIn && !s.inviteOnly);
    }
    void leave(){
        gate.leave(e);
        reader.clear(e);
    }
};

void directJoin(){
    FriendPeer server,peers[3];
    server.open(h,1,1);
    const Entry e=server.e;
    join::Packet oldGrant{};
    Gate::PendingJoin oldPending{};
    wire::Packet oldVote{},oldLaunch{};
    for(Id n=1;n<=192;++n){
        int count=2+int((n-1)%3);
        server.api.size=count;
        CHECK(server.gate.refresh(e) && server.gate.host(e)->session().size()==1);
        for(int i=1;i<count;++i){
            Id id=h+i,attempt=0x1234000000000000ULL+n*4+i;
            auto& peer=peers[i-1];
            peer.open(id,n+100,count);
            peer.api.relation=2;
            CHECK(!peer.reader.request(peer.e,attempt));
            peer.api.relation=3;
            peer.checks.unverified=h;
            CHECK(!peer.reader.request(peer.e,attempt));
            peer.checks.unverified=0;
            auto pending=peer.reader.request(peer.e,attempt);
            CHECK(pending && !peer.gate.guest(peer.e));
            auto req=join::request(*pending);
            join::Packet grant{};
            unsigned sends=0;
            auto send=[&](Id target,const join::Packet& response){
                CHECK(target==id);
                grant=response;
                ++sends;
                return true;
            };
            CHECK(!join::approve(server.gate,e,h,attempt,req,send));
            CHECK(!join::approve(server.gate,e,id,attempt+1,req,send));
            CHECK(!join::approve(server.gate,first,id,attempt,req,send));
            server.api.notFriend=id;
            CHECK(!join::approve(server.gate,e,id,attempt,req,send));
            server.api.notFriend=0;
            server.checks.unverified=id;
            CHECK(!join::approve(server.gate,e,id,attempt,req,send));
            server.checks.unverified=0;
            if(i==1){
                std::array<std::uint8_t,41> padded{};
                for(unsigned k=0;k<req.size();++k) padded[k]=req[k];
                CHECK(!join::approve(server.gate,e,id,attempt,padded,send));
                for(unsigned k=0;k<req.size();++k){
                    CHECK(!join::approve(server.gate,e,id,attempt,join::Input(req).first(k),send));
                    auto bad=req;
                    bad[k]^=1;
                    CHECK(!join::approve(server.gate,e,id,attempt,bad,send));
                }
            }
            CHECK(!sends && !join::approve(server.gate,e,id,attempt,req,
                                           [](Id,const join::Packet&){return false;}));
            CHECK(!server.gate.host(e)->session().pilot(id));
            CHECK(join::approve(server.gate,e,id,attempt,req,send) && sends==1);
            CHECK(!join::approve(server.gate,e,id,attempt,req,send) && sends==1);
            CHECK(!join::joined(peer.gate,peer.e,h,*pending,req));
            CHECK(!join::joined(peer.gate,peer.e,id,*pending,grant));
            CHECK(!join::joined(peer.gate,peer.e,h,*pending,oldGrant));
            CHECK(!join::joined(peer.gate,peer.e,h,oldPending,oldGrant));
            if(i==1){
                for(unsigned k=0;k<grant.size();++k){
                    CHECK(!join::joined(peer.gate,peer.e,h,*pending,join::Input(grant).first(k)));
                    auto bad=grant;
                    bad[k]^=1;
                    CHECK(!join::joined(peer.gate,peer.e,h,*pending,bad));
                }
            }
            CHECK(join::joined(peer.gate,peer.e,h,*pending,grant));
            CHECK(peer.gate.refresh(peer.e) && peer.gate.guest(peer.e));
            oldGrant=grant;
            oldPending=*pending;
        }
        CHECK(server.gate.refresh(e));
        auto& lobby=*server.gate.host(e);
        CHECK(lobby.session().size()==unsigned(count));
        CHECK(lobby.selectMission(5) && lobby.equipHost(10,2));
        for(int i=1;i<count;++i)
            CHECK(lobby.equipGuest(h+i,{room,h+i,lobby.session().revision(),1},10+i,2));
        Id plan=lobby.session().revision();
        CHECK(!wire::receiveReady(lobby,g,oldVote));
        for(int i=1;i<count;++i){
            auto vote=wire::ready({room,h+i,plan,1},true);
            CHECK(wire::receiveReady(lobby,h+i,vote));
            if(i==1) oldVote=vote;
        }
        CHECK(lobby.launch(plan,n));
        auto launch=wire::launch(lobby);
        CHECK(launch && lobby.resolve(n,plan,1,{}).accepted);
        auto status=wire::recovery(lobby);
        CHECK(status);
        for(int i=1;i<count;++i){
            auto& peer=peers[i-1];
            auto& guest=*peer.gate.guest(peer.e);
            CHECK(!wire::receiveLaunch(guest,h,n,plan,oldLaunch));
            CHECK(wire::receiveLaunch(guest,h,n,plan,*launch));
            CHECK(wire::receiveRecovery(guest,h,*status));
            CHECK(peer.gate.refresh(peer.e) && peer.gate.guest(peer.e)->roster()==lobby.roster());
            CHECK(peer.gate.guest(peer.e)->status()==lobby.status());
            if(i==1){
                switch(n%3){
                case 0: peer.api.host=g;break;
                case 1: peer.checks.unverified=h;break;
                case 2: peer.api.relation=0;break;
                }
                CHECK(!peer.gate.refresh(peer.e) && !peer.gate.guest(peer.e));
                peer.api.host=h;
                peer.checks.unverified=0;
                peer.api.relation=3;
            }
            peer.leave();
        }
        oldLaunch=*launch;
        server.api.size=1;
        CHECK(server.gate.left(e,g) && !server.gate.host(e)->roster());
    }
}
}

int main(){
    identityAndFriends();
    entryOnly();
    invalidLists();
    exercise();
    directJoin();
    std::puts("coop_invite_steam OK: fake API, 17 invalid/unstable reads, 256 invite cycles, 192 direct sorties (2-4 players)");
}
