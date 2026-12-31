#include "voice_steam.hpp"
#include "voice_tally.hpp"
#include <windows.h>
#include <array>
#include <cstring>
#include <new>
#include <utility>

// Windows x64, game's already initialized Steam API only.
// https://partner.steamgames.com/doc/sdk/api
// https://partner.steamgames.com/doc/api/ISteamNetworkingMessages
// https://partner.steamgames.com/doc/api/ISteamUser
// https://github.com/ValveSoftware/GameNetworkingSockets/blob/master/include/steam/steamnetworkingtypes.h
namespace ac6 {
namespace {
using UserId=std::uint64_t;
constexpr int channel=0x4163;
constexpr int unreliableNoDelay=1|4; // no Nagle, no delay
constexpr int resultOK=1;
constexpr std::size_t maxPacket=4096;
// Only the common public message prefix is needed. Steam owns the full
// object and releases it through SteamAPI_SteamNetworkingMessage_t_Release.
struct alignas(8) Identity { std::uint8_t storage[136]{}; };
struct Prefix {
    void* payload;
    std::int32_t length;
    std::uint32_t connection;
    Identity peer;
};
static_assert(sizeof(void*)==8 && sizeof(Identity)==136);
static_assert(offsetof(Prefix,length)==8 && offsetof(Prefix,peer)==16);

template<class F>
bool resolveProc(HMODULE module,const char* name,F& target){
    auto proc=GetProcAddress(module,name);
    if(!proc) return false;
    static_assert(sizeof(target)==sizeof(proc));
    std::memcpy(&target,&proc,sizeof(proc));
    return true;
}
}

struct VoiceSteam::State {
    HMODULE module{};
    void* user{};
    void* api{};
    UserId local{};
    std::array<UserId,3> roster{};
    std::array<Identity,3> identities{};
    ULONGLONG nextAccept{};

    void* (*steamUser)(){};
    bool (*loggedIn)(void*){};
    UserId (*current)(void*){};
    void (*setId)(Identity*,UserId){};
    UserId (*getId)(const Identity*){};
    bool (*accept)(void*,const Identity*){};
    bool (*disconnect)(void*,const Identity*,int){};
    int (*post)(void*,const Identity*,const void*,std::uint32_t,int,int){};
    int (*poll)(void*,int,void**,int){};
    void (*release)(void*){};

