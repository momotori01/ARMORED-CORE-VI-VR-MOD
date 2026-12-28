#pragma once
#include "arm_trace.hpp"
#include "coop_lobby.hpp"

namespace ac6::armtrace {
// One link per deployed local pilot, on the simulation thread. Send the
// already delayed pose. Receivers apply their own rig bounds, never another
// wait. No finger data, inputs, rig parameters or damage commands.
class Link {
public:
    using Id=CoopLobby::Id;
    using Packet=std::array<std::uint8_t,56>;
    using Input=std::span<const std::uint8_t>;
    static constexpr Time expiry=250'000'000;
    // Caller has retired the authenticated connection generation. Keeping
    // its pose or sequence floor would contaminate the next connection.
    void disconnectPeer(Id user){
        if(auto* peer=find(user)) *peer={};
    }
    // A shutdown ends this pose, not the connection's replay protection.
    void clearPose(Id user){
        if(auto* peer=find(user)){
            peer->received=0;
            peer->target=peer->output={};
        }
    }
    bool bind(const std::optional<CoopLobby::Roster>& roster,Id self){
        if(!roster || !self || !roster->sessionId || !roster->sortie ||
           roster->count<2 || roster->count>4) return stop();
        bool present=false;
        for(unsigned i=0;i<4;++i){
            Id id=roster->members[i];
            if((i<roster->count)!=(id!=0)) return stop();
            if(id==self) present=true;
            for(unsigned j=0;j<i;++j) if(id && id==roster->members[j]) return stop();
        }
        if(!present) return stop();
        if(*roster!=room || self!=local){
            peers={};sequence=0;room=*roster;local=self;
        }
        live=true;
        return true;
    }
    std::optional<Packet> encode(const Frame& frame){
        if(!live || sequence==UINT64_MAX || frame.enabled>both || (frame.driven&~frame.enabled)) return {};
        // Version 2: the angles of arm_trace.hpp are a swing from the hanging arm.
        Packet p{'A','C','6','T',2,std::uint8_t(frame.enabled),std::uint8_t(frame.driven),0};
        unsigned offset=8;
        for(Id field:{room.sessionId,room.sortie,local,sequence+1})
            for(unsigned i=0;i<8;++i) p[offset++]=std::uint8_t(field>>(8*i));
        for(unsigned side=0;side<2;++side) if(frame.driven&(1u<<side)){
            if(!detail::valid(frame.arm[side])) return {};
            for(unsigned j=0;j<4;++j){
                // Offset signed ticks, 0.0001 rad each. Zero bytes reserved for absent arms.
                unsigned ticks=unsigned(32768+std::lround(frame.arm[side][j]*10000.f));
                unsigned pos=40+side*8+j*2;
                p[pos]=std::uint8_t(ticks);
                p[pos+1]=std::uint8_t(ticks>>8);
            }
        }
        ++sequence;
        return p;
    }
    bool receive(Id sender,Input p,Time now){
        auto* peer=find(sender);
        if(!peer || now<=0 || now<peer->received || now<peer->sampled ||
           p.size()!=Packet{}.size() || p[0]!='A' || p[1]!='C' || p[2]!='6' || p[3]!='T' ||
           p[4]!=2 || p[5]>both || (p[6]&~p[5]) || p[7]) return false;
        auto get=[&](unsigned offset){
            Id value=0;
            for(unsigned i=0;i<8;++i) value|=Id(p[offset+i])<<(8*i);
            return value;
        };
        Id serial=get(32);
        if(get(8)!=room.sessionId || get(16)!=room.sortie || get(24)!=sender ||
           serial<=peer->serial) return false;
        Frame target{p[5],p[6]};
        for(unsigned side=0;side<2;++side){
            for(unsigned j=0;j<4;++j){
                unsigned pos=40+side*8+j*2;
                int raw=int(p[pos])+(int(p[pos+1])<<8);
                if(!(target.driven&(1u<<side))){
                    if(raw) return false;
                    continue;
                }
                int ticks=raw-32768;
                if(std::abs(ticks)>31416) return false;
                target.arm[side][j]=std::clamp(float(ticks)*.0001f,-pi,pi);
            }
        }
        if(now-peer->received>=expiry) peer->output={};
        peer->output.driven&=target.driven;
        peer->target=target;
        peer->serial=serial;
        peer->received=now;
        return true;
    }
    Frame sample(Id sender,Time now,const Rigs& rigs){
        auto* peer=find(sender);
        if(!peer || !peer->received || now<peer->received || now<peer->sampled) return {};
        if(now-peer->received>=expiry){
            peer->output={};
            peer->sampled=now;
            return {};
        }
        Time dt=peer->sampled?std::min(gap,now-peer->sampled):0;
        Frame result{peer->target.enabled};
        for(unsigned i=0;i<2;++i){
            auto bit=1u<<i;
            if(!(peer->target.driven&bit)) continue;
            const bool keep=(peer->output.driven&bit)!=0;
            // A missing or replaced rig must see a fresh target. Drop only
            // this side, retaining the sender's switch levels and serial.
            if(!rigs[i].valid() || (keep && peer->binding[i]!=rigs[i].binding)){
                peer->target.driven&=~bit;
                continue;
            }
            result.arm[i]=keep?peer->output.arm[i]:rigs[i].current;
            detail::approach(result.arm[i],peer->target.arm[i],rigs[i],dt);
            result.driven|=bit;
            peer->binding[i]=rigs[i].binding;
        }
        peer->sampled=now;
        return peer->output=result;
    }
private:
    struct Peer {
        Id serial{};
        Time received{},sampled{};
        Frame target{},output{};
        std::array<Id,2> binding{};
    };
    CoopLobby::Roster room{};
    Id local{},sequence{};
    bool live{};
    std::array<Peer,4> peers{};
    bool stop(){
        live=false;
        // Keep high-water marks on a temporary loss of the same roster.
        for(auto& peer:peers){peer.received=peer.sampled=0;peer.target=peer.output={};}
        return false;
    }
    Peer* find(Id sender){
        if(live && sender && sender!=local)
            for(unsigned i=0;i<room.count;++i) if(room.members[i]==sender) return &peers[i];
        return nullptr;
    }
};
} // namespace ac6::armtrace
