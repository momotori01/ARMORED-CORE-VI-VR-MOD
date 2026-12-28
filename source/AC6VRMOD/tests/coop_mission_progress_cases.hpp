#pragma once
#include "coop_mission_cases.hpp"
#include "coop_mission_progress.hpp"

namespace mission_cases::progress {
namespace wire=ac6::coopwire;
using Invite=ac6::CoopInvite;
constexpr Invite::Entry entry{77,3};
struct Source final:Invite::Source {
    Invite::Snapshot s{entry,2,1,true,true,{{{1,true,true},{2,true,true},{3,true,true},{4,true,true}}},2};
    Invite::Snapshot read() noexcept override {return s;}
};
struct Fixture {
    Source source;
    Invite local{source};
    Lobby room{1,77};
    M host;
    M::Attempt a{};
    M::GuestProgress guest{local,entry};
    M::ProgressBatch batch;
    Id tick{};
    bool start(unsigned n){
        source.s.count=n;
        return launch(room,n,10,a) && host.begin(room,a) &&
               local.entered({entry,1,1,2,true,true,true}) && bind();
    }
    bool bind(){
        auto p=wire::launch(room);
        auto* g=local.guest(entry);
        return p && g && wire::receiveLaunch(*g,1,a.session,a.sortie,*p) && guest.begin(a);
    }
    auto step(V view=V::Playing){return host.step(room,a,++tick,view,&batch);}
    auto packet(unsigned i=0){return wire::missionProgress(room,host,batch,i);}
    D receive(wire::Input p){return guest.receive(entry,1,a,p);}
    bool push(E event){return host.submit(room,a,event)==D::Queued;}
};

inline bool permutations(unsigned n){
    Fixture f;
    if(!f.start(n)) return false;
    const E events[]{{1,K::IceWorm,9},{2,K::Defeat,9,1,0},{3,K::WormFinal,8},
                     {4,K::Cleared},{5,K::Wave,1},{6,K::WormFinal,9},{7,K::Cleared}};
    const A actions[]{A::StartBoss,A::ScaleWave,A::EncounterComplete,A::MissionComplete};
    const Id seq[]{1,5,6,7};
    for(const E& e:events) if(!f.push(e)) return false;
    if(f.step(V::Movie) || f.packet() || f.step(V::Loading) || f.packet()) return false;
    std::array<wire::Packet,7> packets{};
    std::array<M::Command,4> commands{};
    unsigned seen=0;
    for(unsigned i=0;i<4;++i){
        auto c=f.step();
        if(!c || c->action!=actions[i] || c->sequence!=seq[i] ||
           c->copies!=(i==0?1u:i==1?(n==4?3u:2u):0u) || c->durability!=(n>=3?1.3f:1.f))
            return false;
        commands[i]=*c;
        for(unsigned j=0;j<f.batch.events().size();++j){
            auto p=f.packet(j);
            if(!p || seen>=packets.size() || f.batch.events()[j]!=events[seen]) return false;
            packets[seen++]=*p;
        }
        if(f.packet(unsigned(f.batch.events().size()))) return false;
    }
    if(seen!=7 || f.step() || f.packet()) return false;
    std::array<unsigned,7> order{0,1,2,3,4,5,6};
    unsigned cases=0;
    do{
        M::GuestProgress replay(f.local,entry);
        if(!replay.begin(f.a)) return false;
        for(unsigned i:order){
            if(replay.receive(entry,1,f.a,packets[i])!=D::Queued ||
               replay.receive(entry,1,f.a,packets[i])!=D::Duplicate) return false;
        }
        if(replay.step(f.a,1,V::Movie) || replay.step(f.a,1,V::Playing) ||
           replay.step(f.a,2,V::Loading) || replay.nextSequence()!=1) return false;
        for(unsigned j=0;j<4;++j){
            auto c=replay.step(f.a,j+3,V::Playing);
            const auto& h=commands[j];
            if(!c || c->attempt!=h.attempt || c->action!=h.action || c->boss!=h.boss ||
               c->ordinal!=h.ordinal || c->sequence!=h.sequence || c->copies!=h.copies ||
               c->durability!=h.durability || c->staggerResistance!=h.staggerResistance) return false;
        }
        auto retry=f.a;
        ++retry.number;
        if(replay.status()!=M::State::Complete || replay.nextSequence() || replay.begin(retry) ||
           replay.receive(entry,1,f.a,packets[6])!=D::Rejected) return false;
        ++cases;
    }while(std::next_permutation(order.begin(),order.end()));
    return cases==5040;
}

inline bool lifecycle(){
    Fixture f;
    if(!f.start(3) || !f.push({1,K::IceWorm,9}) || !f.step()) return false;
    auto first=f.packet();
    if(!first || f.guest.receive(entry,2,f.a,*first)!=D::Rejected ||
       f.guest.receive(entry,3,f.a,*first)!=D::Rejected ||
       f.guest.receive({77,2},1,f.a,*first)!=D::Rejected) return false;
    for(unsigned i=0;i<80;++i)
        if(f.receive(wire::Input(*first).first(i))!=D::Rejected) return false;
    std::array<std::uint8_t,81> longPacket{};
    std::copy(first->begin(),first->end(),longPacket.begin());
    if(f.receive(longPacket)!=D::Rejected) return false;
    for(unsigned i=0;i<80;++i){
        if((i>=32 && i<40) || (i>=56 && i<64)) continue; // other valid sequences / encounters
        auto bad=*first;
        bad[i]^=0x80;
        if(f.receive(bad)!=D::Rejected) return false;
    }
    auto unknown=*first;
    unknown[6]=0;
    if(f.receive(unknown)!=D::Rejected || f.receive(*first)!=D::Queued ||
       f.guest.step(f.a,1,V::Movie)) return false;
    auto bad=*first;
    bad[6]=std::uint8_t(K::TwoPhase);
    if(f.receive(bad)!=D::Conflict || f.guest.status()!=M::State::Aborted ||
       f.guest.step(f.a,2,V::Playing) || f.guest.begin(f.a)) return false;
    auto old=f.a;
    ++f.a.number;
    if(!f.host.begin(f.room,f.a) || f.packet() || !f.guest.begin(f.a) ||
       f.receive(*first)!=D::Rejected || !f.push({1,K::Wave,1}) || !f.step()) return false;
    auto current=f.packet();
    if(!current || f.receive(*current)!=D::Queued || f.guest.step(old,99,V::Playing)) return false;
    f.source.s.members[2].authenticated=false;
    if(f.guest.step(f.a,1,V::Movie) || f.guest.status()!=M::State::Detached ||
       f.guest.nextSequence() || f.receive(*current)!=D::Rejected) return false;
    f.source.s.members[2].authenticated=true;
    if(!f.local.refresh(entry) || !f.room.returnToGarage(f.a.session) ||
       !launch(f.room,3,11,f.a) || !f.host.begin(f.room,f.a) || !f.bind() ||
       f.receive(*current)!=D::Rejected) return false;
    f.local.leave(entry);
    return !f.guest.step(f.a,1,V::Playing) && f.guest.status()==M::State::Detached;
}

inline bool missing(){
    Fixture f;
    if(!f.start(2) || !f.push({1,K::IceWorm,1}) || !f.step()) return false;
    auto first=f.packet();
    if(!first || !f.push({2,K::WormFinal,1}) || !f.step()) return false;
    auto final=f.packet();
    if(!final || !f.push({3,K::Cleared}) || !f.step()) return false;
    auto clear=f.packet();
    if(!clear || f.receive(*first)!=D::Queued || f.receive(*clear)!=D::Queued ||
       !f.guest.step(f.a,1,V::Playing) || f.guest.step(f.a,2,V::Playing) ||
       f.guest.nextSequence()!=2 || f.receive(*final)!=D::Queued) return false;
    auto done=f.guest.step(f.a,3,V::Playing);
    if(!done || done->action!=A::EncounterComplete) return false;
    auto success=f.guest.step(f.a,4,V::Playing);
    return success && success->action==A::MissionComplete;
}
} // namespace mission_cases::progress
