#pragma once
#include "coop_arms.hpp"
#include "coop_equipment.hpp"

namespace ac6 {template<class> class SteamGarage;}
namespace ac6::armtrace {
// Opt-in companion to Station. All calls run on the simulation thread.
// The local owner independently confirms the loaded mission and attempt.
// Neither an equipment slot nor a controller ID can be inferred from a pose.
class Signals {
    using Id=CoopLobby::Id;
    using Route=control::Route;
    using Station=equipment::Station;
    using Revision=actor_identity::Revision;
public:
    struct Run {
        Id mission{},attempt{};
        bool operator==(const Run&) const=default;
    };
    struct Seat {
        Revision revision;
        Id pilot{},controller{},machine{};
    };
    struct Scene {
        CoopInvite::Entry entry;
        Id session{},plan{},tick{};
        Run loaded;
        actor_identity::Snapshot actors;
        std::span<const Seat> seats;
    };
    // Verified locally against the actual armature and current equipment.
    // The ranges and current angles use Rig's anatomical coordinates.
    struct Skeleton {
        Revision revision;
        Id machine{},instance{};
        equipment::Layout layout{};
        Rigs rigs{};
    };
    // Frame-local joint overrides, never persistent bone writes. A missing
    // override leaves that side entirely to the base animation. No fingers,
    // weapon state or pad commands can be produced by this path.
    struct Layer {
        Revision revision{};
        Id machine{},skeleton{};
        std::array<std::optional<Angles>,2> joints{};
        std::optional<unsigned> switches; // unknown is distinct from confirmed OFF
        bool confirmedOff() const {return switches && !*switches;}
    };
    using Packet=std::array<std::uint8_t,40+streams::Arms::Packet{}.size()>;
private:
    Endpoint endpoint;
    Station& station;
    const Id localMachine;
    const Run run;
    struct Receipt {
        Station::Stamp stamp{};
        Time when{},sampled{};
        Id generation{},controller{},machine{},skeleton{};
        equipment::Layout layout{};
        Rigs rigs{};
    };
    std::array<Receipt,3> receipts{};
    Time staged{},published{};
    std::optional<Station::Stamp> stagedEquipment;
    bool live{};
    Id self() const {return endpoint.self();}
    const auto& roster() const {return endpoint.sortie.roster();}
    std::optional<Station::Stamp> stamp(Id who) const {
        if(!live || !endpoint.status) return {};
        auto result=station.stamp(endpoint.sortie,endpoint.entry,localMachine,who);
        if(!result || result->tick!=endpoint.status->tick) return {};
        return result;
    }
    void forget(Id who){
        if(auto i=endpoint.sortie.voice().slot(who)){
            endpoint.arms.clearPose(who);
            receipts[*i]={};
        }
    }
    // Never choose the nearest model. Require a one-to-one, current join
    // across the entire deployed roster and the simulation's actor table.
    Id controller(Id who,Revision current,const Scene& s,const Skeleton& target) const {
        namespace ai=actor_identity;
        if(!live || !endpoint.status || s.entry!=endpoint.entry || s.loaded!=run ||
           s.tick!=endpoint.status->tick || s.session!=roster().sessionId ||
           s.plan!=roster().sortie || s.seats.size()!=roster().count ||
           target.revision!=current || !ai::valid(target.instance) ||
           target.machine==localMachine || s.actors.local.actor!=localMachine ||
           station.sample(who)!=target.layout) return 0;
        auto snapshot=s.actors;
        snapshot.pose=nullptr;
        if(!ai::resolve(current,snapshot)) return 0;
        Id selected{};
        for(unsigned i=0;i<roster().count;++i){
            const auto& seat=s.seats[i];
            if(seat.revision!=current || seat.pilot!=roster().members[i] ||
               !ai::valid(seat.controller) || !ai::valid(seat.machine)) return 0;
            for(unsigned j=0;j<i;++j)
                if(s.seats[j].controller==seat.controller || s.seats[j].machine==seat.machine) return 0;
            unsigned hits=0;
            for(const auto& a:snapshot.actors){
                if(a.controller!=seat.controller && a.instance!=seat.machine) continue;
                if(a.controller!=seat.controller || a.instance!=seat.machine || ++hits!=1) return 0;
                if(seat.pilot==self()){
                    if(a.instance!=localMachine || a.controller!=snapshot.local.controller) return 0;
                }else if(a.relativeTo!=localMachine || a.relation!=ai::Relation::friendly) return 0;
            }
            if(!hits) return 0;
            if(seat.pilot==who && seat.machine==target.machine) selected=seat.controller;
        }
        return selected;
    }
    static Rigs usable(const Skeleton& target){
        auto rigs=target.rigs;
        if(rigs[0].binding==rigs[1].binding) return {};
        for(auto& rig:rigs) if(!rig.valid() || !actor_identity::valid(rig.binding)) rig={};
        return rigs;
    }
public:
    Signals(const streams::Sortie& f,CoopInvite::Entry e,Exchange& x,Station& gear,
            Id localActor,Run loaded)
        :endpoint(f,e,x),station(gear),localMachine(localActor),run(loaded),
         live(actor_identity::valid(localActor) && loaded.mission && loaded.attempt){}
    // Retire on departure or retry. Rebuild with new authenticated routes.
    template<class Member>
    bool observe(CoopInvite::Entry entry,const Member& m,Run loaded,Time now){
        if(!live || entry!=endpoint.entry || run!=loaded){
            endpoint.stop();
            return live=false;
        }
        const bool gear=station.refresh(entry,m);
        const bool arms=endpoint.observe(m,now);
        if(!gear || !arms){
            stagedEquipment.reset();
            for(unsigned i=0;i<roster().count;++i) forget(roster().members[i]);
        }
        return gear && arms;
    }
    bool change(const Route& r,bool up){
        if(!live || !endpoint.change(r,up)) return false;
        stagedEquipment.reset(); // never send a pre-reconnect pair on a new route
        forget(r.peer);
        return true;
    }
    Time requested() const {return endpoint.requested();}
private:
    template<class> friend class ac6::SteamGarage;
    std::optional<RestartHands> takeRestart(Time now,Id& serialNumber){
        if(!live || !endpoint.status) return {};
        return endpoint.channel.takeSeat(endpoint.lease,now,serialNumber);
    }
public:
    template<class Member>
    bool stage(const Member& m,const LocalControl& local){
        if(!live || !requested() || local.when!=requested()) return false;
        staged=local.when;
        stagedEquipment=stamp(self());
        // A pending equipment operation can withhold the remote overlay,
        // never cancel a valid local noncombat selection.
        auto input=local;
        if(input.actor!=localMachine) input.controllable=false;
        return endpoint.stage(m,input);
    }
    // Send once per confirmed pair. Missing XR/pad output, a stale pair,
    // and a change between stage and publish must not synthesize OFF.
    template<class Member,class Send>
    unsigned publish(const Member& m,Time now,Send send){
        if(!stagedEquipment || stamp(self())!=stagedEquipment || staged<=published ||
           !endpoint.active(self(),now) || m.status()!=endpoint.status ||
           streams::Sortie::from(m,self())!=endpoint.sortie) return 0;
        auto sample=endpoint.channel.result(endpoint.lease);
        if(!sample.confirmed || sample.when!=staged || std::abs(now-staged)>=gap) return 0;
        published=staged;
        Packet out{'A','C','6','S',1};
        control::detail::put(out,8,run.mission);
        control::detail::put(out,16,run.attempt);
        control::detail::put(out,24,stagedEquipment->tick);
        control::detail::put(out,32,stagedEquipment->sequence);
        return endpoint.arms.publish(sample.pose,[&](Id peer,const auto& bytes){
            std::copy(bytes.begin(),bytes.end(),out.begin()+40);
            return send(peer,out);
        });
    }
    // One authenticated datagram. The embedded Arms codec still checks
    // room, sender, recipient, connection generation, plan and replay floor.
    bool receive(const Route& r,streams::Input p,Revision current,const Scene& s,const Skeleton& target){
        auto expected=stamp(r.peer);
        if(!expected || p.size()!=Packet{}.size() || p[0]!='A' || p[1]!='C' || p[2]!='6' ||
           p[3]!='S' || p[4]!=1 || p[5] || p[6] || p[7] ||
           control::detail::get(p,8)!=run.mission || control::detail::get(p,16)!=run.attempt ||
           control::detail::get(p,24)!=expected->tick ||
           control::detail::get(p,32)!=expected->sequence) return false;
        Id owner=controller(r.peer,current,s,target);
        if(!owner || !endpoint.route(r) ||
           endpoint.generations[*endpoint.sortie.voice().slot(r.peer)]!=r.connection) return false;
        auto& last=receipts[*endpoint.sortie.voice().slot(r.peer)];
        if(last.when && (last.controller!=owner || last.generation!=current.generation ||
            last.machine!=target.machine || last.skeleton!=target.instance ||
            last.layout!=target.layout)) forget(r.peer);
        if(!endpoint.receive(r,p.subspan(40),current.ticket)) return false;
        last={*expected,current.ticket,current.ticket,current.generation,
            owner,target.machine,target.instance,target.layout,usable(target)};
        return true;
    }
    // Call even when updates are missing. Replace the layer each pair,
    // immediately before composing the verified target's base animation.
    void project(Id who,Revision current,const Scene& s,const Skeleton& target,Layer& dst){
        dst={};
        auto index=endpoint.sortie.voice().slot(who);
        if(!index) return;
        auto& received=receipts[*index];
        Time now=current.ticket;
        if(!received.when || now<received.sampled || now-received.when>=Link::expiry ||
           !endpoint.active(who,now) || received.stamp!=stamp(who) ||
           received.generation!=current.generation || received.machine!=target.machine ||
           received.skeleton!=target.instance || controller(who,current,s,target)!=received.controller){
            forget(who);
            return;
        }
        auto rigs=usable(target);
        for(unsigned i=0;i<2;++i){
            auto& bound=received.rigs[i];
            if(!bound.binding || bound.binding!=rigs[i].binding ||
               bound.low!=rigs[i].low || bound.high!=rigs[i].high) rigs[i]=bound={};
        }
        received.sampled=now;
        auto pose=endpoint.sample(who,now,rigs);
        dst.revision=current;
        dst.machine=target.machine;
        dst.skeleton=target.instance;
        dst.switches=pose.enabled;
        for(unsigned i=0;i<2;++i) if(pose.driven&(1u<<i)) dst.joints[i]=pose.arm[i];
    }
};
} // namespace ac6::armtrace
