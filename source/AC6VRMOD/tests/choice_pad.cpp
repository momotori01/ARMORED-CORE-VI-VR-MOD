// The question in the middle of a mission (choice_pad.hpp): the thumbs of both hands answer it, from the hands to what
// the game reads. CPU only. The game's memory is a fake one.
#include "choice_test.hpp"
#include "pad_delivery.hpp"
#include "view_pad.hpp"
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <vector>

namespace {
using namespace ac6;
using choice::Gate;
using choice::Thumb;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"choice_pad:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr WORD leftKey=XINPUT_GAMEPAD_DPAD_LEFT,rightKey=XINPUT_GAMEPAD_DPAD_RIGHT;
constexpr WORD shoulders=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER;
bool weapon(const XINPUT_GAMEPAD& p){return p.bLeftTrigger || p.bRightTrigger || (p.wButtons&shoulders);}

struct FakeMemory final : mem::Memory {
    mutable std::map<uintptr_t,uint8_t> bytes;
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i){
            const auto it=bytes.find(a+i);
            if(it==bytes.end()) return false;
            static_cast<uint8_t*>(out)[i]=it->second;
        }
        return true;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i) if(!bytes.contains(a+i)) return false;
        for(size_t i=0;i<n;++i) bytes[a+i]=static_cast<const uint8_t*>(in)[i];
        return true;
    }
    uintptr_t base() const noexcept override {return 0x140000000;}
    template<class T> void set(uintptr_t a,T v){for(size_t i=0;i<sizeof(T);++i) bytes[a+i]=reinterpret_cast<const uint8_t*>(&v)[i];}
};
constexpr uintptr_t man=0x20000000,win=0x30000000;
FakeMemory menus(int32_t kind,int32_t answer){
    FakeMemory m;
    m.set(0x144E15530,man);
    m.set(man,uintptr_t(0x1438F2E88));
    m.set(man+0x18,win);
    m.set(man+0xF4,kind);
    m.set(man+0x204,int32_t{0});
    m.set(win+0x19C,int32_t{0});m.set(win+0x1A0,int32_t{0});m.set(win+0x1A4,int32_t{0});m.set(win+0x1AC,uint8_t{0});
    m.set(win+0x1B4,answer);
    return m;
}
bool reading(){
    REQUIRE(choice::asked(menus(13,-1)));
    for(int32_t kind:{0,1,11,12,14}) REQUIRE(!choice::asked(menus(kind,-1)));
    for(int32_t answer:{0,1,2,7}) REQUIRE(!choice::asked(menus(13,answer)));
    REQUIRE(!choice::asked(FakeMemory{}));
    auto m=menus(13,-1);
    m.set(man,uintptr_t(0x1438F2E90));
    REQUIRE(!choice::asked(m));
    m=menus(13,-1);
    m.set(0x144E15530,uintptr_t(0));
    REQUIRE(!choice::asked(m));
    m=menus(13,-1);
    m.set(man+0x18,uintptr_t(3));
    REQUIRE(!choice::asked(m));
    return true;
}
bool tester(){
    using T=choice::Tester;
    REQUIRE(T::Plan::parse("6000,20201,20200,8"));
    for(const char* bad:{"","6000","6000,20201,20200","6000,20201,20200,8,1","10,1,1,1","6000,0,1,1","6000,1,1,0","6000,1,1,41","x"})
        REQUIRE(!T::Plan::parse(bad));
    auto m=menus(0,2);
    T t(*T::Plan::parse("1000,20201,20200,2"));
    int opened=0;
    auto open=[&](int32_t kind){++opened;m.set(man+0xF4,kind);m.set(win+0x1B4,int32_t{-1});};
    uint64_t ms=5000;
    for(int round=1;round<=2;++round){
        const auto from=ms;
        while(opened<round && ms<from+2000){(void)t.step(m,ms,open);ms+=10;}
        REQUIRE(opened==round && ms-from>=1000 && ms-from<=1030);
        REQUIRE(mem::getOr<int32_t>(m,win+0x1A0,0)==20201 && mem::getOr<int32_t>(m,win+0x1A4,0)==20200 && choice::asked(m));
        for(int i=0;i<50;++i,ms+=10){const auto e=t.step(m,ms,open);REQUIRE(!e.opened && !e.answered);}
        m.set(win+0x1B4,int32_t{round});
        const auto e=t.step(m,ms,open);
        REQUIRE(e.answered && e.answer==round && e.number==unsigned(round) && mem::getOr<int32_t>(m,man+0xF4,9)==0);
    }
    for(int i=0;i<500;++i,ms+=10) (void)t.step(m,ms,open);
    REQUIRE(opened==2);
    return true;
}

