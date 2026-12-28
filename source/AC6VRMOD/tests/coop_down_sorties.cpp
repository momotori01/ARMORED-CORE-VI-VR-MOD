// From one sortie to the next: what is left of a shutdown when the mission ends, when the last friend goes, and for the
// pilot who flies on alone. One PC on the fake game: the real co-op of the cabin (coop_air.hpp), the switch and its
// noise, the damage, the emergency camera and the centre display, joined as addon.cpp and xr.cpp join them. The voice is
// a tone in memory: no device is opened and nothing is sent.
static const char* const kTest="down sorties";
#include "coop_down_game.hpp"
#include "cabin_emergency.hpp"
#include "coop_air.hpp"
#include "panel_reboot.hpp"
#include "voice_cabin.hpp"
#include <array>
#include <cmath>
#include <memory>

namespace {
using namespace ac6::coopdown;
using Phase=EmergencyCamera::Phase;
constexpr int64_t kSecond=Rescue::kSecond;
constexpr int32_t kGarage=9001,kOwnTest=9100,kFull=9000;
constexpr uintptr_t kMenu=0x7FF400F00000;
constexpr uint64_t kSelf=5,kLobby=900;
constexpr float kVoice=.15f;
const std::array<uint64_t,2> pilots{77,78};
const downed::Body body=downed::Body::around({0,0,0});

// Goes on, so that one run shows everything that is not right.
unsigned wrong=0;
#define STAGE(way,x) do{if(!(x)){std::fprintf(stderr,"%s line %d (%s): %s\n",kTest,__LINE__,way,#x);++wrong;}}while(0)

// SquadDown::leave() and CoopAir::silence(time) are the corrections of SWITCHES.md, 1 and 2. Asked for here, so that
// this test also builds without them, and shows what happens then.
template<class Desk> void leaveDesk([[maybe_unused]] Desk& desk){if constexpr(requires{desk.leave();}) desk.leave();}
template<class Air> void hushAir(Air& air,[[maybe_unused]] int64_t t){if constexpr(requires{air.silence(t);}) air.silence(t);else air.silence();}

struct Heard {float tone{},rest{};};                           // the voice, and what is there besides it (amplitudes)

struct Pc {
    Game g;
    VoiceExchange exchange;
    CoopAir air{exchange};
    CoopAir::Cabin c;
    int64_t t=kSecond;uint64_t load=1;int32_t mission=7970;
    uintptr_t chr=Game::a;                                     // the own AC, 0 = none (a load)
    bool driven=true,flat=false;                               // by the pad: not in the garage. No pair of eyes: a load, the garage
    unsigned company=1;Friends friends{1,RebootStandby::Ally{77,40.f}};
    // The cabin.
    std::optional<VoiceSquad> heard;std::optional<VoiceRoom> room;
    VoicePanel panel;VoicePower power;CabinDamage damage;VoiceStatus status;
    EmergencyCamera camera;RebootPanel screen;int words=0;unsigned starts=0;bool switches=false;
    VoiceTx radio;int64_t spoken=kSecond;unsigned long long sample=0;std::vector<float> sent;

