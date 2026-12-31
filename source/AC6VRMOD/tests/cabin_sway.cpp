// PITCH LOCK and the fingers (BACKLOG 177): the cabin leans with the AC, the pilot does not. A finger that keeps still in front of the panels works nothing, whatever
// the cabin does under it; one that goes at a button by its own way pushes it, as in a cabin that stands still, also when the panel has gone past it before.
// The real Cockpit::track(). No window and no game. Each time also as it was without cabin_sway.hpp: else this would say nothing.
//   cabin_sway_test [cockpit.ac6mesh] [rounds]      with the bought cabin the drawn hand is stopped by its panels, as in the headset
#define main handStopMain
#include "hand_stop.cpp"
#undef main
#include "cockpit.hpp"
#include "log.h"
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
namespace ervr {
void Log(LogLevel,const char*,...){}
}
namespace ac6 {
class Display {                 // the one friend of Cockpit
public:
    static void exposed(Cockpit& c,ID3D12PipelineState* p){c.exposure=p;}
    static void mapped(Cockpit& c){             // as with the cabin and the hands of the MOD
        c.switchesMapped=c.deskMapped=c.optionsMapped=c.buttonsMapped=c.masterMapped=c.glassMapped=true;
        c.pitchMapped=c.seatMapped=c.deckMapped=true;
        c.gloveCount=1;
        // Both arms can be driven: ARM TRACE has its switches. (REBOOT needs a device: it is the third of PanelButtons, by the same line as MUTE and SYSTEM.)
        c.traceSession=true;
        for(auto& rig:c.armRigs){rig.binding=1;for(int k=0;k<4;++k){rig.low[k]=-1;rig.high[k]=1;rig.current[k]=0;}}
    }
    static const GlovePose& shown(Cockpit& c,int side){return c.poses[side];}
    static Vec pad(Cockpit& c,int side){return c.pilot.assist[side];}
    static void begin(Cockpit& c){c.startup=true;c.ignition.reset();}
    static void stops(Cockpit& c,const HandSolid& solid){c.handStop.solid=solid;}
};
}
using namespace ac6;
namespace {
int failures;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);if(++failures>12) std::exit(1);}}while(0)
constexpr float degree=.01745329f;
Rot about(Vec axis,float angle){const float s=std::sin(angle*degree/2);return {axis.x*s,axis.y*s,axis.z*s,std::cos(angle*degree/2)};}
Rot lean(float pitch,float roll){return after(about({1,0,0},pitch),about({0,0,1},roll));}
float length(Vec v){return std::sqrt(dot(v,v));}
struct Dice {
    std::mt19937 bits;
    float in(float a,float b){return a+(b-a)*float(bits()>>8)/16777216.f;}
};

