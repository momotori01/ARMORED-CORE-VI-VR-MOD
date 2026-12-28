#pragma once
#include "coop_lobby.hpp"
#include "voice_place.hpp"
#include "voice_tx.hpp"
#include "voice_rx.hpp"
#include "voice_chime.hpp"
#include "voice_tally.hpp"
#include <bit>
#include <optional>
#include <array>

namespace ac6 {
struct VoiceRoom {
    uint64_t self{},session{},sortie{};
    std::array<uint64_t,3> peers{};
    unsigned count{};
    uint64_t lobby{}; // shared by peers, also checked on every v2 datagram
    uint64_t voiceLease{}; // local admission lifetime, never taken from the wire
    // The number on the datagrams instead of `sortie`, the same for the whole lobby: a pilot in the garage and one in a
    // mission hear each other, while `sortie` still ends the consent here. 0: `sortie`.
    static constexpr uint64_t wholeLobby=1;
    uint64_t air{};
    uint64_t spoken() const {return air?air:sortie;}
    bool operator==(const VoiceRoom&) const=default;
    // The same squad on the same sortie of the same consent; somebody may have come or gone.
    bool continues(const VoiceRoom& before) const {
        return self==before.self && session==before.session && sortie==before.sortie &&
               air==before.air && lobby==before.lobby && voiceLease==before.voiceLease;
    }
    // Checked like a roster: one to three others, each once, not the own id.
    bool sound() const {
        if(!self || !session || !sortie || !count || count>peers.size()) return false;
        for(unsigned i=0;i<peers.size();++i){
            if(i>=count){if(peers[i]) return false;continue;}
            if(!peers[i] || peers[i]==self) return false;
            for(unsigned j=0;j<i;++j) if(peers[j]==peers[i]) return false;
        }
        return true;
    }
    // Everybody else has left it. Nothing is sent or played then (VoiceRadio::start).
    bool alone() const {return self && session && sortie && !count && peers==std::array<uint64_t,3>{};}
    // Only pass a current roster returned by CoopLobby or CoopGuest.
    static std::optional<VoiceRoom> from(const std::optional<CoopLobby::Roster>& roster,uint64_t local,
                                         uint64_t lobbyId=0){
        if(!roster || !local || !roster->sessionId || !roster->sortie ||
           roster->count<2 || roster->count>roster->members.size()) return {};
        VoiceRoom out{local,roster->sessionId,roster->sortie};
        out.lobby=lobbyId;
        for(unsigned i=0;i<roster->count;++i){
            auto id=roster->members[i];
            if(!id) return {};
            for(unsigned j=0;j<i;++j) if(roster->members[j]==id) return {};
            if(id!=local){
                if(out.count==out.peers.size()) return {};
                out.peers[out.count++]=id;
            }
        }
        if(out.count+1!=roster->count) return {};
        for(unsigned i=roster->count;i<roster->members.size();++i)
            if(roster->members[i]) return {};
        return out;
    }
    std::optional<unsigned> slot(uint64_t user)const{
        for(unsigned i=0;i<count && i<peers.size();++i)
            if(user && peers[i]==user) return i;
        return {};
    }
};

struct VoiceStatus {
    float pan{},volume{};  // `pan`: of a voice without a place, 0 is the middle of the head
    bool enabled{},heavy{},staggered{},down{};
    std::int64_t since{};  // with `down`: nanoseconds since the stop, by the clock of the cabin (VoicePower)
    std::int64_t stop{};   // and which stop that is
    // The lobby's part, filled in by the worker (VoiceExchange::levels) and by voice_lobby.hpp.
    bool lobby{};    // goes on without a microphone, too
    bool listen{};   // with `lobby`: the microphone is closed and nothing is sent: COM is off, or it opens soon
    uint8_t chime{}; // another number: play the sound of `chimeKind`
    VoiceChime::Kind chimeKind{};
    float own=1;                          // the own voice, 0..2
    std::array<float,3> gains{1,1,1};     // the others, by the slots of the room
    bool mute{};     // the others are not heard at all (VoicePanel::mute)
    VoicePlace place{};    // where the speakers of the panel are from the head; off: `pan`
    float idle{};    // the static of the own radio in a shutdown, filled in by VoiceRadio (voiceloud::idle)
};

// Fixed 20 ms datagrams. Signed little-endian 16 kHz PCM with independent
// block boundaries, so losing one packet cannot corrupt the next one.
// Peer identity comes exclusively from the transport, never the payload.
class VoiceLink {
    static constexpr uint32_t format=0x02435641u;
    VoiceRx rx;
    VoiceTx tx;
    VoiceEven even;             // the own voice is as loud as everybody's, before anything is done to it
    VoiceGain own;              // then the volume of the own row
    VoicePeak fits;
    VoiceRoom room;
    uint32_t sequence{};
    bool live{};
    // The own shutdown on what is heard here (`lobby` only): the same breakup, static, cut and return as on the own voice,
    // at the same time, and a lighter noise after it. This radio is in the own cabin: it breaks down with nobody speaking, too.
    VoiceTx ear{VoiceTx::heard};
    VoiceGain gate;
    VoiceSpeakers speakers;     // last: the voices and that static come out of the panel
    void receive(std::span<float> mono,const VoiceStatus& s){
        if(!s.lobby) return;
        ear.process(mono,true,false,false,s.down,s.since,s.stop,s.idle);
        gate.apply(mono,s.mute?0.f:1.f);
    }
    template<class T> static void put(uint8_t* out,T value){
        for(unsigned i=0;i<sizeof(T);++i) out[i]=uint8_t(value>>(8*i));
    }
    template<class T> static T get(const uint8_t* p){
        T v{};
        for(unsigned i=0;i<sizeof(T);++i) v|=T(p[i])<<(8*i);
        return v;
    }
public:
    using Mono=std::array<float,960>;
    using Stereo=std::array<float,1920>;
    // Keep the 24-byte prefix and PCM offsets stable. The v2 trailer carries
    // the full lobby ID, never the per-machine voiceLease. Reject v1 even if
    // the sender, session and plan happen to match a newly created lobby.
    static constexpr unsigned pcmEnd=24+640;
    using Packet=std::array<uint8_t,pcmEnd+8>;
    explicit VoiceLink(const VoiceRoom& members,uint32_t first=0):room(members),sequence(first){}
    VoiceFall fall()const{return tx.fall();}
    // The shutdown has cut the voices off, and nothing is sent. The switches stand as they stood.
    bool cut()const{return tx.fall()==VoiceFall::Cut;}
    // The radio opens, perhaps not for the first time: what the others said before it was closed is not played now.
    void begin(){rx.reset();}
    void disconnectPeer(uint64_t user){
        if(auto slot=room.slot(user)) rx.disconnect(*slot);
    }
    static std::optional<uint32_t> packetNumber(const VoiceRoom& target,std::span<const uint8_t> bytes){
        if(bytes.size()!=Packet{}.size() ||
           get<uint32_t>(bytes.data())!=format ||
           get<uint64_t>(&bytes[pcmEnd])!=target.lobby ||
           get<uint64_t>(&bytes[4])!=target.session || get<uint64_t>(&bytes[12])!=target.spoken()) return {};
        return get<uint32_t>(&bytes[20]);
    }
    bool ingest(uint64_t user,std::span<const uint8_t> bytes){
        auto slot=room.slot(user);
        if(!live || !slot) return false;
        auto number=packetNumber(room,bytes);
        if(!number) return false;
        Mono m{};
        std::array<int16_t,320> pcm;
        for(size_t n=0;n<pcm.size();++n) pcm[n]=std::bit_cast<int16_t>(get<uint16_t>(&bytes[24+n*2]));
        auto sample=[&](size_t n){return float(pcm[n])/32768.f;};
        for(unsigned i=0;i<320;++i){
            auto a=sample(i), b=i?sample(i-1):a,c=i==319?a:sample(i+1);
            m[i*3]=(2*a+b)/3;
            m[i*3+1]=a;
            m[i*3+2]=(2*a+c)/3;
        }
        voiceTally().friendly(user,[most=VoiceTally::loudest(m)](VoiceNumbers::Friend& f){++f.came;f.raw=(std::max)(f.raw,most);});
        return rx.push(*slot,*number,m,VoiceMark::on(pcm));
    }
    bool transmit(Mono& mono,VoiceStatus state,Packet& out){
        const bool speaks=state.enabled && !(state.lobby && state.listen);
        even.apply(mono);
        own.apply(mono,std::min(state.own,2.f));
        fits.apply(mono,.94f);
        tx.process(mono,speaks,state.heavy,state.staggered,state.down,state.since,state.stop);
        live=state.enabled;
        if(!live) rx.reset();
        // The last damaged block, with the click in it, still goes out.
        if(!speaks || tx.silent()){out.fill(0);return false;}
        put(out.data(),format);
        put(&out[pcmEnd],room.lobby);
        put(&out[4],room.session);put(&out[12],room.spoken());
        put(&out[20],sequence++);
        std::array<int16_t,320> voice;
        for(int i=0;i<320;++i){
            // Symmetric seven-tap low-pass before decimation. No history
            // from a previous talk burst is needed to decode a packet.
            constexpr int weight[]={1,6,15,20,15,6,1};
            float v=0;
            for(int k=0;k<7;++k) v+=weight[k]*mono[std::clamp(3*i+k-2,0,959)];
            voice[size_t(i)]=int16_t(std::lround(std::clamp(v/64.f,-1.f,1.f)*32767.f));
        }
        VoiceMark::put(voice);
        for(size_t i=0;i<voice.size();++i) put(&out[24+i*2],std::bit_cast<uint16_t>(voice[i]));
        return true;
    }
    void mix(Stereo& stereo,VoiceStatus state){
        bool heard=false;
        rx.render(stereo,state.place.on?0.f:state.pan,state.volume,state.enabled && live,state.gains,
                  [&](std::span<float> mono){heard=true;receive(mono,state);});
        if(!heard){Mono none{};receive(none,state);}    // VOL at 0: the shutdown takes its time all the same
        speakers.apply(stereo,state.place);
    }
    std::array<float,3> loudest() const {return rx.loudest();}
    std::array<VoiceRx::Count,3> counted(){return rx.counted();}
    std::array<VoiceRx::Evened,3> evened() const {return rx.evened();}
    VoiceRx::Evened spoken() const {return {even.level(),even.gain()};}      // of the own voice
};
} // namespace ac6