    Pc(){
        g.character(Game::a,kFull,{});
        g.blocks[g.base()+scene::rva::Menu].assign(8,0);g.blocks[kMenu].assign(0x200,0);
        g.poke<uint64_t>(g.base()+scene::rva::Menu,kMenu);g.poke<uint64_t>(kMenu,g.base()+scene::rva::MenuVtable);
    }
    void menu(bool open){g.poke(kMenu+0x70,uint8_t(open?7:0));}
    bool runs() const {return g.peek<uint8_t>(kMenu+0x82)&1;}
    // Display::updateVoiceSquad and the part of Display::copy behind it, without the pictures.
    void cabin(){
        heard=exchange.frame(t);
        std::optional<VoiceRoom> next;if(heard) next=heard->room;
        switchVoiceRoom(room,next,power,damage);
        room=next;
        const bool down=room && heard->down;
        if(room){
            damage.stage({t,room->sortie,heard->localActor,heard->health,true,heard->down},room->session);
        }
        const auto out=damage.present(t,true,room?room->session:0);
        camera.step(t,out.lamps==2,c.lost,c.lost);starts+=camera.restartEdge;
        words=screen.step({out.lamps==2 && camera.phase==Phase::Camera,c.active,c.ready,c.queued,c.progress,switches},1/60.f);
        status=cockpitVoice(panel,power,t,VoicePlace::seated(),room.has_value(),down,out,stopOf(camera));
        for(;spoken+kSecond/50<=t;spoken+=kSecond/50){          // what the worker sends, 20 ms at a time
            std::array<float,960> mono;
            for(auto& x:mono) x=kVoice*float(std::sin(6.283185307*450*double(sample++)/48000));
            radio.process(mono,status.enabled,status.heavy,status.staggered,status.down,status.since,status.stop);
            sent.insert(sent.end(),mono.begin(),mono.end());
        }
    }
    // One presented frame and one update of the game: flySquad, stageCoop, the pair of eyes, onUpdate.
    void frame(){
        t+=kSecond/60;
        const unsigned with=mission==kGarage?0:company;
        c=air.step(g,t,load,with,friends,{});
        if(with) (void)air.voice(kSelf,kLobby,mission,std::span(pilots).first(with),t,VoiceSquad::Sample{t,chr,g.ap(chr),kFull,false});
        else hushAir(air,t);
        if(!flat) cabin();
        if(!chr) return;
        if(!driven){leaveDesk(air.desk);return;}
        g.press(chr);(void)air.desk.update(g,chr,body,double(t)*1e-9);g.motion(chr);
    }
    void run(double seconds){for(const auto end=t+int64_t(seconds*1e9);t<end;) frame();}
    // A load: nobody is heard, and the old AC is gone. The new one stands in the picture a moment before it is driven.
    void go(int32_t to,uintptr_t at,bool atOnce=false){
        ++load;chr=0;company=0;friends={};driven=false;flat=true;run(2);
        mission=to;g.character(at,kFull,{});chr=at;
        if(to==kGarage){run(8);return;}
        flat=false;camera.reset();power={};                             // Display::follow does that (SWITCHES.md, 3)
        if(!atOnce) run(.5);
        driven=true;
    }
    Heard last(double seconds) const {
        constexpr size_t piece=1920;                           // 40 ms, 18 periods of the tone
        Heard h;unsigned n=0;
        const auto from=sent.size()-std::min(sent.size(),size_t(seconds*48000));
        for(size_t k=from;k+piece<=sent.size();k+=piece,++n){
            double a=0,b=0,e=0;
            for(size_t i=0;i<piece;++i){
                const double w=6.283185307*450*double(i)/48000,x=sent[k+i];
                a+=x*std::cos(w);b+=x*std::sin(w);e+=x*x;
            }
            const double tone=std::hypot(a,b)*2/piece;
            h.tone+=float(tone);h.rest+=float(std::sqrt(std::max(0.,2*e/piece-tone*tone)));
        }
        if(n){h.tone/=float(n);h.rest/=float(n);}
        return h;
    }
    bool clear(double seconds=.4) const {const auto h=last(seconds);return h.tone>kVoice*.93f && h.rest<.01f;}
    bool silent() const {const auto h=last(.1);return h.tone==0 && h.rest==0;}
};

// Nobody else there: not one byte of the game is written, in no state, and the cabin has nothing of all this.
void solo(){
    const auto own=std::make_unique<Pc>();auto& p=*own;
    p.company=0;p.friends={};p.run(.2);p.menu(true);
    for(const int32_t ap:{kFull,int32_t(0)}){                  // destroyed is the game's own business, too
        p.g.poke(Game::data(Game::a)+revive::off::Data_Hp,ap);
        p.frame();const auto before=p.g.blocks;p.run(8);
        CHECK(p.g.blocks==before);
        CHECK(!p.c.active && !p.c.ready && !p.c.queued && p.c.progress==0 && !p.air.own().down && !p.air.own().shutdown);
        CHECK(!p.heard && !p.room && !p.starts && p.camera.phase==Phase::Normal && !p.air.worldRuns());
    }
    p.panel.enabled=true;p.run(1);CHECK(p.panel.enabled && !p.status.enabled);  // the switch and its lamp are the pilot's
}
// Shot down in the middle of a word, with the pause menu open, helped and started again behind it; and once more, when
// the lobby breaks up in the middle of the noise.
void talking(){
    const auto own=std::make_unique<Pc>();auto& p=*own;
    p.run(.2);CHECK(p.room && !p.panel.enabled);
    p.panel.enabled=true;p.run(1);CHECK(p.clear());
    p.menu(true);p.run(.5);CHECK(p.runs() && p.clear());
    p.air.desk.shoot();p.run(1.6);auto h=p.last(1.);
    CHECK(p.c.active && p.camera.phase==Phase::Blackout && h.rest>.02f && h.tone<kVoice*.8f && p.panel.enabled);  // broken
    p.run(1.9);h=p.last(.9);CHECK(h.rest>.02f && h.tone<kVoice*.2f && p.panel.enabled);                            // static only
    p.run(.3);CHECK(!p.silent());p.run(.55);CHECK(p.silent() && p.panel.enabled && p.runs());                      // cut, 4 s
    // A hand puts the switch off and on again: that brings nothing back. It is back by itself after 8 s, before the camera.
    p.panel.set(false);p.run(.5);p.panel.set(true);p.run(2);CHECK(p.silent() && p.camera.phase==Phase::Blackout);
    p.run(.9);CHECK(p.silent());p.run(1);CHECK(p.camera.phase==Phase::Blackout);h=p.last(.4);
    CHECK(h.tone>kVoice*.6f && h.rest>.004f && h.rest<kVoice*.6f && p.panel.enabled);
    p.friends.nearest->distance=4;p.run(5.5);
    CHECK(p.c.ready && p.camera.phase==Phase::Camera && p.words==RebootPanel::ReadySwitches && p.panel.enabled && p.runs());
    p.switches=true;p.run(.1);CHECK(p.words==RebootPanel::Ready);
    p.air.press();p.run(.1);CHECK(!p.c.active && p.camera.phase==Phase::Reboot && !p.starts && p.runs());
    p.run(1.3);CHECK(p.starts==1 && p.camera.phase==Phase::Normal && p.g.ap(Game::a)==kFull/2 && p.panel.enabled && p.clear());
    p.menu(false);p.run(.1);CHECK(!p.runs());

    p.air.desk.shoot();p.run(1);CHECK(p.c.active && p.panel.enabled && !p.clear());
    p.company=0;p.friends={};p.run(.3);
    CHECK(!p.c.active && p.g.gone(Game::a) && !p.room && p.panel.enabled);p.run(.2);CHECK(p.silent());
    // The next sortie of the same lobby: COM as it was, and without a rest of that noise.
    p.go(kGarage,Game::a);p.go(7980,Game::b);p.company=1;p.friends={1,RebootStandby::Ally{77,40.f}};p.run(.3);
    CHECK(p.room && p.room->sortie==7980 && p.panel.enabled);p.run(.6);CHECK(p.clear() && p.panel.enabled);
}
// The menu opened by one who is down, and nobody left behind it.
void menus(){
    const auto own=std::make_unique<Pc>();auto& p=*own;
    p.run(.2);p.air.desk.shoot();p.run(1);p.menu(true);p.run(.2);CHECK(p.c.active && p.runs());
    p.friends.nearest->distance=4;p.run(5.5);CHECK(p.c.ready && p.runs());
    p.company=0;p.friends={};p.run(.2);CHECK(!p.runs() && p.c.active && p.c.ready);   // alone: the game's own pause
    p.company=1;p.friends={1,{}};p.run(.2);CHECK(p.runs());
    p.menu(false);p.run(.1);CHECK(!p.runs() && p.c.active);
}
// Everybody is down: the game's own end after five seconds, with the power on so that its screen can be seen. The retry
// from the checkpoint is protected like the first try, wherever the game puts the new AC.
void everybody(){
    for(const auto at:{Game::b,Game::a}){
        const char* const way=at==Game::a?"retry, the same place":"retry, another place";
        const auto own=std::make_unique<Pc>();auto& p=*own;
        p.run(.5);p.air.desk.shoot();p.run(1);p.friends={};p.run(4);CHECK(p.c.active && !p.g.gone(Game::a));
        p.run(1.5);CHECK(!p.c.active && p.g.gone(Game::a) && !p.g.bit(Game::a));
        p.run(60);CHECK(!p.starts && p.camera.phase==Phase::Blackout && p.c.lost && !p.c.obeys && p.heard && p.heard->down);   // dark until the next world
        p.go(7970,at,true);p.company=1;p.friends={1,RebootStandby::Ally{77,40.f}};p.run(1);
        STAGE(way,!p.g.gone(at) && p.g.bit(at));
        p.air.desk.shoot();p.run(.5);STAGE(way,p.c.active && !p.g.gone(at) && p.g.ap(at)==1);
    }
}
// REBOOT READY, and the last friend leaves the lobby before the starter is pressed. The AC still lies there, so the
// cabin stays as dark as it was, and the starter by hand still has everything that it needs (RestartHands::capture).
void lastFriend(){
    const auto own=std::make_unique<Pc>();auto& p=*own;constexpr const char* way="the last friend leaves at 100 %";
    p.switches=true;p.run(.2);p.air.desk.shoot();p.friends.nearest->distance=4;p.run(10.8);
    CHECK(p.c.ready && p.camera.phase==Phase::Camera && p.words==RebootPanel::Ready);
    p.company=0;p.friends={};p.run(3);
    CHECK(p.c.active && p.c.ready && p.g.ap(Game::a)==1 && p.g.bit(Game::a));
    STAGE(way,p.camera.phase==Phase::Camera && !p.starts && p.words==RebootPanel::Ready);
    STAGE(way,p.room && p.heard->down && p.heard->localShutdown==p.air.own().shutdown);
    STAGE(way,p.room && p.room->lobby && p.room->session && p.room->sortie && p.room->self && p.room->voiceLease);
    STAGE(way,p.room && !p.room->count);                       // and nobody is there who could be sent anything
    p.air.press();p.run(1.6);CHECK(!p.c.active && p.g.ap(Game::a)==kFull/2 && p.g.bit(Game::a));   // it lies there still: kept until it stands
    STAGE(way,!p.room && p.starts==1 && p.camera.phase==Phase::Normal);
    p.run(2.4);CHECK(p.g.ap(Game::a)==kFull/2 && !p.g.bit(Game::a) && !p.g.gone(Game::a) && !p.g.destroyed);
}
// A friend stands there already: 100 % after five seconds, in the black before the emergency camera and while the voice is cut. The
// starter works at once, and nothing of the shutdown is left; one who waits for the camera has it, and the next time is as the first.
void inTheDark(){
    const auto own=std::make_unique<Pc>();auto& p=*own;
    p.switches=true;p.panel.enabled=true;p.run(1);CHECK(p.clear());
    p.friends.nearest->distance=4;
    for(int again=0;again<3;++again){
        p.air.desk.shoot();p.run(4.8);CHECK(p.c.active && !p.c.ready && p.c.progress>.9f && p.silent());
        p.run(.5);CHECK(p.c.ready && !p.c.queued && p.silent() && p.camera.phase==Phase::Blackout && p.words==RebootPanel::None);
        if(again==1){p.run(5);CHECK(p.c.ready && p.camera.phase==Phase::Camera && p.words==RebootPanel::Ready);}
        p.air.press();p.run(.2);CHECK(!p.c.active && p.camera.phase==Phase::Reboot && p.g.ap(Game::a)==kFull/2);
        p.run(1.3);CHECK(p.starts==unsigned(again+1) && p.camera.phase==Phase::Normal && p.panel.enabled && p.clear());
        p.run(3);CHECK(!p.c.active && p.g.bit(Game::a) && !p.g.gone(Game::a) && !p.g.destroyed && p.clear());
    }
}
// The friend wins, or the pilot goes home, while the own AC lies there. The next AC has nothing to do with that.
void nextSortie(){
    struct Way {const char* name;int32_t to;uintptr_t at;bool home;unsigned with;double beside;bool press;};
    const Way ways[]{
        {"alone, another place",kOwnTest,Game::b,true,0,0,false},
        {"alone, the same place",kOwnTest,Game::a,true,0,0,false},
        {"with a friend",7980,Game::b,true,1,0,false},
        {"with a friend, the same place",7980,Game::a,true,1,3,false},
        {"READY before",7980,Game::b,true,1,11,false},
        {"pressed in the last moment",7980,Game::a,true,1,11,true},
        {"READY in the dark",7980,Game::b,true,1,6,false},
        {"pressed in the dark",7980,Game::a,true,1,6,true},
        {"from the checkpoint",7970,Game::a,false,1,3,false},
    };
    for(const auto& w:ways){
        const auto own=std::make_unique<Pc>();auto& p=*own;
        p.run(.5);p.air.desk.shoot();if(w.beside>0) p.friends.nearest->distance=4;
        p.run(1+w.beside);CHECK(p.c.active && p.c.ready==(w.beside>5) && p.g.ap(Game::a)==1);
        if(w.press) p.air.press();
        if(w.home){p.go(kGarage,Game::a);STAGE(w.name,!p.c.active && !p.air.own().down);}
        p.go(w.to,w.at,!w.home);p.run(1);
        if(w.with){p.company=w.with;p.friends={1,RebootStandby::Ally{77,40.f}};}
        p.run(2);
        const bool lost=p.g.gone(w.at);
        STAGE(w.name,!lost && p.g.ap(w.at)==kFull);
        STAGE(w.name,!p.c.active && !p.starts && p.camera.phase==Phase::Normal && p.g.bit(w.at)==(w.with!=0));
        if(!w.with || lost) continue;
        // Down there: a meter from nothing, and no old press.
        p.air.desk.shoot();p.run(.5);STAGE(w.name,p.c.active && !p.c.ready && p.c.progress==0 && p.g.ap(w.at)==1);
        p.friends.nearest->distance=4;p.run(4.5);STAGE(w.name,!p.c.ready && p.c.progress>.85f);
        p.run(.75);STAGE(w.name,p.c.ready && !p.c.queued);p.run(3);STAGE(w.name,p.c.active);
        p.air.press();p.run(.2);STAGE(w.name,!p.c.active && p.g.ap(w.at)==kFull/2 && !p.g.gone(w.at));
    }
}
}  // namespace

int main(){
    solo();talking();menus();everybody();lastFriend();inTheDark();nextSortie();
    if(wrong){std::fprintf(stderr,"%s: %u things lost or left over\n",kTest,wrong);return 1;}
    std::puts("down sorties: alone, a cut word, menus, the last one, a broken lobby, the next AC ok");
}
