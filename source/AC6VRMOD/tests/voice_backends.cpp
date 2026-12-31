// Compile as a standalone test, without linking the production backends.
// Every WinMM call and Steam module lookup below resolves to a local function.
#include <windows.h>
#include <mmsystem.h>
#include <objbase.h>
#include <mmreg.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>
#include <cstring>
#include <deque>
#include <cstdio>
#include <cstdlib>
#include "voice_radio.hpp"
#include "voice_device.hpp"
#define ENSURE(x) do{if(!(x)){std::fprintf(stderr,"backend line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)
namespace fake {
using Id=std::uint64_t;
using Packet=ac6::VoiceLink::Packet;
int marker;
bool denied{},lost{},logged=true,missing{},full{};
enum class Abort { None, QuerySpeaker, QueryMic, Speaker, Mic, Queued, Started };
Abort cancelAt{};
bool selected=true,unsupportedIn{},unsupportedOut{},resetFail{};
unsigned queries{},micOpens{},speakerOpens{},resets{};
void reached(Abort point){if(cancelAt==point) selected=false;}
unsigned starts{},speakers{},stops{},sends{},plays{},released{},channels{},queued{};
std::deque<WAVEHDR*> inputs;
std::array<WAVEHDR*,ac6::VoiceQueue::kMost> outputs{};
std::array<Packet,3> sent{};
float left{},right{};
MMRESULT playOpen(HWAVEOUT* h,UINT id,const WAVEFORMATEX* f,DWORD_PTR,DWORD_PTR,DWORD flags){
    ENSURE(f->nSamplesPerSec==48000 && f->nChannels==2 && f->wBitsPerSample==16);
    ENSURE(id==WAVE_MAPPER);
    if(flags==WAVE_FORMAT_QUERY){
        ENSURE(!h);++queries;reached(Abort::QuerySpeaker);
        return unsupportedOut?WAVERR_BADFORMAT:0;
    }
    ENSURE(h && flags==CALLBACK_NULL);++speakerOpens;reached(Abort::Speaker);
    *h=reinterpret_cast<HWAVEOUT>(&marker);++speakers;return 0;
}
MMRESULT micOpen(HWAVEIN* h,UINT id,const WAVEFORMATEX* f,DWORD_PTR,DWORD_PTR,DWORD flags){
    ENSURE(f->nSamplesPerSec==48000 && f->nChannels==1 && f->wBitsPerSample==16);
    ENSURE(id==WAVE_MAPPER);
    if(flags==WAVE_FORMAT_QUERY){
        ENSURE(!h);++queries;reached(Abort::QueryMic);
        return unsupportedIn?WAVERR_BADFORMAT:0;
    }
    ENSURE(h && flags==CALLBACK_NULL);++micOpens;reached(Abort::Mic);
    if(denied) return MMSYSERR_ERROR;
    *h=reinterpret_cast<HWAVEIN>(&marker);return 0;
}
unsigned plugged=1;
UINT mics(){return plugged;}
MMRESULT prepare(void*,WAVEHDR* b,UINT){
    b->dwFlags=WHDR_PREPARED;return 0;
}
MMRESULT unprepare(void*,WAVEHDR* b,UINT){
    ENSURE(!(b->dwFlags&WHDR_INQUEUE));b->dwFlags=0;return 0;
}
MMRESULT add(HWAVEIN,WAVEHDR* b,UINT){
    if(lost) return MMSYSERR_ERROR;
    ENSURE(b->dwBufferLength==1920 && (b->dwFlags&WHDR_PREPARED));
    b->dwFlags=WHDR_PREPARED|WHDR_INQUEUE;
    inputs.push_back(b);
    if(inputs.size()==4) reached(Abort::Queued);
    return 0;
}
MMRESULT start(HWAVEIN){ENSURE(inputs.size()==4);++starts;reached(Abort::Started);return 0;}
void complete(short value,bool partial=false){
    ENSURE(!inputs.empty());
    auto* b=inputs.front();inputs.pop_front();
    // A tone of 250 Hz, that high: a value that stands still is no voice (voice_even.hpp).
    for(int i=0;i<960;++i) reinterpret_cast<short*>(b->lpData)[i]=short(i/96%2?value:-value);
    b->dwBytesRecorded=partial?960:1920;
    b->dwFlags=WHDR_PREPARED|WHDR_DONE;
}
MMRESULT write(HWAVEOUT,WAVEHDR* b,UINT){
    ENSURE(b->dwBufferLength==3840 && !(b->dwFlags&WHDR_INQUEUE));
    const auto* p=reinterpret_cast<const short*>(b->lpData);
    left=float(p[1308]);right=float(p[1309]);++plays;       // where the tone of complete() is up, 10 ms later than it came in
    if(full){
        ENSURE(queued<outputs.size());outputs[queued++]=b;
        b->dwFlags=WHDR_PREPARED|WHDR_INQUEUE;
    }
    return 0;
}
MMRESULT resetIn(HWAVEIN){
    for(auto* b:inputs) b->dwFlags=WHDR_PREPARED;
    inputs.clear();return 0;
}
MMRESULT resetOut(HWAVEOUT){
    ++resets;
    if(resetFail){resetFail=false;return MMSYSERR_ERROR;}
    while(queued) outputs[--queued]->dwFlags=WHDR_PREPARED;
    return 0;
}
MMRESULT closeIn(HWAVEIN){++stops;return 0;}
MMRESULT closeOut(HWAVEOUT){--speakers;return 0;}
HMODULE module(LPCWSTR){return missing?nullptr:reinterpret_cast<HMODULE>(&marker);}
ULONGLONG clockMs(){return 100;}
// What this PC plays while the test runs is no part of it: Windows does not give it, and the radio goes by the voices alone.
unsigned mixes{};
HRESULT noMix(REFCLSID,IUnknown*,DWORD,REFIID,void**){++mixes;return E_NOTIMPL;}
FARPROC symbol(HMODULE,LPCSTR);
}
#define waveInOpen fake::micOpen
#define waveInGetNumDevs fake::mics
#define waveOutOpen fake::playOpen
#define waveInPrepareHeader fake::prepare
#define waveOutPrepareHeader fake::prepare
#define waveInUnprepareHeader fake::unprepare
#define waveOutUnprepareHeader fake::unprepare
#define waveInAddBuffer fake::add
#define waveInStart fake::start
#define waveOutWrite fake::write
#define waveInReset fake::resetIn
#define waveOutReset fake::resetOut
#define waveInClose fake::closeIn
#define waveOutClose fake::closeOut
#define GetModuleHandleW fake::module
#define GetProcAddress fake::symbol
#define GetTickCount64 fake::clockMs
#define CoCreateInstance fake::noMix
#include "../src/voice_device.cpp"
#include "../src/voice_steam.cpp"

