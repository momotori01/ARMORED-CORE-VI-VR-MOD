#pragma once
#include "arm_trace_wire.hpp"
#include "voice_radio.hpp"

namespace ac6::streams {
using Id=CoopLobby::Id;
using Input=std::span<const std::uint8_t>;

// Immutable snapshot from the simulation owner. Copy one per thread.
// A temporary media disconnect never edits the deployed roster.
class Sortie {
    CoopLobby::Roster roster_;
    VoiceRoom voice_;
    Sortie(CoopLobby::Roster roster,VoiceRoom voice):roster_(roster),voice_(voice){}
    static std::optional<Sortie> checked(Id lobby,Id expected,Id self,
                                         std::optional<CoopLobby::Roster> roster){
        if(!lobby || self!=expected) return {};
        auto voice=VoiceRoom::from(roster,self,lobby);
        if(!voice) return {};
        return Sortie(*roster,*voice);
    }
public:
    static std::optional<Sortie> from(const CoopLobby& host,Id self){
        return checked(host.lobbyId(),host.session().participant(0),self,host.roster());
    }
    static std::optional<Sortie> from(const CoopGuest& guest,Id self){
        return checked(guest.lobbyId(),guest.localUser(),self,guest.roster());
    }
    bool operator==(const Sortie&) const=default;
    Id lobby() const {return voice_.lobby;}
    const CoopLobby::Roster& roster() const {return roster_;}
    const VoiceRoom& voice() const {return voice_;}
};

enum class Kind : std::uint8_t { Arms=1, Voice=2, Equipment=3 };

// Local transport events only. Both endpoints must have authenticated the
// same new generation before use. Never take a generation from a datagram.
struct Connection {
    Sortie sortie;
    Kind kind;
    Id remote,generation;
};

namespace detail {
template<Kind K,std::size_t N>
class Routes {
    static constexpr unsigned header=40;
    struct Peer {Id generation{};bool up{};};
    std::array<Peer,3> peers{};
    Sortie sortie;
    bool live=true;
    const VoiceRoom& room() const {return sortie.voice();}
    Id generation(Id who) const {
        auto slot=room().slot(who);
        return live && slot && peers[*slot].up?peers[*slot].generation:0;
    }
public:
    using Packet=std::array<std::uint8_t,header+N>;
    explicit Routes(Sortie s):sortie(s){}
    Routes(const Routes&)=delete;
    bool refresh(const std::optional<Sortie>& current){
        if(!current || *current!=sortie) live=false; // never resurrect a retired object
        return live;
    }
    bool active(Id peer) const {return generation(peer)!=0;}
    bool change(const Connection& e,bool up){
        if(!live || e.kind!=K || e.sortie!=sortie || !e.generation) return false;
        auto slot=room().slot(e.remote);
        if(!slot) return false;
        auto& p=peers[*slot];
        // A close arriving before the matching open retires that generation too.
        if(e.generation<p.generation || (e.generation==p.generation && (up || !p.up)))
            return false;
        p={e.generation,up};
        return true;
    }
    void close(){for(auto& p:peers) p.up=false;}
    template<class Send>
    bool send(Id to,Input body,Send&& transport) const {
        Id epoch=generation(to);
        if(!epoch || body.size()!=N) return false;
        Packet packet{'A','C','6','M',1,std::uint8_t(K),0,0};
        unsigned pos=8;
        for(Id id:{sortie.lobby(),room().self,to,epoch})
            for(unsigned i=0;i<8;++i) packet[pos++]=std::uint8_t(id>>(8*i));
        std::copy(body.begin(),body.end(),packet.begin()+header);
        return transport(to,packet);
    }
    Input unwrap(Id sender,Input packet) const {
        Id epoch=generation(sender);
        if(!epoch || packet.size()!=Packet{}.size() || packet[0]!='A' || packet[1]!='C' ||
           packet[2]!='6' || packet[3]!='M' || packet[4]!=1 || packet[5]!=std::uint8_t(K) ||
           packet[6] || packet[7]) return {};
        unsigned pos=8;
        for(Id id:{sortie.lobby(),sender,room().self,epoch})
            for(unsigned i=0;i<8;++i)
                if(packet[pos++]!=std::uint8_t(id>>(8*i))) return {};
        // Inner codecs still check their own type, session, plan and sequence.
        return packet.subspan(header);
    }
};
} // namespace detail

// Simulation thread. Send one pose per sample, even for OFF and tracking loss.
class Arms {
    using Link=armtrace::Link;
    using Time=armtrace::Time;
    using Routes=detail::Routes<Kind::Arms,Link::Packet{}.size()>;
    Routes routes;
    Link link;
    VoiceRoom peers;
public:
    using Packet=Routes::Packet;
    explicit Arms(const Sortie& s):routes(s),peers(s.voice()){
        link.bind(s.roster(),peers.self);
    }
    bool refresh(const std::optional<Sortie>& current){
        if(routes.refresh(current)) return true;
        link.bind({},0);
        return false;
    }
    bool change(const Connection& e,bool up){
        if(!routes.change(e,up)) return false;
        link.disconnectPeer(e.remote);
        return true;
    }
    template<class Send>
    unsigned publish(const armtrace::Frame& pose,Send&& send){
        auto body=link.encode(pose);
        if(!body) return 0;
        unsigned sent=0;
        for(unsigned i=0;i<peers.count;++i)
            if(routes.send(peers.peers[i],*body,send)) ++sent;
        return sent;
    }
    bool receive(Id sender,Input packet,Time now){
        return link.receive(sender,routes.unwrap(sender,packet),now);
    }
    void clearPose(Id sender){link.clearPose(sender);}
    armtrace::Frame sample(Id sender,Time now,const armtrace::Rigs& rigs){
        if(!routes.active(sender)) return {};
        return link.sample(sender,now,rigs);
    }
};

// Audio thread. Decorate the existing radio transport, leaving the mixer,
// one local damage filter, output device, and bounded polling loop intact.
template<class Device,class Transport>
class Voice {
    using Routes=detail::Routes<Kind::Voice,VoiceLink::Packet{}.size()>;
    struct Channel {
        Routes routes;
        Transport& raw;
        bool open(Id self,std::span<const Id> peers){return raw.open(self,peers);}
        void close(){routes.close();raw.close();}
        bool connected() const {return raw.connected();}
        bool send(Id to,Input body){
            return routes.send(to,body,[&](Id peer,const auto& p){return raw.send(peer,p);});
        }
        std::size_t receive(Id& sender,std::span<std::uint8_t> dst){
            typename Routes::Packet p{};
            auto n=raw.receive(sender,p);
            if(!n) return 0;
            if(n!=p.size()) return 1; // charge malformed input to the 12-poll budget
            auto body=routes.unwrap(sender,p);
            if(body.empty() || body.size()!=dst.size()) return 1;
            std::copy(body.begin(),body.end(),dst.begin());
            return body.size();
        }
    };
    Channel channel;
    VoiceRadio<Device,Channel> radio;
    bool live=true;
public:
    using Packet=Routes::Packet;
    Voice(const Sortie& s,std::uint32_t first,Device& device,Transport& transport)
        :channel{Routes(s),transport},radio(s.voice(),first,device,channel){}
    bool refresh(const std::optional<Sortie>& current){
        if(channel.routes.refresh(current)) return true;
        live=false;
        radio.stop();
        return false;
    }
    bool change(const Connection& e,bool up){
        if(!channel.routes.change(e,up)) return false;
        radio.disconnectPeer(e.remote);
        return true;
    }
    // Call only on a fresh local COM activation. Peer events cannot start audio.
    template<class Active>
    bool start(VoiceStatus state,Active active){return live && radio.start(state,active);}
    template<class Active>
    bool tick(VoiceStatus state,Active active){return live && radio.tick(state,active);}
    void stop(){channel.routes.close();radio.stop();}
};
} // namespace ac6::streams
