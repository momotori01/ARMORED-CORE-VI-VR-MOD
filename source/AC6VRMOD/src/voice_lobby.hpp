#pragma once
// The voice of a lobby (AC6仕様.txt 329-331; docs/voice_lobby.md): one radio from the first friend to the last, through the
// garage, AC TEST, loads, missions, films and the way home. Everybody of the lobby hears everybody who speaks, with the
// volumes and mutes of its list. The cabin has no radio of its own: it lends this one its switches, the place of its
// speaker, and what hits and a shutdown do to a voice (Display::lobbyCabin).
//
// Present thread: step() once per presented frame, also while there is no lobby. The audio runs on a worker of its own and
// does not need the picture: a load that stops it is not heard.
#include "coop_lobby_voice.hpp"
#include "voice_service.hpp"

namespace ac6 {
// One switch with two handles, one in the lobby's list and one in the cabin. Whichever has been moved since the last step
// says how it stands; the caller puts both there. A handle that has just come takes what the switch says.
struct TwoHandled {
    bool on{};
    explicit TwoHandled(bool start=false):on(start){}
    bool step(std::optional<bool> list,std::optional<bool> cabin){
        if(cabin && inCabin && *cabin!=on) on=*cabin;
        else if(list && inList && *list!=on) on=*list;
        inList=list.has_value();inCabin=cabin.has_value();
        return on;
    }
private:
    bool inList{},inCabin{};
};
// What the switches and the cabin say, in the same frame.
struct LobbyCabin {
    bool on=true;       // COM: the own voice alone
    bool mute{};        // MUTE: nobody else is heard
    float volume=.65f;  // the VOL knob
    VoicePlace place{}; // where its speakers are from the head
    bool heavy{},staggered{},down{};      // a mission alone: what is wrong with the AC
    std::int64_t since{},stop{};          // with `down`: VoiceStatus
};
inline VoiceLevels levelsOf(const LobbyVoice& v){
    VoiceLevels out;
    out.own=v.send;
    for(unsigned i=0;i<v.count && i<v.others.size();++i) out.others[i]={v.others[i].id,v.others[i].muted?0.f:v.others[i].volume};
    return out;
}
// Stands where a mission has its number.
inline constexpr std::uint64_t kLobbySortie=1;
// Everybody of the lobby, wherever they are. `sortie`: kLobbySortie, or the mission for the cabin (VoiceAir).
inline VoiceRoom roomOf(const LobbyVoice& v,std::uint64_t sortie){
    VoiceRoom r{v.self,v.room,sortie};
    r.lobby=v.room;
    r.air=VoiceRoom::wholeLobby;
    for(unsigned i=0;i<v.count && i<v.others.size();++i) r.peers[r.count++]=v.others[i].id;
    return r;
}

template<class Worker> class LobbyRadioOf {
public:
    using Clock=std::chrono::steady_clock;
    using Place=LobbyVoice::Place;
    using Mic=LobbyEar::Mic;
    // The picture stands still for so long: the game hangs, and nothing of the voice stays open. The longest load after the
    // first garage was 1.7 s in 96 runs on one PC (2026-12-23 and 24); a slow one has room.
    static constexpr VoiceHold patience{std::chrono::seconds(30),true};
    static constexpr std::chrono::milliseconds soon{1200};    // from the sound to the open microphone
    static constexpr std::chrono::milliseconds firstRetry{500},lastRetry{8000};
    explicit LobbyRadioOf(VoiceExchange& feed=voiceExchange()):exchange(feed),worker(feed,patience){}

    LobbyEar step(const LobbyVoice& v,Clock::time_point written,const LobbyCabin& cabin,Clock::time_point now=Clock::now()){
        LobbyEar out;
        exchange.levels(levelsOf(v));
        const VoiceRoom room=roomOf(v,kLobbySortie);
        if(!v.self || !v.room || now-written>=patience.all || !room.sound()){
            if(primed || running) stop();
            shows=Mic::Closed;
            touched=false;
            return out;
        }
        // The picture stood still for so long that the worker has ended: told again, like the first time.
        if(now-stepped>=patience.all){shows=Mic::Closed;opens.reset();}
        stepped=now;
        const auto seen=worker.now();
        if(seen.running && !running) alive=now;
        running=seen.running;
        fall_=seen.fall;
        if(running && now-alive>std::chrono::seconds(5)) retry=firstRetry;

        // What a hand does on the switch counts at once. What comes by itself, the lobby, is told first. In the garage
        // every change has its sound; in a cabin the hand sees its own lamp. A shutdown is none of this: COM stays.
        const bool garage=v.place==Place::Garage;
        const Mic before=shows;
        if(!cabin.on || !(v.send>0)){
            shows=Mic::Muted;
            opens.reset();
            touched=true;
            if(garage && before==Mic::Open) ring(VoiceChime::Kind::Closed);
        }else if(!running){
            if(shows!=Mic::Open && shows!=Mic::Missing) shows=Mic::Soon;     // a new pilot restarts the worker: no news for the ear
        }else{
            if(!opens){
                const bool told=before==Mic::Open || before==Mic::Missing,hand=std::exchange(touched,false);
                opens=told || hand?now:now+soon;
                if(!told && (garage || !hand)) ring(VoiceChime::Kind::Opens);
            }
            shows=now<*opens?Mic::Soon:seen.missing?Mic::Missing:Mic::Open;
            // COM stays on without a microphone, and the lamp of the cabin with it: the ear is told.
            if(before==Mic::Open && shows==Mic::Missing) ring(VoiceChime::Kind::Closed);
            if(before==Mic::Missing && shows==Mic::Open) ring(VoiceChime::Kind::Opens);
        }
        VoiceStatus state{0,cabin.volume,false};
        if(!garage) state.place=cabin.place;
        state.lobby=true;
        state.mute=cabin.mute;
        state.listen=shows==Mic::Muted || shows==Mic::Soon || !running;
        // Nothing of an AC that was shot down is left in the garage.
        if(v.place==Place::Mission){
            state.heavy=cabin.heavy;
            state.staggered=cabin.staggered;
            state.down=cabin.down;
            state.since=cabin.since;
            state.stop=cabin.stop;
        }
        state.chime=chime;
        state.chimeKind=kind;
        // The worker wants to see the switch off once, and puts it off when it could not serve it (no headphones, no
        // Steam). Then it is tried again, ever later.
        if(primed && now>=begins) door.enabled=true;
        const bool asked=state.enabled=door.enabled;
        worker.update(room,state,door);
        primed=true;
        if(asked && !door.enabled){begins=now+retry;retry=std::min(retry*2,lastRetry);primed=false;}

        out.mic=shows==Mic::Open && !seen.open?Mic::Soon:shows;
        out.own=std::min(1.f,seen.own);
        for(unsigned i=0;i<v.count && i<out.others.size();++i)
            if(const auto slot=seen.room.slot(v.others[i].id)) out.others[i]=std::min(1.f,seen.others[*slot]);
        out.listens=running && !cabin.mute;
        return out;
    }
    // What a shutdown is doing to the voices.
    VoiceFall fall() const {return fall_;}
    // Before Steam or the game goes: nothing of the voice is left open.
    void stop(){
        door.enabled=false;
        worker.update({},{},door);
        running=primed=false;
        fall_={};
        begins={};
        opens.reset();
    }
private:
    void ring(VoiceChime::Kind k){kind=k;++chime;}
    VoiceExchange& exchange;
    Worker worker;
    VoicePanel door;      // the switch that the worker asks for; here nobody sees it
    bool touched{};       // COM is off by hand: on again, it is on at once
    bool running{},primed{};
    VoiceFall fall_{};
    Mic shows{Mic::Closed};
    Clock::time_point begins{};                                // not before this the worker is asked again
    std::optional<Clock::time_point> opens;
    Clock::time_point alive{},stepped{};
    std::chrono::milliseconds retry{firstRetry};
    std::uint8_t chime{};
    VoiceChime::Kind kind{};
};
using LobbyRadio=LobbyRadioOf<VoiceService>;
} // namespace ac6