// From the thumbs and buttons of the hands to what the game reads: the order of Display::copy() and pad().
struct Cabin {
    enum Kind {Stick,Wand};
    Kind kind=Stick;
    bool gate=true;                 // false: the way without any of this
    bool asks=false,held[2]{true,true},flying=false,menu=false,plain=false; // plain: a sortie in the game's own view
    XrVector2f thumb[2]{};          // a stick; on a wand, where the thumb lies
    bool press[2]{},off[2]{};       // the wand's pad pressed; a controller switched off
    bool menuKey=false;             // the left hand's menu button: with it the right stick is a D-pad in the game's own view
    float trigger[2]{},grip[2]{};   // the grip: a shoulder where the controllers are a gamepad
    bool lower[2]{},upper[2]{},click[2]{};
    AuxSwitches::Slot event=AuxSwitches::None;
    ULONGLONG now=10000;
    Gate chooser;
    Thumb last[2]{};
    armtrace::HandGate hands[2];
    controllers::PadZone lent[2],own[2];
    controllers::MenuPad menuPad;
    controllers::PlayPad playPad;
    SwitchPulse overlay;
    PadDelivery delivery;
    XINPUT_GAMEPAD game{};          // what the game read last
    std::vector<XINPUT_GAMEPAD> seen;
    int answer=0;                   // as the game takes it: a new press of the D-pad under the window
    bool chord=false;               // the D-pad's left with a weapon, or a weapon in the read next to it