    bool load(){
        using Trouble=VoiceTally::Trouble;
        module=GetModuleHandleW(L"steam_api64.dll");
        int step=0;         // for the log: which one is not there, 0 the module
        const auto resolveProc=[&](HMODULE from,const char* name,auto& target){++step;return ac6::resolveProc(from,name,target);};
        void* (*messages)(){};
        if(!module ||
           !resolveProc(module,"SteamAPI_SteamUser_v021",steamUser) ||
           !resolveProc(module,"SteamAPI_ISteamUser_BLoggedOn",loggedIn) ||
           !resolveProc(module,"SteamAPI_ISteamUser_GetSteamID",current) ||
           !resolveProc(module,"SteamAPI_SteamNetworkingMessages_SteamAPI_v002",messages) ||
           !resolveProc(module,"SteamAPI_SteamNetworkingIdentity_SetSteamID64",setId) ||
           !resolveProc(module,"SteamAPI_SteamNetworkingIdentity_GetSteamID64",getId) ||
           !resolveProc(module,"SteamAPI_ISteamNetworkingMessages_AcceptSessionWithUser",accept) ||
           !resolveProc(module,"SteamAPI_ISteamNetworkingMessages_CloseChannelWithUser",disconnect) ||
           !resolveProc(module,"SteamAPI_ISteamNetworkingMessages_SendMessageToUser",post) ||
           !resolveProc(module,"SteamAPI_ISteamNetworkingMessages_ReceiveMessagesOnChannel",poll) ||
           !resolveProc(module,"SteamAPI_SteamNetworkingMessage_t_Release",release)){voiceTally().trouble(Trouble::Steam,step);return false;}
        user=steamUser();
        if(!valid()){signedOff();return false;}
        api=messages();
        if(!api) voiceTally().trouble(Trouble::Steam,step+1);
        return api!=nullptr;
    }
    void signedOff() const {voiceTally().trouble(VoiceTally::Trouble::SignedOff,!user || steamUser()!=user?1:!loggedIn(user)?2:3);}
    bool valid() const {
        // Asked for anew every time: when the game ends it puts Steam away while this thread still runs, and the old one must not be called then.
        return user && GetModuleHandleW(L"steam_api64.dll")==module && steamUser()==user &&
               loggedIn(user) && current(user)==local;
    }
    const Identity* allowed(UserId id) const {
        if(id) for(std::size_t i=0;i<roster.size();++i)
            if(roster[i]==id) return &identities[i];
        return nullptr;
    }
    void allowPending(){
        auto now=GetTickCount64();
        if(now<nextAccept) return;
        nextAccept=now+250;
        // Do not consume the game's callback queue. Only pending sessions
        // with a member of the authenticated roster may be accepted here.
        for(std::size_t i=0;i<roster.size();++i)
            if(roster[i]) accept(api,&identities[i]);
    }
};

VoiceSteam::VoiceSteam()=default;
VoiceSteam::~VoiceSteam(){close();}
bool VoiceSteam::connected() const {
    if(!state) return false;
    if(state->valid()) return true;
    state->signedOff();
    return false;
}
bool VoiceSteam::open(UserId local,std::span<const UserId> peers){
    close();
    if(!local || peers.empty() || peers.size()>3) return false;
    std::unique_ptr<State> fresh(new(std::nothrow) State{});
    if(!fresh) return false;
    fresh->local=local;
    for(std::size_t i=0;i<peers.size();++i){
        if(!peers[i] || peers[i]==local || fresh->allowed(peers[i])) return false;
        fresh->roster[i]=peers[i];
    }
    if(!fresh->load()) return false;
    for(std::size_t i=0;i<peers.size();++i){
        fresh->setId(&fresh->identities[i],peers[i]);
        if(fresh->getId(&fresh->identities[i])!=peers[i]) return false;
    }
    fresh->allowPending();
    state=std::move(fresh);
    return true;
}
void VoiceSteam::close(){
    if(state && state->valid()){
        for(std::size_t i=0;i<state->roster.size();++i)
            if(state->roster[i]) state->disconnect(state->api,&state->identities[i],channel);
    }
    state.reset();
}
bool VoiceSteam::send(UserId target,std::span<const std::uint8_t> bytes){
    if(!state || bytes.empty() || bytes.size()>maxPacket) return false;
    auto* remote=state->allowed(target);
    if(!remote) return false;
    if(!state->valid()){state.reset();return false;}
    const int result=state->post(state->api,remote,bytes.data(),static_cast<std::uint32_t>(bytes.size()),
                                 unreliableNoDelay,channel);
    if(result!=resultOK){
        voiceTally().refused(result);
        voiceTally().friendly(target,[&](VoiceNumbers::Friend& f){f.result=result;});
    }
    return result==resultOK;
}
std::size_t VoiceSteam::receive(UserId& source,std::span<std::uint8_t> bytes){
    source=0;
    if(!state || bytes.empty()) return 0;
    if(!state->valid()){state.reset();return 0;}
    state->allowPending();
    for(unsigned n=0;n<8;++n){
        void* message=nullptr;
        int count=state->poll(state->api,channel,&message,1);
        if(!message) return count==0?0:discarded;
        std::unique_ptr<void,decltype(state->release)> owned(message,state->release);
        if(count!=1) return discarded;
        Prefix m{};
        std::memcpy(&m,message,sizeof(m));
        UserId id=state->getId(&m.peer);
        if(!m.payload || m.length<=0 || std::size_t(m.length)>maxPacket ||
           std::size_t(m.length)>bytes.size()){
            if(state->allowed(id)) voiceTally().friendly(id,[](VoiceNumbers::Friend& f){++f.other;});
            continue;
        }
        if(!state->allowed(id)) continue;
        std::memcpy(bytes.data(),m.payload,std::size_t(m.length));
        source=id;
        return std::size_t(m.length);
    }
    // Eight rejections exhausted this poll. Returning zero here would let
    // the startup drain play stale audio queued behind the discarded messages.
    return discarded;
}
} // namespace ac6