namespace fake {
using Identity=ac6::Identity;
using Message=ac6::Prefix;
Message message{};
Packet incoming{};
bool pending{};
void* api(){return &marker;}
bool away{};        // the game has put Steam away: it hands out nothing more, and nothing of it may be called
void* user(){return away?nullptr:&marker;}
bool login(void*){ENSURE(!away);return logged;}
Id current(void*){ENSURE(!away);return 10;}
void set(Identity* a,Id id){std::memcpy(a->storage,&id,sizeof(id));}
Id get(const Identity* a){Id id;std::memcpy(&id,a->storage,sizeof(id));return id;}
bool accept(void*,const Identity* a){ENSURE(get(a)>=20 && get(a)<=40);return true;}
bool disconnect(void*,const Identity*,int c){ENSURE(!away && c==0x4163);++channels;return true;}
int answer=1;       // what Steam says to a message
int post(void*,const Identity* a,const void* data,std::uint32_t size,int flags,int channel){
    ENSURE(size==Packet{}.size() && flags==5 && channel==0x4163);
    if(answer!=1) return answer;
    auto slot=sends%3;
    ENSURE(get(a)==20+10*slot);
    std::memcpy(sent[slot].data(),data,size);++sends;
    return 1;
}
int poll(void*,int channel,void** p,int n){
    ENSURE(channel==0x4163 && n==1);
    if(!pending) return 0;
    pending=false;*p=&message;return 1;
}
void release(void* p){ENSURE(p==&message);++released;}
template<class F> FARPROC cast(F func){
    FARPROC p{};static_assert(sizeof(p)==sizeof(func));
    std::memcpy(&p,&func,sizeof(p));return p;
}
FARPROC symbol(HMODULE h,LPCSTR name){
    ENSURE(h==module(nullptr));
#define MAP(label,fn) if(!std::strcmp(name,"SteamAPI_" label)) return cast(&fn)
    MAP("SteamUser_v021",user);
    MAP("ISteamUser_BLoggedOn",login);
    MAP("ISteamUser_GetSteamID",current);
    MAP("SteamNetworkingMessages_SteamAPI_v002",api);
    MAP("SteamNetworkingIdentity_SetSteamID64",set);
    MAP("SteamNetworkingIdentity_GetSteamID64",get);
    MAP("ISteamNetworkingMessages_AcceptSessionWithUser",accept);
    MAP("ISteamNetworkingMessages_CloseChannelWithUser",disconnect);
    MAP("ISteamNetworkingMessages_SendMessageToUser",post);
    MAP("ISteamNetworkingMessages_ReceiveMessagesOnChannel",poll);
    MAP("SteamNetworkingMessage_t_Release",release);
#undef MAP
    return nullptr;
}
// What went out last comes from a friend. `sound`: with the sound of that one.
void loopback(Id from,const Packet* sound=nullptr){
    incoming=sent[0];
    if(sound) std::copy_n(sound->begin()+24,640,incoming.begin()+24);
    message.payload=incoming.data();message.length=static_cast<int>(incoming.size());
    set(&message.peer,from);pending=true;
}
}
int main(){
    using namespace fake;
    ac6::VoiceRoom room{10,3,4,{20,30,40},3,8,1};
    ac6::VoiceDevice device;
    ac6::VoiceSteam transport;
    ac6::VoiceRadio radio(room,100,device,transport);
    constexpr ac6::VoiceStatus on{-.5f,.9f,true};
    auto run=[&]{return radio.tick(on,[]{return true;});};
    // Each of them says in the log why there is no voice (voice_tally.hpp).
    using Trouble=ac6::VoiceTally::Trouble;
    std::uint64_t clock=0;
    const auto why=[&](Trouble what,int code){
        const auto f=ac6::voiceTally().fault(clock+=60000);
        return f && f->what==what && f->code==int(code);
    };
    missing=true;
    ENSURE(!radio.start(on) && !speakers && !starts);
    ENSURE(why(Trouble::Steam,0));
    missing=false;logged=false;
    ENSURE(!radio.start(on) && !speakers && why(Trouble::SignedOff,2));
    logged=true;unsupportedOut=true;
    ENSURE(!radio.start(on) && !speakers && why(Trouble::Headphones,WAVERR_BADFORMAT));
    unsupportedOut=false;channels=0;denied=true;
    ENSURE(!radio.start(on) && !speakers && !starts && !sends && channels==3);
    ENSURE(why(Trouble::Microphone,MMSYSERR_ERROR));
    denied=false;
    ENSURE(radio.start(on) && starts==1 && speakers==1);
    ENSURE(run() && !sends && plays==1); // empty input ring
    complete(13000,true);
    ENSURE(run() && !sends && plays==2); // partial driver block
    complete(1000);complete(2000);complete(4000);
    ENSURE(run() && sends==3 && inputs.size()==4);
    ENSURE(sent[0]==sent[1] && sent[0]==sent[2]);
    ENSURE(mixes==1 && !device.plays());
    // The newest block only, a little louder, and 10 ms later than it came in (VoiceClean): nothing of the two before it is in front of it.
    const auto value=[&](size_t i){return std::abs(int(std::int16_t(sent[0][24+2*i]|sent[0][25+2*i]<<8)));};
    for(size_t i=0;i<150;++i) ENSURE(value(i)<40);
    for(size_t i=160+16;i<320;i+=32) ENSURE(value(i)>=4000 && value(i)<=4700);
    loopback(20);complete(3000);ENSURE(run() && !left && !right);
    loopback(20);complete(4000);ENSURE(run() && left>right && right>0);
    loopback(999);complete(4000);ENSURE(run() && released==3);
    // Steam does not take one: the answer is kept, by friend.
    {
        const auto was=sends;
        answer=25;complete(4000);ENSURE(run() && sends==was);
        answer=1;
        unsigned kept=0;
        ac6::voiceTally().note([&](ac6::VoiceNumbers& n){for(const auto& f:n.friends) kept+=f.result==25;});
        ENSURE(kept==3);
    }
    const auto previous=sends;
    lost=true;complete(9000);
    ENSURE(!run() && sends==previous && stops==1 && !speakers && !transport.connected());
    ENSURE(why(Trouble::Lost,MMSYSERR_ERROR));
    lost=false;full=true;
    ac6::VoiceRadio second(room,200,device,transport);
    ENSURE(second.start(on));
    // Headphones that take nothing: every third refusal leaves room for one block more, up to eight, and half a second after that they are given up.
    for(unsigned i=0;i<43;++i){
        complete(1000);
        ENSURE(second.tick(on,[]{return true;})==(i<42) && queued==(i<42?std::min(8u,i<3?i+1:3+(i-2)/3):0));
    }
    ENSURE(stops==2 && !speakers && !queued && inputs.empty() && channels==9);
    full=false;
    const auto beforeQueries=queries;
    const auto beforeOpens=speakerOpens;
    const auto beforeMic=micOpens;
    const auto beforeSends=sends;
    const auto beforeStarts=starts;
    auto permit=[](){return selected;};
    ENSURE(!radio.start({}) && queries==beforeQueries);
    unsupportedOut=true;
    ENSURE(!radio.start(on) && queries==beforeQueries+1 && !device.available());
    unsupportedOut=false;unsupportedIn=true;
    ENSURE(!radio.start(on) && queries==beforeQueries+3 && !device.available());
    unsupportedIn=false;
    ENSURE(speakerOpens==beforeOpens && micOpens==beforeMic);
    for(auto stage:{Abort::QuerySpeaker,Abort::QueryMic,Abort::Speaker,Abort::Mic,Abort::Queued,Abort::Started}){
        selected=true;cancelAt=stage;
        ENSURE(!radio.start(on,permit) && !selected);
        ENSURE(!device.available() && !speakers && inputs.empty() && !transport.connected());
        if(stage<=Abort::Speaker) ENSURE(micOpens==beforeMic);
        ENSURE(starts==beforeStarts+unsigned(stage==Abort::Started));
        ENSURE(sends==beforeSends);
    }
    std::puts("PASS format queries, 6 cancellation points, no mic after speaker deselection, no sends");
    selected=true;cancelAt=Abort::None;
    ac6::VoiceRadio third(room,400,device,transport);
    ENSURE(third.start(on,permit));
    full=true;
    for(unsigned i=0;i<3;++i){
        if(i) loopback(20);
        complete(4000);
        ENSURE(third.tick(on,permit));
    }
    ENSURE(queued==3 && left>right && right>0);
    auto mute=on;mute.volume=0;
    auto beforeReset=resets, beforeWrites=plays, beforeTx=sends;
    for(unsigned i=0;i<40;++i){
        loopback(20);complete(4000);
        ENSURE(third.tick(mute,permit) && !queued && device.available());
    }
    ENSURE(resets==beforeReset+1 && plays==beforeWrites && sends==beforeTx+120);
    full=false;
    // The same sound each time: what goes out is not the same to the last bit from block to block, since VoiceClean learns.
    const auto voice=sent[0];
    complete(4000);ENSURE(third.tick(on,permit) && !left && !right);
    loopback(20,&voice);complete(4000);ENSURE(third.tick(on,permit) && !left && !right);
    loopback(20,&voice);complete(4000);ENSURE(third.tick(on,permit) && left>right && right>0);
    auto half=on;half.volume*=.5f;
    auto prior=left;
    loopback(20,&voice);complete(4000);ENSURE(third.tick(half,permit) && std::abs(left*2-prior)<=1);
    resetFail=true;
    complete(4000);ENSURE(!third.tick(mute,permit) && !device.available() && !transport.connected());
    ENSURE(!speakers && inputs.empty() && !queued);
    std::puts("PASS zero VOL drains 3 driver buffers once, 40 incoming blocks discarded, TX active, half gain, reset failure");
    // The game ends: Steam is away before the voice is. Nobody asks it any more, not even to say goodbye.
    {
        const std::array<Id,3> friends{20,30,40};
        std::array<std::uint8_t,64> bytes{};
        Id from=1;
        for(int first=0;first<3;++first){
            ENSURE(transport.open(10,friends) && transport.connected());
            const auto was=channels;
            away=true;
            if(first==0) ENSURE(!transport.connected());
            if(first==1) ENSURE(!transport.send(20,bytes));
            if(first==2) ENSURE(!transport.receive(from,bytes) && !from);
            transport.close();
            ENSURE(channels==was && !transport.connected());
            away=false;
        }
        ENSURE(transport.open(10,friends));transport.close();
        std::puts("PASS Steam put away by the game before the voice ends: nothing of it is called");
    }
    // A lobby: the headphones by themselves, and the microphone comes and goes on top of them.
    {
        const auto mics=micOpens,begun=starts;
        std::array<float,960> mono{};std::array<float,1920> stereo{};
        ENSURE(device.openWhile(permit,false) && speakers==1 && micOpens==mics && inputs.empty() && !device.microphone(false));
        ENSURE(device.write(stereo));
        for(unsigned i=1;i<=3;++i){
            ENSURE(device.microphone(true) && device.microphone(true) && micOpens==mics+i && starts==begun+i && inputs.size()==4 && speakers==1);
            complete(8192);ENSURE(device.read(mono) && std::abs(std::abs(mono[500])-.25f)<.001f && inputs.size()==4);
            ENSURE(!device.microphone(false) && inputs.empty() && speakers==1 && device.available() && device.write(stereo));
        }
        plugged=0;ENSURE(!device.microphone(true) && micOpens==mics+3 && device.available() && device.write(stereo));plugged=1;
        denied=true;ENSURE(!device.microphone(true) && speakers==1 && inputs.empty() && device.write(stereo));denied=false;
        ENSURE(device.microphone(true) && inputs.size()==4);device.close();ENSURE(!speakers && inputs.empty() && !device.available());
        std::puts("PASS the microphone comes and goes, is missing and is refused while the headphones play on");
    }
    ac6::VoiceRx rx;
    ac6::VoiceLink::Mono data{};data.fill(.5f);
    ac6::VoiceLink::Stereo mixed{};
    for(unsigned i=0;i<3;++i){
        ENSURE(rx.push(i,UINT32_MAX-1,data) && rx.push(i,0,data) && rx.push(i,1,data));
    }
    rx.render(mixed,-1,0,true);
    for(unsigned i=0;i<3;++i){
        ENSURE(!rx.push(i,UINT32_MAX,data) && !rx.push(i,0,data) && !rx.push(i,1,data));
        ENSURE(rx.push(i,2,data));
    }
    rx.render(mixed,-1,1,true);
    ENSURE(std::all_of(mixed.begin(),mixed.end(),[](float v){return v==0;}));
    rx.render(mixed,-1,1,true);
    ENSURE(mixed[1918]>0 && mixed[1919]==0);
    std::puts("PASS 3 peers: no stale audio or sequence rewind across mute and sequence wrap");
    std::puts("PASS real adapter code with fake WinMM/Steam: unavailable, partial, backlog, loopback, stranger, unplug, saturated output, release");
}