    controllers::Pad pad(int i) const {
        controllers::Pad p;
        if(kind==Wand && !off[i]){p.present=true;p.pressed=press[i];p.at=thumb[i];}
        p.menu=!i && menuKey && !off[i];
        return p;
    }
    void frame(unsigned ms=11){
        now+=ms;
        Buttons b[2]{};
        HandInput h[2]{};
        Thumb thumbs[2];
        Levers levers{};
        for(int i=0;i<2;++i){
            if(!off[i]){
                h[i]={{0,0,0},1,true,true};
                h[i].oriented=true;h[i].rotation={0,0,0,1};h[i].trigger=trigger[i];
                b[i].stick=kind==Stick?thumb[i]:XrVector2f{};
                b[i].stickValid=kind==Stick;
                b[i].trigger=trigger[i];b[i].primary=lower[i];b[i].secondary=upper[i];b[i].click=click[i];
                controllers::face(lent[i],pad(i),kind==Stick,flying,b[i]);
            }else b[i].stickValid=b[i].primaryValid=b[i].secondaryValid=b[i].clickValid=false;
            thumbs[i]=choice::thumb(kind==Stick?thumb[i]:XrVector2f{},kind==Stick && !off[i],own[i],pad(i));
            last[i]=thumbs[i];
            levers.side[i].latched=held[i] && !flying && !off[i];
        }
        if(gate && (asks || !chooser.idle())) chooser.step(asks,thumbs,plain || (flying && !menu),now);
        std::optional<XINPUT_GAMEPAD> out;
        if(menu || plain){
            controllers::Raw raw[2]{};
            for(int i=0;i<2;++i){
                raw[i].stick=kind==Stick?thumb[i]:XrVector2f{};raw[i].stickValid=kind==Stick;raw[i].trigger=trigger[i];raw[i].grip=grip[i];
                raw[i].primary=lower[i];raw[i].secondary=upper[i];raw[i].click=click[i];raw[i].pad=pad(i);
            }
            out=menuPad.read(raw);
            if(plain) out=playPad.step(*out,raw,now);
            if(gate){chooser.mask(*out);chooser.put(*out);}
        }else{
            if(gate) chooser.noPad();
            const bool isolated=event>=AuxSwitches::LeftArm;
            for(int i=0;i<2;++i)
                gate?hands[i].filter(b[i],h[i],levers.side[i].latched,flying,isolated,chooser.quiet())
                    :hands[i].filter(b[i],h[i],levers.side[i].latched,flying,isolated);
            if(gate) chooser.mask(b,flying);
            auto e=gate?chooser.allowed(event):event;
            if(e==AuxSwitches::Scan) e=AuxSwitches::None;
            out=armtrace::pad(flying?3u:0u,levers,b,e,false);
            if(gate) chooser.put(*out);
        }
        const auto sent=pastRest(*out,gameRest);
        if(gate) (void)delivery.publish(overlay,&sent,{},flying?3u:0u,now,true,true,false,true,chooser.asking());
        else (void)delivery.publish(overlay,&sent,{},flying?3u:0u,now,true,true,false,true);
        XINPUT_STATE s{};
        (void)delivery.read(overlay,s,now+2,true,true);
        const auto was=game;
        game=s.Gamepad;
        seen.push_back(game);
        if((game.wButtons&leftKey) && (weapon(game) || weapon(was))) chord=true;
        if((was.wButtons&leftKey) && weapon(game)) chord=true;
        const WORD fresh=WORD(game.wButtons&~was.wButtons&(leftKey|rightKey));
        if(asks && fresh){
            if(!answer) answer=fresh==leftKey?1:fresh==rightKey?2:3;
            if(closes) asks=false;
        }
    }
    bool closes=true;               // the window goes with the answer
    void run(unsigned ms){for(const auto end=now+ms;now<end;) frame();}
    void side(int hand,int way){    // the stroke of one thumb
        thumb[hand]={way*.95f,.1f};
        press[hand]=way!=0;
        if(!way) thumb[hand]={};
    }
    void ask(){asks=true;answer=0;chord=false;}
};
// Every controller, either hand, on its lever or not, and under ARM TRACE.
bool answers(){
    int n=0;
    for(auto kind:{Cabin::Stick,Cabin::Wand}) for(int hand=0;hand<2;++hand) for(int way:{-1,1})
    for(int held=0;held<4;++held) for(int mode=0;mode<4;++mode) for(bool other:{false,true}){
        Cabin c;
        c.kind=kind;c.held[0]=held&1;c.held[1]=held>>1;c.flying=mode==1;c.menu=mode==2;c.plain=mode==3;
        c.off[1-hand]=other;        // the other controller lies in a drawer
        c.run(300);
        c.ask();
        c.run(1200);
        REQUIRE(!c.answer);
        c.side(hand,way);
        c.run(200);
        REQUIRE(c.answer==(way<0?1:2) && !c.asks && !c.chord);
        c.run(200);
        // The thumb is still there: the D-pad is not, and nothing flies off by it.
        REQUIRE(!(c.game.wButtons&(leftKey|rightKey)));
        ++n;
    }
    std::printf("choice answers=%d\n",n);
    return true;
}
// What a hand did when the window came answers nothing until it has been at rest.
bool stale(){
    for(auto kind:{Cabin::Stick,Cabin::Wand}) for(bool flying:{false,true}) for(int hand=0;hand<2;++hand) for(int way:{-1,1}){
        Cabin c;
        c.kind=kind;c.flying=flying;c.closes=false;
        c.run(300);
        c.side(hand,way);
        c.run(300);
        c.ask();
        c.run(3000);
        REQUIRE(!c.answer);
        c.side(1-hand,-way);        // the other one neither, as long as this one is held
        c.run(300);
        REQUIRE(!c.answer);
        c.side(0,0);c.side(1,0);
        c.run(60);
        c.side(hand,way);           // too short a rest
        c.run(300);
        REQUIRE(!c.answer);
        c.side(hand,0);
        c.run(700);
        c.side(hand,way);
        c.run(200);
        REQUIRE(c.answer==(way<0?1:2));
    }
    // At once after the window came, and to both sides together.
    Cabin c;
    c.run(300);
    c.ask();
    c.run(100);
    c.side(0,-1);
    c.run(1000);
    REQUIRE(!c.answer);
    c.side(0,0);
    c.run(400);
    c.side(0,-1);c.side(1,1);
    c.run(1000);
    REQUIRE(!c.answer);
    c.side(0,0);c.side(1,0);
    c.run(400);
    c.side(1,1);
    c.run(200);
    REQUIRE(c.answer==2);
    // Up, down and slantwise are no answer. A scan and a repair still go out under the window.
    for(XrVector2f v:{XrVector2f{0,.95f},{0,-.95f},{.68f,.72f},{-.68f,.72f},{.6f,.1f},{-.6f,0}}) for(int hand=0;hand<2;++hand){
        Cabin u;
        u.run(300);
        u.ask();
        u.run(900);
        u.thumb[hand]=v;
        u.run(600);
        REQUIRE(!u.answer);
        if(!hand && std::abs(v.y)>.9f) REQUIRE(u.game.wButtons&(v.y>0?XINPUT_GAMEPAD_DPAD_DOWN:XINPUT_GAMEPAD_DPAD_UP));
    }
    // A lost controller comes back with its stick to the side.
    Cabin l;
    l.run(300);
    l.ask();
    l.run(900);
    l.off[0]=true;
    l.run(300);
    l.off[0]=false;
    l.side(0,-1);
    l.run(600);
    REQUIRE(!l.answer);
    return true;
}
// Jump, boost, quick boost, assault boost: held over the opening, or pressed under it, they go on as they were.
bool buttons(){
    for(bool flying:{false,true}) for(int k=0;k<5;++k) for(bool before:{false,true}){
        Cabin c;
        c.flying=flying;c.closes=false;
        auto down=[&](bool on){
            if(k==0) c.lower[1]=on;                     // jump
            if(k==1) c.thumb[1]={0,on?.95f:0.f};        // boost, on the lever
            if(k==2) c.lower[0]=on;                     // quick boost
            if(k==3) c.click[0]=on;                     // assault boost
            if(k==4) c.click[1]=on;                     // target assist
        };
        c.run(300);
        if(before) down(true);
        c.run(300);
        const auto held=c.game;
        c.ask();
        c.run(900);
        down(true);
        c.run(500);
        REQUIRE(!c.answer && !(c.game.wButtons&(leftKey|rightKey)));
        if(before) REQUIRE(std::memcmp(&held,&c.game,sizeof(held))==0);
        const WORD kept=c.game.wButtons;
        if(k==1) continue;
        c.side(0,-1);               // and the answer passes beside it
        c.run(150);
        REQUIRE(c.answer==1 && (c.seen.back().wButtons&kept)==kept);
    }
    return true;
}
// Left with a weapon held is no purge: the weapon lets go first, and comes back only with a new press.
bool weapons(){
    int n=0;
    for(auto kind:{Cabin::Stick,Cabin::Wand}) for(int which=1;which<16;++which) for(int hand=0;hand<2;++hand) for(int way:{-1,1}) for(bool closes:{false,true})
    for(unsigned ms:{8u,11u,22u,45u}){
        Cabin c;
        c.kind=kind;c.closes=closes;
        auto fire=[&](bool on){
            c.trigger[0]=on && (which&1)?1.f:0.f;c.trigger[1]=on && (which&2)?1.f:0.f;
            c.upper[0]=on && (which&4);c.upper[1]=on && (which&8);
        };
        auto run=[&](unsigned span){for(const auto end=c.now+span;c.now<end;) c.frame(ms);};
        run(300);
        c.ask();
        run(300);
        fire(true);
        run(900);
        // The upper half of a wand's pad is the shoulder weapon there, and its press a stroke of the thumb: not this case.
        const bool firing=weapon(c.game);
        REQUIRE(firing || (kind==Cabin::Wand && !(which&3)));
        c.side(hand,way);
        run(250);
        REQUIRE(c.answer==(way<0?1:2) && !c.chord);
        run(800);
        REQUIRE(!weapon(c.game));   // still held: no second shot
        c.side(hand,0);
        run(300);
        REQUIRE(!weapon(c.game) && !c.chord);
        fire(false);
        run(100);
        fire(true);
        run(100);
        REQUIRE(weapon(c.game)==firing && !c.chord);
        ++n;
    }
    // The purge switches of the cabin: nothing under the window, neither a purge nor an answer.
    for(auto e:{AuxSwitches::LeftArm,AuxSwitches::RightArm,AuxSwitches::LeftShoulder,AuxSwitches::RightShoulder}) for(int late:{0,1}){
        Cabin c;
        c.closes=false;
        c.run(300);
        if(late){c.ask();c.run(900);}
        c.event=e;
        c.frame();
        c.event=AuxSwitches::None;
        if(!late){REQUIRE(c.game.wButtons&leftKey);c.game={};c.ask();}
        c.run(600);
        REQUIRE(!c.answer);
    }
    std::printf("choice weapons=%d\n",n);
    return true;
}
// The game's own view: the menu button and the right stick are the D-pad, and with a weapon the left is a purge. A stroke that
// was there under the window is none after it, however the window went. The next one is.
bool noPurge(){
    for(int by=0;by<3;++by) for(int which=1;which<16;++which) for(unsigned ms:{8u,11u,22u,45u}){
        Cabin c;
        c.plain=true;
        c.closes=by==0;             // the answer closes it; the script does; the press ends without the game
        auto run=[&](unsigned span){for(const auto end=c.now+span;c.now<end;) c.frame(ms);};
        run(300);
        c.ask();
        run(300);
        c.trigger[0]=(which&1)?1.f:0.f;c.trigger[1]=(which&2)?1.f:0.f;
        c.grip[0]=(which&4)?1.f:0.f;c.grip[1]=(which&8)?1.f:0.f;
        run(900);
        REQUIRE(weapon(c.game));
        c.menuKey=true;
        run(100);
        c.side(1,-1);
        if(by==1){run(20);c.asks=false;}
        run(300);
        REQUIRE(by==1 || c.answer==1);
        if(by==2){run(700);c.asks=false;}
        run(1000);
        REQUIRE(!c.chord && !(c.game.wButtons&leftKey));
        c.side(1,0);
        run(300);
        REQUIRE(!c.chord && weapon(c.game)); // the weapon was held all along, as on a gamepad
        c.trigger[0]=c.trigger[1]=c.grip[0]=c.grip[1]=0;
        run(300);
        c.side(1,-1);
        run(200);
        REQUIRE(c.game.wButtons&leftKey);
        c.trigger[0]=1;
        run(ms*3);
        REQUIRE(c.chord);
    }
    return true;
}
// The mark of the window counts in its own mission only.
bool stands(){
    scene::Reading r;
    r.known=r.control=true;r.ap=9000;r.mission=2025;
    choice::Stands s;
    REQUIRE(!s.step(false,r) && s.step(true,r));
    r.control=false;
    REQUIRE(s.step(true,r));        // whatever the pad drives meanwhile
    r.paused=true;
    REQUIRE(!s.step(true,r));
    r.paused=false;
    REQUIRE(s.step(true,r));
    r.ap.reset();
    REQUIRE(!s.step(true,r));       // shot down, the results
    r.ap=9000;
    REQUIRE(s.step(true,r));        // the AP could not be read for a moment
    r.loading=true;
    REQUIRE(!s.step(true,r));
    r.loading=false;
    REQUIRE(!s.step(true,r));       // the retry with the old mark
    REQUIRE(!s.step(false,r) && s.step(true,r));
    r.mission=scene::garage;
    REQUIRE(!s.step(true,r));
    r.mission=2025;
    REQUIRE(!s.step(true,r));
    r.known=false;
    REQUIRE(!s.step(false,r) && s.step(true,r));    // nothing known of the scene: as the mark says
    return true;
}
// The lever's own D-pad under the window waits as the free hand does, and is back afterwards.
bool lever(){
    Cabin c;
    c.run(300);
    c.side(0,1);
    c.frame();c.frame();
    REQUIRE(c.game.wButtons&rightKey);
    c.ask();
    c.frame();
    REQUIRE(!(c.game.wButtons&rightKey) && !c.answer);
    c.run(900);
    REQUIRE(!c.answer);
    c.asks=false;                   // the script went on by itself, or a guest's window was closed
    c.run(300);
    REQUIRE(!(c.game.wButtons&rightKey));
    c.side(0,0);
    c.run(50);
    c.side(0,1);
    c.run(50);
    REQUIRE(c.game.wButtons&rightKey);
    // Without an answer from the game the press ends by itself, and the next stroke is a new one.
    Cabin d;
    d.closes=false;
    d.run(300);
    d.ask();
    d.run(900);
    d.side(1,-1);
    d.run(400);
    REQUIRE(d.answer==1 && (d.game.wButtons&leftKey));
    d.run(600);
    REQUIRE(!(d.game.wButtons&leftKey));
    d.side(1,0);
    d.run(700);
    d.answer=0;
    d.side(1,1);
    d.run(200);
    REQUIRE(d.answer==2);
    // Flying: a turn that goes on and wanders to the side is no answer. A stroke out of a rest is.
    Cabin f;
    f.flying=true;f.closes=false;
    f.run(300);
    f.ask();
    f.run(900);
    f.thumb[0]={0,.5f};
    f.run(400);
    f.thumb[0]={.95f,.1f};
    f.run(400);
    REQUIRE(!f.answer && f.game.sThumbLX>30000);
    f.thumb[0]={};
    f.run(400);
    f.thumb[0]={.95f,.1f};
    f.run(200);
    REQUIRE(!f.answer);             // 0.4 s of rest while flying is an ordinary change of direction
    f.thumb[0]={};
    f.run(600);
    f.thumb[0]={.95f,.1f};
    f.run(200);
    REQUIRE(f.answer==2 && !f.game.sThumbLX);
    return true;
}
// Hands that do anything. Without a window the pad is, bit for bit, the one without all this. With one there is never a
// purge, and never an answer without a rest before it.
bool noise(){
    std::mt19937 dice(67);
    auto roll=[&](int n){return int(dice()%unsigned(n));};
    unsigned frames=0,given=0;
    for(int round=0;round<400;++round){
        Cabin a,b;
        a.kind=b.kind=roll(3)?Cabin::Stick:Cabin::Wand;
        b.gate=false;
        const bool window=round&1;
        a.menu=b.menu=round%8<2;a.plain=b.plain=round%8==2 || round%8==3;
        uint64_t rested=0,asked0=0; // both thumbs at rest, last; the window came
        unsigned flew=0;            // ms under ARM TRACE
        const auto rest=[&](int i){
            const auto& t=a.last[i];
            return !t.valid || (std::abs(t.at.x)<=.35f && std::abs(t.at.y)<=.35f);
        };
        for(int k=0;k<1200;++k){
            if(!roll(9)) switch(roll(9)){
            case 0:case 1:case 2:{const int i=roll(2);a.thumb[i]=roll(3)?XrVector2f{(roll(201)-100)/100.f,(roll(201)-100)/100.f}:XrVector2f{};a.press[i]=roll(2);}break;
            case 3:a.trigger[roll(2)]=roll(2)?1.f:roll(100)/100.f;break;
            case 4:a.trigger[roll(2)]=0;break;
            case 5:a.lower[roll(2)]=roll(2);break;
            case 6:a.upper[roll(2)]=roll(2);a.click[roll(2)]=roll(2);break;
            case 7:if(!roll(4)) a.flying=!a.flying;else a.held[roll(2)]=roll(4)!=0;break;
            case 8:if(!roll(6)) a.off[roll(2)]=!roll(3);break;
            }
            a.event=!roll(150)?AuxSwitches::Slot(1+roll(4)):AuxSwitches::None;
            if(window && !a.asks && !roll(120)){
                // The purge of the frames before is its own. The window comes a second after the last one.
                bool calm=true;
                for(size_t i=a.seen.size()<90?0:a.seen.size()-90;i<a.seen.size();++i) calm&=!(a.seen[i].wButtons&leftKey);
                if(calm){a.ask();asked0=a.now;}
            }
            for(int i=0;i<2;++i){
                b.thumb[i]=a.thumb[i];b.press[i]=a.press[i];b.off[i]=a.off[i];b.trigger[i]=a.trigger[i];
                b.lower[i]=a.lower[i];b.upper[i]=a.upper[i];b.click[i]=a.click[i];b.held[i]=a.held[i];
            }
            b.flying=a.flying;b.event=a.event;
            const bool asked=a.asks;
            const unsigned ms=7+roll(14);
            const auto from=a.now;
            a.frame(ms);b.frame(ms);
            flew=a.plain || (a.flying && !a.menu)?flew+ms:0;
            ++frames;
            if(!window) REQUIRE(std::memcmp(&a.game,&b.game,sizeof(a.game))==0);
            if(asked){
                REQUIRE(!a.chord);
                if(a.answer){
                    // The thumbs have rested since the window came. Flying, only the stroke and the time for the weapons
                    // lie between that and the answer.
                    REQUIRE(rested>asked0 && (flew<1000 || from-rested<700));
                    a.answer=0;
                    ++given;
                }
            }
            if(rest(0) && rest(1)) rested=a.now;
        }
    }
    std::printf("choice noise frames=%u answers=%u\n",frames,given);
    return given>50;
}
}

