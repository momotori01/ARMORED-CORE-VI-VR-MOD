#pragma once
#include "coop_invite_join.hpp"
#include "coop_menu.hpp"
#include "coop_messages.hpp"
#include <algorithm>

namespace ac6::control {
using Id=CoopInvite::Id;
using Input=std::span<const std::uint8_t>;

// Created from the local authenticated connection, never decoded from bytes.
// Both endpoints agree on a new nonzero connection ID on each (re)join.
// Their selected Steam entry generations can be different.
struct Route {
    CoopInvite::Entry entry;
    Id local,peer,connection;
    bool operator==(const Route&) const=default;
    bool valid() const {
        return entry.room && entry.generation && local && peer && local!=peer && connection;
    }
};
struct Transport {
    virtual ~Transport()=default;
    // Reliable ordered queue per route. Copy before returning, never call the
    // remote handler inline. False means no bytes queued, caller may retry.
    virtual bool enqueue(Route,Input)=0;
};
enum class Event { Rejected, Admission, Equipment, Ready, View, Staged, Launch, Recovery, Garage,
                   MissionProgress, MissionWait, EditWait, Declined, RestartQueued };
struct Receipt { CoopLobby::Request request; bool accepted; };

namespace detail {
enum class Kind : std::uint8_t { Join=1, Grant, Equipment, Ready, View, Launch, Recovery, Garage,
                                 Edit=9, Decision=10, MissionProgress=32, MissionRestart=33 };
inline Id get(Input p,unsigned offset){
    Id id{};
    for(unsigned i=0;i<8;++i) id|=Id(p[offset+i])<<(8*i);
    return id;
}
inline void put(std::span<std::uint8_t> p,unsigned offset,Id value){
    for(unsigned i=0;i<8;++i) p[offset+i]=std::uint8_t(value>>(8*i));
}

class Pipe {
    static constexpr unsigned header=48;
    Transport& wire;
    Id outgoing{},incoming{};
    // Only guest mission facts and status may fill an unseen hole after
    // the most recent control barrier. Never roll back the high-water mark.
    Id barrier{},lastRecovery{};
    std::uint64_t seen{},superseded{};
    // Low bit is the next route serial. Old checkpoint facts can arrive
    // backwards, but must never bridge a gap in the current attempt.
    void drainSuperseded(){
        while(superseded&1){
            superseded>>=1;
            ++incoming;
            seen=(seen<<1)|1;
        }
    }
    bool live=true;
protected:
    using Type=Kind;
    const Route route;
    explicit Pipe(Route r,Transport& transport):wire(transport),route(r){}
    // Used only after authenticating a return in read(). A skipped
    // predecessor can be the mission's final fact.
    bool gapBefore(Id serial) const {return serial>incoming && serial-incoming>1;}
    // Only after read<true> authenticated a complete mission fact for
    // the same deployment which the local checkpoint has superseded.
    // This accounts for transport only. Do not dispatch a mission event.
    bool discardProgress(Id serial){
        if(serial<=incoming){
            if(incoming-serial>=64) return false;
            seen|=UINT64_C(1)<<(incoming-serial);
        }else{
            if(serial-incoming>64) return false;
            superseded|=UINT64_C(1)<<(serial-incoming-1);
            drainSuperseded();
        }
        return true;
    }
    bool open() const {return live && route.valid();}
    bool send(Kind kind,Input body){
        if(!open() || outgoing==UINT64_MAX || body.size()>80) return false;
        std::array<std::uint8_t,header+80> packet{'A','C','6','C',1,std::uint8_t(kind)};
        put(packet,8,route.entry.room);
        put(packet,16,route.local);put(packet,24,route.peer);
        put(packet,32,route.connection);put(packet,40,outgoing+1);
        std::copy(body.begin(),body.end(),packet.begin()+header);
        if(!wire.enqueue(route,Input(packet).first(header+body.size()))) return false;
        ++outgoing;
        return true;
    }
    template<bool guest=false,class Apply>
    Event read(Route observed,Input p,Apply apply){
        if(!open() || observed!=route || p.size()<header || p.size()>header+80 ||
           p[0]!='A' || p[1]!='C' || p[2]!='6' || p[3]!='C' || p[4]!=1 || p[6] || p[7] ||
           get(p,8)!=route.entry.room || get(p,16)!=route.peer || get(p,24)!=route.local ||
           get(p,32)!=route.connection) return Event::Rejected;
        const auto serial=get(p,40);
        const auto kind=Kind(p[5]);
        const bool flexible=guest && (kind==Kind::MissionProgress || kind==Kind::Recovery);
        if(guest && kind==Kind::Recovery && serial<=lastRecovery) return Event::Rejected;
        if(serial<=incoming){
            if(!flexible || serial<=barrier || incoming-serial>=64 ||
               (seen&(UINT64_C(1)<<(incoming-serial)))) return Event::Rejected;
        }
        if(guest && serial>incoming && serial-incoming<=64 &&
           (superseded&(UINT64_C(1)<<(serial-incoming-1)))) return Event::Rejected;
        auto result=apply(kind,p.subspan(header));
        if(result!=Event::Rejected && result!=Event::MissionWait && result!=Event::EditWait){
            if constexpr(guest){
                if(serial>incoming){
                    auto delta=serial-incoming;
                    superseded=delta>=64?0:(superseded>>delta);
                    seen=delta>=64?0:(seen<<delta);
                    incoming=serial;
                }
                seen|=UINT64_C(1)<<(incoming-serial);
                if(!flexible){barrier=incoming;superseded=0;}
                else drainSuperseded();
                if(kind==Kind::Recovery) lastRecovery=serial;
            }else incoming=serial;
        }
        return result;
    }
public:
    Pipe(const Pipe&)=delete;
    void retire(){live=false;}
};

// Transmit only the viewer's own loadout. Never serialize C++ object padding,
// other pilots' loadout references, inventory or save data.
using View=std::array<std::uint8_t,68>;
inline View view(const CoopMenu::State& s){
    View b{};
    put(b,0,s.plan);put(b,8,s.mission);put(b,16,s.loadout);put(b,24,s.session);
    for(unsigned i=0;i<s.count && i<s.seats.size();++i){
        put(b,32+8*i,s.seats[i].pilot);
        if(s.seats[i].equipped) b[65]|=std::uint8_t(1u<<i);
        if(s.seats[i].ready) b[66]|=std::uint8_t(1u<<i);
    }
    b[64]=std::uint8_t(s.count);b[67]=std::uint8_t(s.complete);
    return b;
}
inline std::optional<CoopMenu::State> decode(Input b,Route r,const CoopInvite::Snapshot& s){
    if(b.size()!=View{}.size() || b[64]<2 || b[64]>4 || b[67]>1 ||
       (b[65]>>b[64]) || (b[66]>>b[64]) || (b[66]&1) || (b[66]&~b[65]) ||
       !s.loggedIn || s.entry!=r.entry || s.owner!=r.peer || s.local!=r.local ||
       s.count<b[64] || s.count>s.members.size() || !get(b,0) ||
       get(b,32)!=r.peer || (b[66] && !get(b,8))) return {};
    CoopMenu::State out{r.entry.room,r.local,get(b,0),get(b,8),get(b,16)};
    out.count=b[64];
    out.session=get(b,24);
    out.deployed=out.session!=0;
    out.complete=b[67] && s.count==out.count;
    bool self=false;
    for(unsigned i=0;i<4;++i){
        auto id=get(b,32+8*i);
        if(i>=out.count){if(id) return {};continue;}
        if(!id) return {};
        for(unsigned j=0;j<i;++j) if(id==out.seats[j].pilot) return {};
        bool verified=false;
        for(unsigned j=0;j<s.count;++j){
            const auto& m=s.members[j];
            if(m.id==id && m.authenticated && (id!=s.owner || m.friendConfirmed)) verified=true;
        }
        if(!verified) return {};
        out.seats[i]={id,bool(b[65]&(1u<<i)),bool(b[66]&(1u<<i))};
        if(id==r.local){
            if(bool(out.loadout)!=out.seats[i].equipped) return {};
            self=true;
        }
    }
    auto all=(1u<<out.count)-1;
    if(!self || (out.deployed && (!out.complete || b[65]!=all || b[66]!=all-1))) return {};
    return out;
}
} // namespace detail
} // namespace ac6::control
