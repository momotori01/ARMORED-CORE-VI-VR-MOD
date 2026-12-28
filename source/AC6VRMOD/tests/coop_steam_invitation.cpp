#include "coop_mission_restart.hpp"
// Local stand-ins for SDK interfaces and a call-result dispatcher. No SDK
// import library, API attachment, sockets, game, Steam or hardware.
#include "coop_steam_invitation.hpp"
#include "coop_control_local.hpp"
#include "coop_steam_garage.hpp"
#include "coop_streams.hpp"
#include "voice_cabin.hpp"
#include "voice_service.hpp"
#include "voice_known.hpp"
#include <deque>
#include <vector>
#include <cstdio>
#include <cstdlib>
#include <map>

namespace {
using namespace ac6;
using namespace ac6::control;
using Entry=CoopInvite::Entry;
using Access=CoopInvite::Access;
using A=CoopMenu::Action;
constexpr Id game=1888160,testLobbyId=0x18600000000001aULL,leader=0x110000100000001ULL,pilot=leader+1;
#define CHECK(c) do{if(!(c)){std::fprintf(stderr,"invitation line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)

namespace mock {
struct CSteamID {
    Id value;
    explicit CSteamID(Id v):value(v){}
    Id ConvertToUint64() const {return value;}
};
struct LobbyInvite_t {
    Id m_ulSteamIDUser=leader,m_ulSteamIDLobby=testLobbyId,m_ulGameID=game;
};
struct GameLobbyJoinRequested_t {
    CSteamID m_steamIDLobby{testLobbyId},m_steamIDFriend{leader};
};
struct LobbyEnter_t {
    Id m_ulSteamIDLobby=testLobbyId;
    unsigned m_EChatRoomEnterResponse=1;
    bool m_bLocked=true;
};
template<class T,class P,bool Server> struct CCallback {
    static_assert(!Server);
    using Function=void(T::*)(P*);
    static inline CCallback* registered{};
    T* owner;
    Function callback;
    CCallback(T* obj,Function fn):owner(obj),callback(fn){
        CHECK(!registered);registered=this;
    }
    ~CCallback(){CHECK(registered==this);registered=nullptr;}
    static bool fire(P* value){
        if(!registered) return false;
        (registered->owner->*registered->callback)(value);
        return true;
    }
};
template<class T,class P> struct CCallResult {
    using Function=void (T::*)(P*,bool);
    static inline std::map<Id,CCallResult*> registry;
    Id handle{};
    T* object{};
    Function function{};
    void Set(Id call,T* instance,Function fn){
        CHECK(call && instance && fn && !handle && !registry.contains(call));
        handle=call;object=instance;function=fn;registry[handle]=this;
    }
    void Cancel(){
        if(handle) CHECK(registry.erase(handle)==1);
        handle=0;
    }
    ~CCallResult(){Cancel();}
    static bool deliver(Id call,P* event,bool failed=false){
        auto it=registry.find(call);
        if(it==registry.end()) return false;
        auto& item=*it->second;
        item.Cancel();
        (item.object->*item.function)(event,failed);
        return true;
    }
};

struct SDK final : CoopInviteSteam::Api,CoopInviteSteam::Checks {
    static inline Id serial=5000;
    Id me,host=leader,notFriend{},unauthenticated{},app=game;
    Id invitee{},lastCall{};
    unsigned size=2,sends{},joins{};
    bool coop=true,privateNow=true,sendOk=true,joinOk=true,changeUser=false;
    Entry proof{};
    explicit SDK(Id self):me(self){}
    Id GetAppID() const {return app;}
    bool InviteUserToLobby(CSteamID lobby,CSteamID guest){
        CHECK(lobby.value==testLobbyId && guest.value && guest.value!=me);
        ++sends;
        invitee=guest.value;
        if(changeUser) me=0;
        return sendOk;
    }
    Id JoinLobby(CSteamID lobby){
        CHECK(lobby.value==testLobbyId);
        ++joins;
        return lastCall=joinOk?++serial:0;
    }
    Id local() noexcept override {return me;}
    int relationship(Id id) noexcept override {return id==notFriend?2:3;}
    Id owner(Id id) noexcept override {return id==testLobbyId?host:0;}
    int count(Id id) noexcept override {return id==testLobbyId?int(size):0;}
    Id member(Id id,int i) noexcept override {
        return id==testLobbyId && i>=0 && unsigned(i)<size?leader+unsigned(i):0;
    }
    bool authenticated(Entry e,Id self,Id peer) noexcept override {
        return e==proof && self==me && peer!=unauthenticated;
    }
    bool inviteOnlyNow(Entry e,Id self,Id who) noexcept override {
        return privateNow && e==proof && self==me && who==host;
    }
};
} // namespace mock

using Bridge=SteamInvitation<mock::CSteamID,mock::LobbyEnter_t,mock::CCallResult,mock::SDK,mock::SDK>;
using Callback=mock::CCallResult<Bridge,mock::LobbyEnter_t>;
using Events=SteamInvitationEvents<Bridge,mock::LobbyInvite_t,mock::GameLobbyJoinRequested_t,mock::CCallback>;
static_assert(sizeof(Events)>0); // instantiate the owner before accessing the mock's static dispatch slots
using Invites=mock::CCallback<Events,mock::LobbyInvite_t,false>;
using Requests=mock::CCallback<Events,mock::GameLobbyJoinRequested_t,false>;
using Phase=Bridge::Phase;
using Send=Bridge::Send;
struct Client {
    mock::SDK api;
    CoopInviteSteam source;
    CoopInvite gate{source};
    CoopMenu menu;
    Bridge bridge;
    Entry entry;
    Client(Id self,Id generation,bool proof=true)
        :api(self),source(api,proof?&api:nullptr),menu(self),
         bridge(api,api,source,gate,self,api.coop),entry{testLobbyId,generation}{
        api.proof=entry;
        CHECK(menu.open(A::Coop));
    }
    void host(){
        api.size=1;
        CHECK(source.select(entry,leader,leader) && gate.created(entry,leader));
        CHECK(menu.enter(A::Create,testLobbyId,leader,CoopMenu::project(*gate.host(entry),leader,1)));
    }
    Bridge::Offer accept(Id serial=1){
        auto o=bridge.offer(mock::LobbyInvite_t{},serial);
        CHECK(o && bridge.matches(mock::GameLobbyJoinRequested_t{}));
        CHECK(bridge.phase()==Phase::Offered && !gate.guest(entry));
        CHECK(bridge.accept(*o,entry) && bridge.phase()==Phase::Joining);
        CHECK(!bridge.accept(*o,entry) && source.occupied() && !gate.guest(entry));
        return *o;
    }
    void deliver(){
        mock::LobbyEnter_t event;
        CHECK(Callback::deliver(api.lastCall,&event));
        CHECK(!Callback::deliver(api.lastCall,&event));
    }
};

void hostChecks(){
    Client h(leader,1);
    h.host();
    auto& b=h.bridge;
    auto e=h.entry;
    CHECK(b.invite(e,leader,1)==Send::Denied && b.invite(e,0,2)==Send::Denied);
    CHECK(b.invite({testLobbyId,1,Access::Friends},pilot,3)==Send::Denied);
    CHECK(b.invite({testLobbyId,2},pilot,4)==Send::Denied);
    h.api.coop=false;
    CHECK(b.invite(e,pilot,5)==Send::Denied);
    h.api.coop=true;h.api.app=5;
    CHECK(b.invite(e,pilot,6)==Send::Denied);
    h.api.app=game;h.api.notFriend=pilot;
    CHECK(b.invite(e,pilot,7)==Send::Denied);
    h.api.notFriend=0;
    CHECK(!h.api.sends);
    h.api.sendOk=false;
    CHECK(b.invite(e,pilot,8)==Send::Failed);
    h.api.sendOk=true;
    CHECK(b.invite(e,pilot,8)==Send::Denied && h.api.sends==1);
    h.api.size=2;
    CHECK(h.gate.refresh(e) && !h.gate.host(e)->session().pilot(pilot));
    CHECK(b.invite(e,pilot,9)==Send::Denied && h.api.sends==1);
    h.api.size=1;
    CHECK(b.invite(e,pilot,10)==Send::Recorded);
    CHECK(b.invite(e,pilot,11)==Send::Denied && h.api.sends==2);
    CHECK(b.invite(e,pilot+1,12)==Send::Recorded);
    CHECK(b.invite(e,pilot+2,13)==Send::Recorded);
    CHECK(b.invite(e,pilot+3,14)==Send::Denied && h.api.sends==4);
    CHECK(h.gate.cancel(e,pilot+2));
    h.api.changeUser=true;
    CHECK(b.invite(e,pilot+3,15)==Send::SentUnrecorded && h.api.sends==5);
    CHECK(!h.gate.refresh(e) && !h.gate.host(e));
}

void guestChecks(){
    Client g(pilot,17);
    auto& b=g.bridge;
    CHECK(!b.matches(mock::GameLobbyJoinRequested_t{}));
    CHECK(!b.offer(mock::LobbyInvite_t{leader,testLobbyId,42},1));
    CHECK(!b.offer(mock::LobbyInvite_t{pilot,testLobbyId,game},2));
    CHECK(!b.offer(mock::LobbyInvite_t{leader,0,game},3));
    g.api.notFriend=leader;
    CHECK(!b.offer(mock::LobbyInvite_t{},4));
    g.api.notFriend=0;
    auto o=b.offer(mock::LobbyInvite_t{},5);
    CHECK(o && !b.offer(mock::LobbyInvite_t{},5) && !g.api.joins);
    CHECK(!b.matches(mock::GameLobbyJoinRequested_t{mock::CSteamID(testLobbyId),mock::CSteamID(leader+1)}));
    auto wrong=*o;
    ++wrong.host;
    CHECK(!b.accept(wrong,g.entry) && !b.cancel(wrong));
    CHECK(!b.accept(*o,{testLobbyId,17,Access::Friends}) && !b.accept(*o,{testLobbyId+1,17}));
    CHECK(!g.api.joins && b.cancel(*o) && !b.offer(mock::LobbyInvite_t{},5));
    g.api.joinOk=false;
    o=b.offer(mock::LobbyInvite_t{},6);
    CHECK(o && !b.accept(*o,g.entry) && !g.source.occupied());
    g.api.joinOk=true;
    ++g.entry.generation;
    g.api.proof=g.entry;
    auto old=g.accept(7);
    Id stale=g.api.lastCall;
    CHECK(b.cancel(old) && !g.source.occupied() && !g.gate.guest(g.entry));
    ++g.entry.generation;
    g.api.proof=g.entry;
    auto fresh=g.accept(8);
    mock::LobbyEnter_t event;
    CHECK(!Callback::deliver(stale,&event) && !b.cancel(old));
    CHECK(b.phase()==Phase::Joining && !g.gate.guest(g.entry));
    g.api.unauthenticated=leader;
    g.deliver();
    CHECK(b.phase()==Phase::Checking && !g.gate.guest(g.entry));
    CHECK(!b.ready({g.entry,pilot,leader,33}));
    g.api.unauthenticated=0;
    CHECK(b.refresh()==Phase::Joined && g.gate.guest(g.entry));
    CHECK(!b.ready({g.entry,pilot,leader,0}));
    CHECK(!b.ready({g.entry,pilot,pilot+1,33}));
    CHECK(!b.ready({{testLobbyId,17},pilot,leader,33}));
    CHECK(b.ready({g.entry,pilot,leader,33}));
    g.api.privateNow=false;
    CHECK(b.refresh()==Phase::Idle && !g.gate.guest(g.entry) && !b.cancel(fresh));
    CHECK(!g.source.occupied());
}

void subscription(){
    Client g(pilot,31);
    Id sequence=10;
    mock::LobbyInvite_t invite;
    mock::GameLobbyJoinRequested_t request;
    CHECK(!Invites::fire(&invite));
    {
        Events events(g.bridge,sequence);
        CHECK(Requests::fire(&request) && !events.takeRequested() && !events.pending());
        CHECK(Invites::fire(nullptr) && !events.pending());
        CHECK(Invites::fire(&invite));
        auto card=events.pending();
        CHECK(card && card->serial==11 && !events.takeRequested());
        auto other=request;
        other.m_steamIDFriend.value++;
        CHECK(Requests::fire(&other) && !events.takeRequested());
        CHECK(Requests::fire(&request) && events.takeRequested() && !events.takeRequested());
        CHECK(Invites::fire(&invite) && events.pending()==card && !g.api.joins);
        CHECK(g.bridge.cancel(*card) && !events.pending());
        CHECK(Invites::fire(&invite));
        auto next=events.pending();
        CHECK(next && next->serial>card->serial && !g.bridge.accept(*card,g.entry));
        CHECK(g.bridge.accept(*next,g.entry) && g.api.joins==1 && !events.pending());
        CHECK(!g.gate.guest(g.entry));
        g.deliver();
        CHECK(g.bridge.phase()==Phase::Joined);
        g.api.coop=false;
        CHECK(!g.bridge.ready({g.entry,pilot,leader,77}) && !g.gate.guest(g.entry));
        CHECK(!g.source.occupied());
    }
    CHECK(!Invites::fire(&invite) && !Requests::fire(&request));
}

void rejectResults(){
    for(unsigned fault=0;fault<14;++fault){
        Client g(pilot,11,fault!=13);
        g.accept();
        mock::LobbyEnter_t result;
        switch(fault){
        case 0: break; // I/O failure
        case 1: break; // null callback
        case 2: ++result.m_ulSteamIDLobby;break;
        case 3: result.m_EChatRoomEnterResponse=2;break;
        case 4: result.m_bLocked=false;break;
        case 5: g.api.me=pilot+1;break;
        case 6: g.api.host=pilot;break;
        case 7: g.api.size=1;break;
        case 8: g.api.size=5;break;
        case 9: g.api.coop=false;break;
        case 10: g.api.notFriend=leader;break;
        case 11: g.api.privateNow=false;break;
        case 12: g.api.app=0;break;
        case 13: break; // no independent privacy or authentication evidence
        }
        CHECK(Callback::deliver(g.api.lastCall,fault==1?nullptr:&result,fault==0));
        CHECK(g.bridge.phase()==Phase::Idle && !g.gate.guest(g.entry) && !g.source.occupied());
    }
    Id pending{};
    {
        Client g(pilot,3);
        g.accept();
        pending=g.api.lastCall;
    }
    CHECK(!Callback::deliver(pending,nullptr));
    Client direct(pilot,5);
    direct.entry.access=Access::Friends;
    direct.api.proof=direct.entry;
    direct.api.privateNow=false;
    CHECK(direct.source.select(direct.entry,pilot,leader));
    CHECK(!direct.bridge.offer(mock::LobbyInvite_t{},1));
    CHECK(direct.source.request(direct.entry,55) && !direct.api.joins && !direct.api.sends);
}

void sortie(unsigned n,Id generation){
    Client h(leader,generation);
    h.host();
    std::array<std::unique_ptr<Client>,3> guests;
    std::array<std::unique_ptr<LocalPair>,3> links;
    std::array<Bridge::Offer,3> offers{};
    for(unsigned i=0;i<n-1;++i){
        auto id=pilot+i;
        CHECK(h.bridge.invite(h.entry,id,i+1)==Send::Recorded && h.api.invitee==id);
        guests[i]=std::make_unique<Client>(id,generation*10+i+1);
        auto& g=*guests[i];
        g.api.size=n;
        CHECK(!g.api.joins);
        Id counter=0;
        Events events(g.bridge,counter);
        mock::LobbyInvite_t notice{leader,testLobbyId,game};
        CHECK(Invites::fire(&notice) && !g.api.joins);
        auto card=events.pending();
        CHECK(card && g.bridge.accept(*card,g.entry));
        offers[i]=*card;
        CHECK(g.api.joins==1);
    }
    h.api.size=n;
    h.api.unauthenticated=pilot;
    CHECK(!h.bridge.ready({h.entry,leader,pilot,1}));
    for(unsigned j=n-1;j>0;--j){
        auto& g=*guests[j-1];
        g.deliver(); // reverse call-result order
        CHECK(g.bridge.phase()==Phase::Joined && g.menu.page()==CoopMenu::Page::Entry);
    }
    h.api.unauthenticated=0;
    for(unsigned i=0;i<n-1;++i){
        auto& g=*guests[i];
        Id connection=generation*100+i;
        Route a{h.entry,leader,pilot+i,connection},b{g.entry,pilot+i,leader,connection};
        CHECK(h.bridge.ready(a) && g.bridge.ready(b));
        links[i]=std::make_unique<LocalPair>(a,h.gate,b,g.source,g.gate,g.menu);
        CHECK(links[i]->active() && !links[i]->guest.request());
    }
    auto* lobby=h.gate.host(h.entry);
    CHECK(lobby && lobby->session().size()==n);
    auto views=[&]{
        CHECK(h.menu.update(CoopMenu::project(*lobby,leader,h.gate.memberCount(h.entry))));
        for(unsigned i=0;i<n-1;++i){
            CHECK(links[i]->host.publish() && links[i]->pollGuest()==Event::View);
            CHECK(guests[i]->menu.state().viewer==pilot+i);
        }
    };
    views();
    CHECK(h.menu.open(A::Mission) && h.menu.selectMission(*lobby,7));
    CHECK(h.menu.open(A::Garage) && h.menu.equipHost(*lobby,91,3));
    views();
    auto verify=[](CoopLobby::Request r,Id gear,unsigned kits){return gear==r.pilot+20 && kits==2;};
    for(unsigned i=0;i<n-1;++i){
        auto& m=guests[i]->menu;
        CHECK(m.open(A::Garage));
        auto edit=m.equipGuest(pilot+i+20,2);
        CHECK(edit && links[i]->guest.equipment(*edit));
        CHECK(links[i]->pollHost(verify)==Event::Equipment);
        views();
    }
    for(unsigned i=0;i<n-1;++i){
        CHECK(!h.menu.enabled(A::Sortie));
        auto vote=guests[i]->menu.toggleReady();
        CHECK(vote && links[i]->guest.vote(*vote));
        CHECK(links[i]->pollHost(verify)==Event::Ready);
        views();
    }
    CHECK(h.menu.launch(*lobby,generation));
    CHECK(h.bridge.invite(h.entry,leader+4,55)==Send::Denied && h.api.sends==n-1);
    for(unsigned i=0;i<n-1;++i){
        auto& g=*guests[i];
        CHECK(links[i]->host.publish() && links[i]->pollGuest()==Event::Staged);
        CHECK(links[i]->pollGuest()==Event::Launch && !links[i]->pollGuest());
        CHECK(g.gate.guest(g.entry)->roster()==lobby->roster());
    }
    for(unsigned i=0;i<n-1;++i){
        links[i]->close();
        CHECK(guests[i]->bridge.cancel(offers[i]));
        CHECK(!guests[i]->source.occupied() && !guests[i]->gate.guest(guests[i]->entry));
    }
    h.api.size=1;
    CHECK(h.gate.left(h.entry,pilot) && !lobby->roster() && lobby->session().size()==1);
}
} // namespace

#include "coop_steam_garage_cases.hpp"
#include "coop_mission_launch_cases.hpp"
#include "coop_garage_system_cases.hpp"
#include "coop_restart_voice_cases.hpp"
#include "coop_mission_difficulty_cases.hpp"

int main(){
    for(unsigned n=2;n<=4;++n) garageSystems(n);
    restartVoice();
    for(unsigned n=2;n<=4;++n) missionLaunchCases(n);
    for(unsigned n=2;n<=4;++n) missionDifficultyCases(n);
    garageCases();
    hostChecks();
    guestChecks();
    subscription();
    rejectResults();
    for(Id round=1;round<=64;++round) for(unsigned n:{2u,3u,4u}) sortie(n,round);
    CHECK(Callback::registry.empty());
    std::puts("PASS mock SDK: register/unregister, 14 invalid results, cancelled/late callbacks, deferred auth, direct mode preserved");
    std::puts("PASS invitation -> control -> sortie: 192 rooms, 384 guest admissions, 2-4 pilots, no live SDK");
}