// One picture that hangs for longer than the press takes nothing from the answer: the game gets it once, and then it ends.
bool hung(){
    for(float x:{-1.f,1.f}) for(uint64_t hang:{20,60,599,600,700,9000}){
        Gate g;
        Thumb rest[2]{{{},true},{{},true}},stroke[2]{{{},true},{{x,0},true}};
        uint64_t t=1000;
        for(;t<2000;t+=11) g.step(true,rest,false,t);
        g.step(true,stroke,false,t);
        REQUIRE(!g.pressing() && g.quiet());                    // the weapons first
        t+=hang;
        g.step(true,stroke,false,t);
        if(hang<Gate::kLead){REQUIRE(!g.pressing());t+=Gate::kLead;g.step(true,stroke,false,t);}
        REQUIRE(g.pressing()==(x<0?-1:1));
        t+=Gate::kPress;
        g.step(true,stroke,false,t);
        REQUIRE(!g.pressing() && g.quiet());
        for(int k=0;k<200;++k){t+=11;g.step(true,stroke,false,t);REQUIRE(!g.pressing());}   // and not again from the same stroke
        REQUIRE(!g.quiet());
    }
    return true;
}
int main(){
    if(!hung() || !reading() || !tester() || !answers() || !stale() || !buttons() || !weapons() || !noPurge() || !stands() || !lever() || !noise()) return 1;
    std::puts("choice pad OK");
    return 0;
}
