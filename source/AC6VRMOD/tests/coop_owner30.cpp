// Diagnostic only. No game calls, object handles or output poses. A capture
// can label a model but cannot populate a simulation identity or assignment.
#include "coop_arms.hpp"
#include "coop_mission.hpp"
#include "coop_messages.hpp"
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <type_traits>
namespace {
using namespace ac6;
namespace ai=actor_identity;
namespace at=armtrace;
using Id=CoopLobby::Id;
using Route=control::Route;
#define CHECK(e) do{if(!(e)){std::fprintf(stderr,"owner line %d: %s\n",__LINE__,#e);std::exit(1);}}while(0)
// Deliberately overlap the guest IDs and loadout tokens with model codes.
constexpr Id self=900,first=8070,second=1010,room=405,session=55;
struct Capture {
    unsigned pid{},frame{},model{},drawGeneration{},drawTicket{},submission{},receipt{};
};
struct Scope {
    Route route;
    CoopMission::Attempt attempt;
    ai::Revision revision;
    Id statusTick{};
    bool operator==(const Scope&) const=default;
};
struct Binding {
    Id pilot{},controller{},actor{};
};
struct Assignment {
    Scope scope;
    std::array<Binding,3> seats;
    Id targetRig{},targetActor{};
};
static_assert(!std::is_convertible_v<Capture,Assignment>);
static_assert(!std::is_convertible_v<Capture,ai::Actor>);

// A consistency test on a three-seat fixture. No production adapter. Matching
// fields cannot authenticate data. Only independent fixture truth is used
// here, never a peer assertion or an actor inferred from a draw.
enum class Verdict { Missing, Stale, Ambiguous, WrongTarget, SyntheticConsistent };
Verdict inspect(const CoopLobby& host,const Scope& current,const ai::Snapshot& actors,
                const Assignment* mapping,Id localRig){
    if(!mapping) return Verdict::Missing;
    const auto roster=host.roster();
    const auto state=host.status();
    const auto& r=current.route;
    const auto& a=current.attempt;
    if(mapping->scope!=current || !r.valid() || !roster || !state ||
       r.entry.room!=host.lobbyId() || r.local!=host.session().participant(0) ||
       roster->count!=mapping->seats.size() || state->tick!=current.statusTick ||
       a.lobby!=r.entry.room || a.session!=roster->sessionId || a.sortie!=roster->sortie ||
       a.mission!=host.session().mission() || !a.number ||
       !ai::resolve(current.revision,actors))return Verdict::Stale;
    const Binding* source=nullptr;
    for(unsigned i=0;i<roster->count;++i){
        auto& seat=mapping->seats[i];
        if(seat.pilot!=roster->members[i] || !ai::valid(seat.controller) || !ai::valid(seat.actor))
            return Verdict::Ambiguous;
        for(unsigned j=0;j<i;++j){
            auto& prev=mapping->seats[j];
            if(prev.pilot==seat.pilot || prev.controller==seat.controller || prev.actor==seat.actor)
                return Verdict::Ambiguous;
        }
        bool found=false;
        for(auto& actor:actors.actors){
            if(actor.controller!=seat.controller && actor.instance!=seat.actor)continue;
            if(found || actor.revision!=current.revision ||
               actor.controller!=seat.controller || actor.instance!=seat.actor)
                return Verdict::Ambiguous;
            found=true;
        }
        if(!found)return Verdict::Ambiguous;
        if(seat.pilot==r.local && (actors.local.actor!=seat.actor || actors.local.controller!=seat.controller))
            return Verdict::WrongTarget;
        if(seat.pilot==r.peer){
            if(state->downMask&(1u<<i))return Verdict::Stale;
            source=&seat;
        }
    }
    if(!source || source->actor==actors.local.actor || source->controller==actors.local.controller ||
       source->actor!=mapping->targetActor || !ai::valid(localRig) || localRig!=mapping->targetRig)
        return Verdict::WrongTarget;
    return Verdict::SyntheticConsistent;
}

struct Fixture {
    CoopLobby host{self,room};
    CoopGuest guest{first,room,self};
    Scope scope{{{room,9},self,first,81},{room,session,0,7,1},{6,17,1'000'000},1};
    std::array<ai::Actor,3> machines{};
    Assignment left{},right{};
    Fixture(){
        CoopLobby::Member all[]={{self,true,true},{first,true,true},{second,true,true}};
        CHECK(host.sync(room,self,self,true,{all,1}) && host.invited(first,true,true) &&
              host.invited(second,true,true) && host.sync(room,self,self,true,all));
        CHECK(guest.sync(room,first,self,true,all));
        CHECK(host.selectMission(7) && host.equipHost(8070,2));
        for(auto id:{first,second})
            CHECK(host.equipGuest(id,{room,id,host.session().revision(),1},8070,2));
        auto plan=scope.attempt.sortie=host.session().revision();
        for(auto id:{first,second})CHECK(host.ready(id,{room,id,plan,2},true));
        CHECK(host.launch(plan,session));
        auto launch=coopwire::launch(host);
        CHECK(launch && coopwire::receiveLaunch(guest,self,session,plan,*launch));
        CHECK(host.resolve(session,plan,1,{}).accepted);
        auto recovery=coopwire::recovery(host);
        CHECK(recovery && coopwire::receiveRecovery(guest,self,*recovery));
        auto s=streams::Sortie::from(guest,first);
        auto h=streams::Sortie::from(host,self);
        CHECK(s && h && host.roster()==guest.roster());
        streams::Arms sender(*s);
        CHECK(sender.change({*s,streams::Kind::Arms,self,81},true));
        at::Exchange channel;
        at::Endpoint rx(*h,scope.route.entry,channel);
        CHECK(rx.change(scope.route,true) && rx.observe(host,scope.revision.ticket));
        at::Frame frame{1,1};frame.arm[0][0]=.4f;
        CHECK(sender.publish(frame,[&](Id member,const auto& packet){
            CHECK(member==self && packet.size()==96);
            return rx.receive(scope.route,packet,scope.revision.ticket);
        })==1);
        CHECK(host.roster()->members[1]==first && host.roster()->members[2]==second);
        // The same accepted sender, launch, status and arm bytes admit two
        // different assignments to the same two remote machines.
        left={scope,{{{self,51,71},{first,52,72},{second,53,73}}},91,72};
        right={scope,{{{self,51,71},{first,53,73},{second,52,72}}},92,73};
        machines={{{scope.revision,71,51,8070},{scope.revision,72,52,8070},
                   {scope.revision,73,53,8070}}};
    }
    ai::Snapshot scene()const{return {{scope.revision,51,71},machines,{}};}
    void test(){
        const auto ok=Verdict::SyntheticConsistent;
        auto check=[&](const Assignment& v){
            // The synthetic local rig table is independent of the assignment.
            Id rig=v.targetActor==72?91:v.targetActor==73?92:0;
            return inspect(host,scope,scene(),&v,rig);
        };
        CHECK(check(left)==ok && check(right)==ok && left.targetActor!=right.targetActor);
        CHECK(inspect(host,scope,scene(),nullptr,91)==Verdict::Missing);
        for(int i=0;i<22;++i){
            auto x=left;
            switch(i){
                case 0: ++x.scope.route.entry.room;break;
                case 1: ++x.scope.route.entry.generation;break;
                case 2: ++x.scope.route.connection;break;
                case 3: x.scope.route.peer=second;break;
                case 4: ++x.scope.attempt.session;break;
                case 5: ++x.scope.attempt.sortie;break;
                case 6: ++x.scope.attempt.number;break;
                case 7: ++x.scope.revision.generation;break;
                case 8: ++x.scope.revision.update;break;
                case 9: ++x.scope.revision.ticket;break;
                case 10: ++x.scope.statusTick;break;
                case 11: x.seats[1].controller=0;break;
                case 12: x.seats[1].actor=0;break;
                case 13: x.seats[1].actor=71;break;
                case 14: x.seats[1].controller=53;break;
                case 15: x.seats[1].pilot=second;break;
                case 16: x.seats[1].actor=8070;break;
                case 17: x.targetActor=71;break;
                case 18: x.targetActor=73;break;
                case 19: x.targetRig=0;break;
                case 20: ++x.scope.attempt.mission;break;
                case 21: x.seats[2].actor=72;break;
            }
            CHECK(check(x)!=ok);
        }
        CHECK(inspect(host,scope,scene(),&left,92)==Verdict::WrongTarget);
        auto duplicate=machines;
        duplicate[2].controller=52;
        auto data=scene();
        data.actors=duplicate;
        CHECK(inspect(host,scope,data,&left,91)==Verdict::Ambiguous);
        CHECK(host.returnToGarage(session) && check(left)==Verdict::Stale);
        std::puts("PASS mock Launch, Recovery and ARM receive: 2 indistinguishable assignments, missing + 25 rejections");
    }
    void replay(const char* path){
        std::ifstream in(path);
        std::string header;
        CHECK(std::getline(in,header) && header=="pid\tframe\tmodel\tdrawGeneration\tdrawTicket\tsubmission\treceiptMatch");
        unsigned count=0,receipts=0,collisions=0;
        Capture c;
        while(in>>std::ws && !in.eof()){
            CHECK(in>>c.pid>>c.frame>>c.model>>c.drawGeneration>>c.drawTicket>>c.submission>>c.receipt);
            CHECK(c.pid && c.frame && c.model && c.drawGeneration && c.drawTicket && c.submission && c.receipt<=1);
            for(auto& m:machines)m.model=c.model;
            // Deliberate counterexample, never an ID conversion. Even knowing
            // the model and the local controller does not break this symmetry.
            CHECK(inspect(host,scope,scene(),&left,91)==Verdict::SyntheticConsistent);
            CHECK(inspect(host,scope,scene(),&right,92)==Verdict::SyntheticConsistent);
            CHECK(inspect(host,scope,scene(),nullptr,0)==Verdict::Missing);
            collisions+=c.model==first || c.model==second;
            receipts+=c.receipt;++count;
        }
        CHECK(in.eof() && count);
        std::printf("PASS %u measured model labels, %u receipt matches, %u intentional ID overlaps, 0 attributable targets\n",
                    count,receipts,collisions);
    }
};
}
int main(int argc,char** argv){
    CHECK(argc==1 || argc==2);
    Fixture fixture;
    if(argc==2)fixture.replay(argv[1]);
    fixture.test();
}