// How the cabin is thrown about, picture by picture.
constexpr const char* ways[]{"nods","rolls","both at once","jumps by 20 degrees","shot down","trembles"};
struct Throw {
    int way;
    Dice d{std::mt19937(177)};
    float pitch{},roll{};
    Rot next(int n){
        const float t=n/90.f;
        switch(way){
        case 0:pitch=45*std::sin(t*2.3f);roll=0;break;
        case 1:pitch=0;roll=45*std::sin(t*1.9f);break;
        case 2:pitch=45*std::sin(t*2.9f);roll=45*std::cos(t*2.1f);break;
        case 3:if(n%7==0){pitch=std::clamp(pitch+(d.bits()&1?20.f:-20.f),-45.f,45.f);roll=std::clamp(roll+(d.bits()&1?20.f:-20.f),-45.f,45.f);}break;
        case 4:{const float f=std::fmod(t,3.f);pitch=f<.4f?-45*f/.4f:f<2?-45+d.in(-3,3):-45*(3-f);roll=f<.4f?30*f/.4f:f<2?30+d.in(-3,3):30*(3-f);}break;
        default:pitch=d.in(-1.5f,1.5f);roll=d.in(-1.5f,1.5f);
        }
        return lean(pitch,roll);
    }
};
struct Face {const char* name;Vec at,push;bool thumb{};};
HandSolid panels;               // of the bought cabin, if there is one
std::vector<Face> faces(){
    std::vector<Face> f;
    for(int k=0;k<9;++k) f.push_back({"3x3",OptionPad::face(k),OptionPad::push});
    for(int k:{PanelButtons::Mute,PanelButtons::System}) f.push_back({k==PanelButtons::Mute?"MUTE":"SYSTEM",PanelButtons::face(k),PanelButtons::push});
    for(int k=0;k<3;++k) f.push_back({"desk",AuxSwitches::keyFace[AuxSwitches::DeskAccess+k],AuxSwitches::keyPush[AuxSwitches::DeskAccess+k]});
    f.push_back({"LEVER DETACH",ScanPanel::upper,ScanPanel::push});
    f.push_back({"ALLY TAG",ScanPanel::lower,ScanPanel::push});
    f.push_back({"IFF OVERRIDE",AllyButton::face,AllyButton::push});
    for(unsigned k=0;k<2;++k) f.push_back({"ARM TRACE",armtrace::Panel{}.tip(k),scale(VoicePanel::out,-1)});
    f.push_back({"the wheel",armtrace::TraceDial::top(),scale(VoicePanel::out,-1)});
    f.push_back({"VOL",VoicePanel::knob,scale(VoicePanel::out,-1)});
    f.push_back({"COM",VoicePanel::socket,scale(VoicePanel::out,-1)});
    f.push_back({"volume lever",MasterLever::socket,scale(VoicePanel::out,-1)});
    f.push_back({"starter",Ignition::buttons[Ignition::Starter],Ignition::push[Ignition::Starter]});
    for(int k=AuxSwitches::LeftArm;k<=AuxSwitches::RightShoulder;++k) f.push_back({"purge",AuxSwitches::buttons[k],AuxSwitches::push[k]});
    // What a thumb works as well.
    f.push_back({"VOL, thumb",VoicePanel::knob,scale(VoicePanel::out,-1),true});
    f.push_back({"COM, thumb",VoicePanel::socket,scale(VoicePanel::out,-1),true});
    f.push_back({"volume lever, thumb",MasterLever::socket,scale(VoicePanel::out,-1),true});
    for(int k=AuxSwitches::LeftArm;k<=AuxSwitches::RightShoulder;++k) f.push_back({"purge, thumb",AuxSwitches::buttons[k],AuxSwitches::push[k],true});
    return f;
}
// Those that are pushed by a finger: what is no button has its own ways to be worked, and a purge takes most of a second.
std::vector<Face> buttons(){
    auto f=faces();
    std::erase_if(f,[](const Face& x){const std::string n=x.name;return x.thumb || n=="VOL" || n=="COM" || n=="volume lever" || n=="the wheel" || n=="purge";});
    return f;
}
// Everything that a finger can change.
struct State {
    int keys;unsigned mask;float volume;bool com,mute;int master;bool automatic,detach;
    bool operator==(const State&) const=default;
};
struct Flight {
    std::unique_ptr<Cockpit> own=std::make_unique<Cockpit>();
    Cockpit& cabin=*own;
    Pair pair{};
    bool before;                // as it was without cabin_sway.hpp
    int keys{};
    unsigned serial[2]{};
    explicit Flight(bool old=false):before(old){
        pair.panel={about({0,1,0},31),{.3f,1.2f,-1.7f}};
        pair.time=5'000'000'000;
        Display::mapped(cabin);
        if(panels.ready()) Display::stops(cabin,panels);
        cabin.enableIgnition(false);
        const HandInput none[2]{};
        for(int n=0;n<90;++n) picture(none,{0,0,0,1});
        CHECK(!cabin.starting() && cabin.ignition.powered);
    }
    // An open hand, its forefinger straight, the tip at `p` of the cabin as it is seen under `tilt`; `turn`: how the hand is held, against that cabin.
    // `thumb`: a hand that is half closed, and the tip of its thumb.
    HandInput at(int i,Vec p,Rot turn,Rot tilt,bool thumb=false,bool curled=false) const {
        const XrPosef seen=Pair::shifted(Pair::leaned(pair.panel,tilt),cabin.seat.position);
        HandInput in{};
        in.hold=handhold::of("/interaction_profiles/oculus/touch_controller",i);
        in.tracked=in.oriented=true;
        in.position=seen.position;
        in.rotation=after(seen.orientation,turn);
        if(thumb){in.pressure=.3f;in.trigger=.6f;}
        GlovePose g;
        g.update(in,seen);
        // From far off the hand is not there at all: a place that is.
        for(int k=0;k<2;++k){
            const Vec d=minus(p,k?(thumb?AuxSwitches::thumbtip(g,i):Ignition::fingertip(g,i)):in.inSeat(seen));
            in.position=plus(in.position,rotate(seen.orientation,{d.x,d.y,-d.z}));
            g.update(in,seen);
            if(!thumb) g.index=curled?FingerPoint::relaxed:FingerPoint::straight;
        }
        return in;
    }
    void picture(const HandInput (&hands)[2],Rot tilt){
        pair.time+=11'111'111;
        pair.home=cabin.seat.position;
        pair.tilt=tilt;
        if(before) cabin.tiltWas=tilt;
        cabin.track(hands,pair,true);
        for(int i=0;i<2;++i){keys+=cabin.feel.click[i].serial!=serial[i];serial[i]=cabin.feel.click[i].serial;}
    }
    int count() const {return keys;}       // how often something has been worked: by its click
    State state() const {return {keys,cabin.armPanel.mask(),cabin.voice.volume,cabin.voice.enabled,cabin.voice.mute,cabin.master.place,cabin.scan.automatic,cabin.detach.want};}
};
// Where the tip of its forefinger is in the cabin under that lean.
Vec tip(const Flight& f,const HandInput& h,int i,Rot tilt){
    GlovePose g;
    g.update(h,Pair::shifted(Pair::leaned(f.pair.panel,tilt),f.cabin.seat.position));
    g.index=FingerPoint::straight;
    return Ignition::fingertip(g,i);
}
// A thing that stands still, by the Pair itself.
void geometry(){
    Dice d{std::mt19937(1)};
    float most=0,moved=0;
    for(int n=0;n<20000;++n){
        Pair a{};
        a.panel={after(about({0,1,0},d.in(-180,180)),about({1,0,0},d.in(-5,5))),{d.in(-2,2),d.in(0,2),d.in(-2,2)}};
        a.home={d.in(-.1f,.1f),d.in(-.1f,.1f),d.in(-.2f,.2f)};
        Pair b=a;
        a.tilt=n%5?lean(d.in(-45,45),d.in(-45,45)):Rot{0,0,0,1};
        b.tilt=n%7?lean(d.in(-45,45),d.in(-45,45)):Rot{0,0,0,1};
        HandInput h{};
        h.position=plus(a.panel.position,{d.in(-1,1),d.in(-1,1),d.in(-1,1)});
        const Vec was=h.inSeat(a.cabin()),now=h.inSeat(b.cabin());
        const CabinSway sway{a.tilt,b.tilt,plus(eyePoint,a.home)};
        most=std::max(most,length(minus(minus(now,was),sway.at(now))));
        moved=std::max(moved,length(minus(now,was)));
        const CabinSway none{b.tilt,b.tilt,plus(eyePoint,a.home)};
        const Vec zero{},still=none.at(now);
        CHECK(!none.moves && !std::memcmp(&zero,&still,sizeof zero));
    }
    CHECK(most<2e-5f && moved>.5f);
    std::printf("a thing that stands still: up to %.0f cm past it, right to %.3f mm\n",double(moved*100),double(most*1000));
}
// The hands keep still, and tremble by a millimetre as hands do. The panels go to and fro past them.
int still(bool before,int rounds){
    Dice d{std::mt19937(before?1u:2u)};
    int worked=0,cases=0,through=0;
    std::map<std::string,int> which;
    auto f=std::make_unique<Flight>(before);
    for(int n=0;n<rounds;++n) for(const Face& face:faces()) for(int way=0;way<6;++way){
        Throw t{way};
        t.d.bits.seed(unsigned(n*1000+way));
        const int begins=int(d.in(0,200)),side=face.at.x>0;
        const Vec x{1,0,0},y{0,face.push.z,-face.push.y};
        const Vec p=plus(face.at,plus(scale(face.push,-d.in(.004f,.040f)),plus(scale(x,d.in(-.015f,.015f)),scale(y,d.in(-.015f,.015f)))));
        const Rot turn=after(about({0,1,0},d.in(-30,30)),about({1,0,0},d.in(-20,50))),first=t.next(begins);
        HandInput hands[2]{};
        const HandInput rests=f->at(side,p,turn,first,face.thumb);
        const auto put=[&](Rot tilt){
            hands[side]=rests;
            hands[side].position=plus(rests.position,{d.in(-.0005f,.0005f),d.in(-.0005f,.0005f),d.in(-.0005f,.0005f)});
            f->picture(hands,tilt);
        };
        const HandInput none[2]{};
        for(int k=0;k<3;++k) f->picture(none,first);
        for(int k=0;k<20;++k) put(first);
        const State was=f->state();
        bool behind=false;
        for(int k=1;k<=180;++k){
            const Rot tilt=t.next(begins+k);
            put(tilt);
            const Vec at=minus(tip(*f,rests,side,tilt),face.at);
            behind|=dot(at,face.push)>0 && length(at)<.2f;
        }
        for(int k=0;k<3;++k) f->picture(none,first);
        ++cases;through+=behind;
        if(!(f->state()==was)){
            ++worked;++which[face.name];
            if(!before && worked<=8){
                const State now=f->state();
                std::printf("  %s, a cabin that %s: keys %d, rockers %u -> %u, COM %d -> %d, VOL %.2f -> %.2f, volume lever %d -> %d\n",face.name,ways[way],now.keys-was.keys,was.mask,now.mask,
                            was.com,now.com,double(was.volume),double(now.volume),was.master,now.master);
            }
            f=std::make_unique<Flight>(before);
        }
    }
    std::printf("%s: hands that keep still, %d times, the hand behind the panel in %d: something worked in %d",before?"as it was":"now",cases,through,worked);
    for(const auto& [name,times]:which) std::printf("%s %s %d",name==which.begin()->first?":":",",name.c_str(),times);
    std::printf("\n");
    CHECK(through>cases/5);
    return worked;
}
// A finger that goes at a button. `sways`: 0 the cabin leans and keeps so, 1 it sways gently meanwhile.
void pushes(int rounds){
    Dice d{std::mt19937(3)};
    for(int sways=0;sways<2;++sways){
        int tried=0,same=0,none=0,more=0;
        std::map<std::string,int> which;
        for(int n=0;n<rounds;++n) for(const Face& face:buttons()){
            const int side=face.at.x>0;
            const float pitch=d.in(-40,40),roll=d.in(-40,40),phase=d.in(0,6.28f),speed=d.in(.3f,1.f);
            const Rot turn=after(about({0,1,0},d.in(-20,20)),about({1,0,0},d.in(0,40)));
            int got[2]{};
            for(int leans=0;leans<2;++leans){
                Flight f;
                HandInput hands[2]{};
                const auto tilt=[&](int k){
                    if(!leans) return Rot{0,0,0,1};
                    const float s=sways==1?8*std::sin(phase+k*.0233f):0.f;       // to and fro in 3 s, up to 17 degrees a second
                    return lean(pitch+s,roll+.6f*s);
                };
                const Vec from=plus(face.at,scale(face.push,-.035f));
                int k=0;
                for(;k<8;++k){hands[side]=f.at(side,from,turn,tilt(k));f.picture(hands,tilt(k));}
                const auto before=f.count();
                const int pictures=std::max(3,int(.055f/speed*90));
                for(int q=1;q<=pictures;++q,++k){hands[side]=f.at(side,plus(from,scale(face.push,.055f*q/pictures)),turn,tilt(k));f.picture(hands,tilt(k));}
                for(int q=0;q<3;++q,++k){hands[side]=f.at(side,plus(from,scale(face.push,.055f)),turn,tilt(k));f.picture(hands,tilt(k));}
                got[leans]=f.count()-before;
            }
            ++tried;
            same+=got[0]==got[1] && got[0]>0;
            if(!got[1]) ++none;
            if(got[1]>got[0]) ++more;
            if(got[1]!=got[0] || !got[0]) ++which[std::string(face.name)+(got[0]?"":" (nor in one that stands still)")];
        }
        constexpr const char* how[]{"leans","sways gently"};
        std::printf("a finger that pushes, in a cabin that %s: %d times, as in one that stands still %d, nothing %d, more %d",how[sways],tried,same,none,more);
        for(const auto& [name,times]:which) std::printf(", %s %d",name.c_str(),times);
        std::printf("\n");
        CHECK(tried>rounds*12 && same==tried);
    }
}
// The panels come past a finger that keeps still, as they do: a lean carries what is in front of the pilot mostly to the side, and the finger ends 3 cm behind a button, 5 to
// 20 cm beside which it has gone in. That works nothing. Then the pilot draws back and pushes that button: as well as one whose finger has gone in there by its own way, in a
// cabin that stands still; and always once he has drawn it out.
// The drawn finger lies up to 2 cm beside where the real one is, and so now and then right on the edge of the button, where a tenth of a millimetre decides. Such a one is told by the
// cabin that stands still alone: there the button does not go in from a millimetre further to every side either.
void past(int rounds){
    Dice d{std::mt19937(5)};
    struct Way {float back;int tried,once,more,still,worse,edge;} ways_[]{{.008f},{.015f},{.030f},{.050f}};
    std::map<std::string,int> which;
    int alone=0;
    for(int n=0;n<rounds;++n) for(const Face& face:buttons()){
        const int side=face.at.x>0;
        const Rot turn=after(about({0,1,0},d.in(-20,20)),about({1,0,0},d.in(0,40)));
        const float pitch=d.in(-30,30),roll=d.in(-30,30),deep=.030f;
        const Rot to=lean(pitch,roll);
        Rot away=to;
        float least=1,by_=0;
        HandInput rests{};
        {
            const Flight f;
            rests=f.at(side,plus(face.at,scale(face.push,deep)),turn,to);
            for(int a=0;a<360;a+=10) for(float by=2;by<=40;by+=1){
                const Rot q=lean(pitch+by*std::cos(a*degree),roll+by*std::sin(a*degree));
                const Vec at=minus(tip(f,rests,side,q),face.at);
                const float z=dot(at,face.push),beside=length(minus(at,scale(face.push,z)));
                if(z<-.020f && z>-.08f && beside<least){least=beside;away=q;by_=by;}
            }
        }
        if(least>=1) continue;
        const int pictures=std::max(20,int(by_*1.5f));
        const auto comes=[&](int q){
            const float p=q/float(pictures);
            return Rot{away.x+(to.x-away.x)*p,away.y+(to.y-away.y)*p,away.z+(to.z-away.z)*p,away.w+(to.w-away.w)*p};
        };
        for(auto& way:ways_){
            const auto run=[&](bool own,Vec beside){
                Flight f;
                HandInput h[2]{};
                h[side]=rests;
                // By itself: along the same way in the cabin, that leans and keeps so.
                const auto step=[&](int q){
                    if(own){h[side]=f.at(side,tip(f,rests,side,comes(q)),turn,to);f.picture(h,to);}
                    else f.picture(h,comes(q));
                };
                for(int q=0;q<8;++q) step(0);
                const State start=f.state();
                for(int q=1;q<=pictures;++q) step(q);
                h[side]=rests;
                for(int q=0;q<6;++q) f.picture(h,to);
                if(!own) alone+=!(f.state()==start);
                const auto go=[&](float from,float by,float speed){
                    const int m=std::max(4,int(std::abs(by)/speed*90));
                    for(int q=1;q<=m;++q){h[side]=f.at(side,plus(plus(face.at,beside),scale(face.push,from+by*q/m)),turn,to);f.picture(h,to);}
                };
                go(deep,-way.back,.2f);
                const auto before=f.count();
                go(deep-way.back,way.back+.016f,.4f);
                for(int q=0;q<3;++q) f.picture(h,to);
                return f.count()-before;
            };
            const int got[2]{run(false,{}),run(true,{})};
            ++way.tried;way.once+=got[0]==1;way.more+=got[0]>1;way.still+=got[1]==1;
            if(got[0]!=1 && got[1]==1){
                const Vec up{0,face.push.z,-face.push.y};
                bool sure=true;
                for(const Vec v:{Vec{.001f,0,0},Vec{-.001f,0,0},scale(up,.001f),scale(up,-.001f)}) sure&=run(true,v)==1;
                ++(sure?way.worse:way.edge);
                ++which[std::string(face.name)+" "+std::to_string(int(way.back*1000+.5f))+" mm"+(sure?"":", on its edge")];
            }
        }
    }
    for(const auto& way:ways_){
        std::printf("the panels have come past the finger, that draws back %.0f mm and pushes: %d times, once %d, more %d; in a cabin that stands still once %d; there but not here %d, and on an edge %d\n",
                    double(way.back*1000),way.tried,way.once,way.more,way.still,way.worse,way.edge);
        CHECK(way.tried>rounds*12 && !way.worse && way.edge<=rounds/4 && way.once>=way.still && !way.more && (way.back<.045f || way.once==way.tried));
    }
    for(const auto& [name,times]:which) std::printf("  %s: %d\n",name.c_str(),times);
    CHECK(alone==0);
}
// A panel that comes straight at the finger, 4 cm past it: that works nothing, and from there the finger pushes the button by going on, once. So it is with the keys of the desk.
void straight(){
    for(const float speed:{.05f,.3f,1.5f}) for(const Vec push:{Vec{0,-1,0},Vec{0,0,1},OptionPad::push}){
        const PushSpot spot{0,{0,.7f,.3f},push,.012f,.012f,.012f,.012f};
        const Vec up=spot.up();
        const auto run=[&](bool before){
            PushFinger f;
            const float r=.5f;                      // the eyes so far to its side: there a lean carries it straight on
            const Vec eyes=plus(spot.face,scale(up,r));
            float z=-.020f;
            int worked=0;
            const auto at=[&](float deep){return plus(spot.face,scale(push,deep));};
            for(int n=0;n<5;++n){f.step(at(z),std::span(&spot,1));worked+=f.fired;}
            Rot lean_{0,0,0,1};
            while(z<.040f){
                // By a turn of the cabin about the eyes the place goes `by` along the push.
                const float by=std::min(speed/90,.012f);
                const Rot now=after(about({1,0,0},by/r/degree),lean_);
                CabinSway sway{lean_,now,eyes};
                const float goes=dot(sway.at(at(z)),push);
                if(goes<0) sway=CabinSway{now,lean_,eyes};
                z+=std::abs(goes);
                f.step(at(z),std::span(&spot,1),before?CabinSway{}:sway);
                worked+=f.fired;
            }
            const int came=worked;
            for(int n=1;n<=6;++n){f.step(at(z+.016f*n/6),std::span(&spot,1));worked+=f.fired;}
            return std::pair{came,worked-came};
        };
        const auto [came,then]=run(false);
        CHECK(came==0 && then==1);
        CHECK(run(true).first==1);
    }
}
}
static void rockerMemory(){
    Flight f;
    const Rot level{0,0,0,1};
    unsigned want=0;
    for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k){
        const bool thumb=k%2==0;
        HandInput h[2]{};
        const auto stroke=[&](float z){
            const auto p=plus(AuxSwitches::buttons[k],scale(AuxSwitches::push[k],z));
            h[0]=f.at(0,p,after(about({0,1,0},12),about({1,0,0},20)),level,thumb);
            f.picture(h,level);
        };
        for(int t=0;t<10;++t) stroke(-.060f);
        stroke(-.012f);stroke(.001f);
        CHECK(f.cabin.aux.pulse==AuxSwitches::None && f.cabin.purged==want);
        stroke(.010f);
        want|=1u<<(k-AuxSwitches::LeftArm);
        CHECK(f.cabin.aux.pulse==k && f.cabin.purged==want);
        for(int t=0;t<90;++t){
            stroke(.010f);CHECK(f.cabin.aux.pulse==AuxSwitches::None);
        }
        stroke(-.060f);f.cabin.clearInput();
        CHECK(!f.cabin.aux.packed() && f.cabin.purged==want);
        f.cabin.menuUp=true;stroke(-.060f);f.cabin.menuUp=false;
        CHECK(f.cabin.purged==want);
    }
    CHECK(f.cabin.purged==15);
    f.cabin.sortie();
    CHECK(f.cabin.purged==0);
}
// Full control path: keep the trigger at zero with the touch sensor on.
static void curledSwitches(){
    constexpr Rot level{0,0,0,1};
    int hits=0,attempts=0;
    for(int side:{0,1}) for(bool squeeze:{false,true})
    for(int key=0;key<Ignition::switches+4;++key){
        const bool start=key<Ignition::switches;
        const int k=key-Ignition::switches+AuxSwitches::LeftArm;
        const Vec face=start?Ignition::buttons[key]:AuxSwitches::buttons[k];
        const Vec push=start?Ignition::push[key]:AuxSwitches::push[k];
        Flight f;
        if(start) Display::begin(f.cabin);
        HandInput hands[2]{};
        int hit=0,wrong=0,extended=0;
        for(int n=0;n<70;++n){
            const float d=std::clamp((n-34)*.003f,-.085f,.016f);
            auto& hand=hands[side];
            hand=f.at(side,plus(face,scale(push,d)),after(about({0,1,0},side?-12.f:12.f),about({1,0,0},20)),level,false,true);
            hand.touch=1;hand.trigger=0;hand.thumb=1;
            if(squeeze){hand.pressure=.70f;hand.force=true;hand.fingers=1;}
            f.picture(hands,level);
            const auto& draw=Display::shown(f.cabin,side);
            if(n>=25 && (std::abs(draw.index-FingerPoint::relaxed)>.002f || draw.actuator[2]!=0)) ++extended;
            const int worked=f.cabin.ignition.worked[side];
            const auto pulse=f.cabin.aux.pulse;
            if(start) hit+=worked==key;
            else hit+=pulse==k;
            wrong+=pulse!=AuxSwitches::None && (start || pulse!=k);
            wrong+=worked>=0 && (!start || worked!=key);
        }
        ++attempts;
        if(hit!=1 || wrong || extended) std::printf("curled side %d squeeze %d key %d hit %d wrong %d pose %d\n",side,squeeze,key,hit,wrong,extended);
        hits+=hit==1 && !wrong && !extended;
    }
    std::printf("Curled index: %d/%d touches, single press, same bent pad\n",hits,attempts);
    CHECK(hits==48);
}
// A hard approach past the purge rockers to PILOT at 190 cm (drawn_push, seed 128).
// Do this with Cockpit::track itself: letting a simulated panel decide that it
// is disabled cannot verify the interlock.
static void pilotTab(bool startup){
    const int was=viewchoice::get(viewchoice::BodySize);
    viewchoice::choose(viewchoice::BodySize,6);
    Flight f;
    if(startup)Display::begin(f.cabin);
    const Rot orientation=after(about({0,1,0},-28.571f),after(about({1,0,0},-10.551f),about({0,0,1},-75.782f)));
    HandInput hands[2]{};
    auto& hand=hands[0];
    hand.oriented=hand.tracked=true;
    hand.pressure=.8f;hand.touch=0;hand.thumb=1;
    int presses=0;
    for(int n=0;n<=48;++n){
        const auto seen=Pair::shifted(f.pair.panel,f.cabin.seat.position);
        // Include the slight lateral movement of the thumb on entry.
        constexpr Vec way[]={{-.542270f,.571114f,.172872f},{-.539158f,.565459f,.185491f},
          {-.536146f,.559263f,.198551f},{-.532824f,.552334f,.211833f},{-.528941f,.544951f,.225022f},
          {-.524533f,.537685f,.237844f},{-.519904f,.531032f,.250179f},{-.515468f,.525093f,.262117f},
          {-.511544f,.519510f,.273916f},{-.508188f,.513697f,.285891f},{-.505166f,.507214f,.298286f},
          {-.502075f,.500054f,.311164f},{-.498682f,.492876f,.323932f}};
        const Vec pos=way[std::clamp(std::min(n,48-n),0,12)];
        hand.rotation=after(seen.orientation,orientation);
        hand.position=seen.position;
        const Vec d=minus(pos,hand.inSeat(seen));
        hand.position=plus(hand.position,rotate(seen.orientation,{d.x,d.y,-d.z}));
        f.pair.time+=13'888'889-11'111'111;
        f.picture(hands,{0,0,0,1});
        CHECK(bodysize::step==6 && f.cabin.starting()==startup);
        CHECK(f.cabin.aux.pulse==AuxSwitches::None && !f.cabin.purged);
        const int key=f.cabin.ignition.worked[0];
        CHECK(key<0 || key==Ignition::TabPilot);
        presses+=key==Ignition::TabPilot;
    }
    CHECK(presses==int(startup));
    viewchoice::choose(viewchoice::BodySize,was);
    bodysize::follow();
}
static void buttonWrist(){
    constexpr Rot level{0,0,0,1};
    int shots=0,guided=0;
    float move=0,angle=0,tipMax=0,jitter=0;
    for(int side:{0,1}) for(int key=0;key<Ignition::Count+8;++key){
        const bool start=key<Ignition::Count,thumb=key>=Ignition::Count+4;
        const int rock=AuxSwitches::LeftArm+(key-Ignition::Count)%4;
        const Vec face=start?Ignition::buttons[key]:AuxSwitches::buttons[rock];
        const Vec push=start?Ignition::push[key]:AuxSwitches::push[rock];
        Flight flight;
        if(start) Display::begin(flight.cabin);
        HandInput hands[2]{};
        bool nudged=false;
        Vec prev{};
        for(int n=0;n<130;++n){
            const float stroke=std::clamp((n-20)*.002f,-.04f,.011f);
            const float noise=n>30 && n<60?(n%2?.00025f:-.00025f):0.f;
            const Vec aim=plus(plus(face,{.006f+noise,0,0}),scale(push,stroke));
            const Rot turn=after(about({0,1,0},side?-12.f:12.f),about({1,0,0},20));
            hands[side]=flight.at(side,aim,turn,level,thumb);
            flight.picture(hands,level);
            GlovePose real;
            real.update(hands[side],Pair::shifted(flight.pair.panel,flight.cabin.seat.position));
            const auto& draw=Display::shown(flight.cabin,side);
            CHECK(real.visible && draw.visible);
            if(n<10 || draw.actuator[3]!=0) continue;
            ++shots;
            const Vec delta=minus(Pilot::nativeWrist(draw,side),Pilot::nativeWrist(real,side));
            move=std::max(move,1000*length(delta));
            angle=std::max(angle,57.29578f*std::max(length(minus(draw.basis.forward,real.basis.forward)),length(minus(draw.basis.up,real.basis.up))));
            if(n>62) jitter=std::max(jitter,1000*length(minus(delta,prev)));
            prev=delta;
            const float by=1000*length(Display::pad(flight.cabin,side));
            nudged|=by>.05f;
            tipMax=std::max(tipMax,by);
        }
        guided+=nudged;
    }
    std::printf("Panel reach %d frames, %d guided paths, max wrist %.4f mm, rotation chord %.5f rad, still drift %.4f mm, pad %.3f mm\n",
                shots,guided,move,angle/57.29578f,jitter,tipMax);
    CHECK(shots>=4000 && guided==34);
    CHECK(move<.01f && angle<.001f && jitter<.01f && tipMax<=3.001f);
}
#ifndef AC6_FLIGHT_ONLY      // bent_finger.cpp takes the Flight alone
int main(int argc,char** argv){
    std::vector<Vertex> mesh;
    if(argc>1 && std::strlen(argv[1])>3){
        if(!::cabin(argv[1],mesh)){std::printf("no cabin\n");return 2;}
        HandSolidParts::fill(panels,std::span<const Vertex>(mesh));
        CHECK(panels.ready());
        --argc;++argv;
    }
    std::printf(panels.ready()?"the drawn hand is stopped by the panels\n":"without the panels\n");
    const int rounds=argc>1?std::atoi(argv[1]):8;
    rockerMemory();
    curledSwitches();
    pilotTab(true);pilotTab(false);
    buttonWrist();
    geometry();
    straight();
    const int was=still(true,rounds),now=still(false,rounds*2);
    CHECK(was>rounds*10 && now==0);
    pushes(rounds);
    past(rounds);
    std::printf(failures?"FAILED\n":"PASS a finger works what it goes at by itself, and nothing that sways into it\n");
    return failures!=0;
}
#endif
