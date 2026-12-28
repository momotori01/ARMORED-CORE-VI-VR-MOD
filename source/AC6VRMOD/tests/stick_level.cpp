// PITCH LOCK and the hands (BACKLOG 177): the cabin leans with the AC, the pilot does not. What a hand does with a stick that it holds is its own: the same
// hands, once in a cabin that stands still and once in one that is thrown about, give the same pad in every picture, bit for bit. The sticks are taken where they
// are seen and where they are when nothing leans, the glove goes the way between the two, and works nothing meanwhile.
// The real Cockpit::track(), and around it what Display does with the hands. No window and no game.
//   stick_level_test [quick | hands.tsv]      without the long part; or with a recording: what those hands held, in a cabin that is thrown about
#include "lean_hand.hpp"
#include "cockpit.hpp"
#include "desktop_view.hpp"
#include "hand_replay.hpp"
#include "log.h"
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
namespace ervr {
void Log(LogLevel,const char*,...){}
}
namespace ac6 {
class Display {                 // the one friend of Cockpit
public:
    static void mapped(Cockpit& c,bool switches=true){          // as with the cabin and the hands of the MOD
        c.switchesMapped=c.deskMapped=c.optionsMapped=c.buttonsMapped=c.masterMapped=switches;
        c.pitchMapped=c.seatMapped=c.deckMapped=true;
        c.gloveCount=1;
    }
    static const GlovePose& drawn(const Cockpit& c,int i){return c.poses[i];}
};
}
using namespace ac6;
namespace {
int failures;
#define CHECK(x) do{if(!(x)){std::printf("FAILED line %d: %s\n",__LINE__,#x);if(++failures>12) std::exit(1);}}while(0)
constexpr float degree=.01745329f,wrist=30;       // a controller is held with its end up when the hand lies round an upright stick
constexpr const char* controllers[]{"/interaction_profiles/valve/index_controller","/interaction_profiles/oculus/touch_controller","/interaction_profiles/htc/vive_controller"};
Rot about(Vec axis,float angle){const float s=std::sin(angle*degree/2);return {axis.x*s,axis.y*s,axis.z*s,std::cos(angle*degree/2)};}
Rot lean(float pitch,float roll){return after(about({1,0,0},pitch),about({0,0,1},roll));}
float length(Vec v){return std::sqrt(dot(v,v));}

// How the cabin is thrown about, picture by picture.
constexpr const char* ways[]{"nods","rolls","both at once","jumps by 20 degrees","shot down","trembles"};
struct Throw {
    int way;
    std::mt19937 bits{177};
    float pitch{},roll{};
    float any(float a,float b){return a+(b-a)*float(bits()>>8)/16777216.f;}
    Rot next(int n){
        const float t=n/90.f;
        switch(way){
        case 0:pitch=45*std::sin(t*2.3f);roll=0;break;
        case 1:pitch=0;roll=45*std::sin(t*1.9f);break;
        case 2:pitch=45*std::sin(t*2.9f);roll=45*std::cos(t*2.1f);break;
        case 3:if(n%7==0){pitch=std::clamp(pitch+(bits()&1?20.f:-20.f),-45.f,45.f);roll=std::clamp(roll+(bits()&1?20.f:-20.f),-45.f,45.f);}break;
        case 4:{const float f=std::fmod(t,3.f);pitch=f<.4f?-45*f/.4f:f<2?-45+any(-3,3):-45*(3-f);roll=f<.4f?30*f/.4f:f<2?30+any(-3,3):30*(3-f);}break;
        default:pitch=any(-1.5f,1.5f);roll=any(-1.5f,1.5f);
        }
        return lean(pitch,roll);
    }
};
// A hand by its place beside its stick, in a cabin that stands upright.
struct Hand {
    Vec at{};
    float pitch{},yaw{},roll{};
    float grip{},fingers=-1,trigger{};
    XrVector2f thumb{};
    bool click{},lower{},upper{},gone{};
    float unseen{};             // for so long, seconds: its controller answers, and nobody sees where it is
};
struct Flight {
    std::unique_ptr<Cockpit> own=std::make_unique<Cockpit>();
    Cockpit& cabin=*own;
    Pair pair{};
    const char* controller;
    bool force;
    armtrace::HandGate gate[2];
    HandInput raw[2]{};
    Buttons b[2]{};
    XINPUT_GAMEPAD pad{};
    bool live{};
    Rot was{0,0,0,1};           // the lean of the last pictures
    int keys{};                 // what the fingers worked
    unsigned serial[2]{};
    explicit Flight(int what=0,bool switches=true):controller(controllers[what]),force(what==0){
        pair.panel={about({0,1,0},31),{.3f,1.2f,-1.7f}};
        pair.time=5'000'000'000;
        Display::mapped(cabin,switches);
        cabin.enableIgnition(false);
        for(int n=0;n<90;++n) picture();
        CHECK(!cabin.starting() && cabin.ignition.powered);
    }
    HandInput input(int i,const Hand& f) const {
        HandInput h{};
        h.hold=handhold::of(controller,i);
        if(f.gone) return h;
        h.tracked=h.oriented=true;h.force=force;
        if(f.unseen>0){h.tracked=h.oriented=false;h.unseen=f.unseen;}
        const XrPosef upright=Pair::shifted(pair.panel,cabin.seat.position);
        const Vec d=minus(plus(plus(grips[i],{cabin.decks.off[i],0,0}),f.at),eyePoint);
        h.position=plus(upright.position,rotate(upright.orientation,{d.x,d.y,2-d.z}));
        h.rotation=after(upright.orientation,after(about({0,1,0},f.yaw),after(about({1,0,0},f.pitch),about({0,0,1},f.roll))));
        h.pressure=f.grip;h.fingers=f.fingers;h.trigger=f.trigger;h.stick=f.thumb;h.click=f.click;h.primary=f.lower;h.secondary=f.upper;
        return h;
    }
    // The same hand, but where the leaning cabin carries that place: what a pilot does who looks.
    HandInput seen(int i,const Hand& f,Rot tilt) const {
        HandInput h=input(i,f);
        const XrPosef a=Pair::shifted(pair.panel,cabin.seat.position),b=Pair::shifted(Pair::leaned(pair.panel,tilt),cabin.seat.position);
        h.position=plus(b.position,rotate(b.orientation,rotate(inverse(a.orientation),minus(h.position,a.position))));
        return h;
    }
    void picture(const Hand& l={},const Hand& r={},Rot tilt={0,0,0,1}){const HandInput h[2]{input(0,l),input(1,r)};picture(h,tilt);}
    void picture(const HandInput (&hands)[2],Rot tilt={0,0,0,1}){
        std::copy_n(hands,2,raw);
        pair.time+=11'111'111;
        // Display::start, before there is a camera: the cabin as the last pictures had it.
        {
            const XrPosef leaned=Pair::leaned(pair.panel,was);
            const Vec home=cabin.seat.position;
            const Stands at{Pair::shifted(leaned,home),Pair::shifted(pair.panel,home)};
            bool zone[2],busy[2];
            for(int i=0;i<2;++i){
                const Vec p=raw[i].inSeat(at.seen);
                const auto within=[](Vec d,float r){return dot(d,d)<r*r;};
                const bool grip=raw[i].tracked && (cabin.leverHas(raw[i],i,at) || within(minus(p,SeatHome::nearest(p)),SeatHome::capture) ||
                                within(minus(p,plus(EjectHandle::grip,Pilot::seated(home,bodysize::scale()).seat)),EjectHandle::capture));
                zone[i]=cabin.detach.reaches(i,raw[i],grip,at);
                busy[i]=cabin.levers.side[i].latched || cabin.seat.owner!=i && (cabin.leverHas(raw[i],i,at) || cabin.decks.covers(p));
            }
            const bool shift[2]{};
            cabin.detach.feel(raw,zone,shift,at,cabin.decks.off,true,live,pair.time);
            const HandInput grasping[2]{cabin.detach.taking(raw[0],0),cabin.detach.taking(raw[1],1)};
            cabin.seat.update(grasping,Stands{leaned,pair.panel},cabin.seatLever(),busy,pair.time);
        }
        pair.home=cabin.seat.position;
        pair.tilt=was=tilt;
        cabin.track(raw,pair,true);
        for(int i=0;i<2;++i){keys+=cabin.feel.click[i].serial!=serial[i];serial[i]=cabin.feel.click[i].serial;}
        // Display::copy.
        const unsigned mask=cabin.armPanel.mask();
        const auto event=cabin.aux.pulse;
        const bool isolated=cabin.traceBoundary || cabin.ignition.pausePulse || event>=AuxSwitches::LeftArm;
        for(int i=0;i<2;++i) if(cabin.detach.side[i].came || cabin.detach.side[i].went) for(int k=0;k<2;++k) gate[k].buttonsRest(k==i);
        for(int i=0;i<2;++i){
            const auto& h=raw[i];
            b[i]={};
            b[i].stick=h.stick;b[i].trigger=h.trigger;b[i].click=h.click;b[i].primary=h.primary;b[i].secondary=h.secondary;
            const bool out=cabin.detach.out(i);
            if(cabin.detach.turned(i) || cabin.detach.side[i].came || cabin.detach.side[i].went) gate[i].stickRests();
            gate[i].filter(b[i],h,(cabin.levers.side[i].latched || out) && !cabin.starting() && !cabin.handsRest,mask!=0 && !out,isolated,false,out && cabin.detach.flies(i));
        }
        live=!cabin.starting() && !cabin.handsRest && !cabin.adjusting() && !mask && !isolated;
        pad={};
        if(!cabin.adjusting()) pad=cabin.detach.any()?cabin.detach.pad(mask,cabin.levers,cabin.levers,b,b,event,cabin.ignition.pausePulse):armtrace::pad(mask,cabin.levers,b,event,cabin.ignition.pausePulse);
    }
    const Handle& stick(int i) const {return cabin.levers.side[i];}
    Vec glove(int i) const {return Display::drawn(cabin,i).basis.position;}
    bool nothingElse() const {return cabin.seat.owner<0 && cabin.eject.owner<0 && cabin.gripPick.pitch<0 && cabin.deckPick.hand<0;}
};
bool same(XrVector2f a,XrVector2f b){return !std::memcmp(&a,&b,sizeof a);}
bool same(const Flight& a,const Flight& b){
    for(int i=0;i<2;++i){
        const auto &x=a.stick(i),&y=b.stick(i);
        const float s=x.turn(),t=y.turn();
        if(x.latched!=y.latched || !same(x.axis,y.axis) || !same(x.lean(),y.lean()) || std::memcmp(&s,&t,sizeof s)) return false;
        if(a.cabin.detach.out(i)!=b.cabin.detach.out(i)) return false;
    }
    return !std::memcmp(&a.pad,&b.pad,sizeof a.pad);
}
// What the hands do. 0: taken, and then they do not move at all. 1: they fly and press everything. 2: they hold lightly, with a straight forefinger.
// 3: they let go again and again, and take hold where the stick is when nothing leans. 4: they fly, and the headset loses them again and again, for up to six
// seconds. 5: they are none, but follow a gamepad (Display::followPad).
constexpr const char* doings[]{"keep still","fly","hold lightly","let go and take hold","are lost from sight","follow a gamepad"};
constexpr int does=6;
XINPUT_GAMEPAD played(int n){
    const float t=n/90.f;
    XINPUT_GAMEPAD p{};
    if(n<40) return p;
    p.sThumbLX=SHORT(30000*std::sin(t*2.1f));p.sThumbLY=SHORT(30000*std::cos(t*1.7f));p.sThumbRX=SHORT(30000*std::sin(t*1.3f));p.sThumbRY=SHORT(30000*std::sin(t*2.9f));
    p.bLeftTrigger=std::sin(t*4)>0?255:0;p.bRightTrigger=std::cos(t*3)>.3f?255:0;
    return p;
}
Hand doing(int what,int n,int i,bool force){
    Hand h;
    const float t=n/90.f+3*i;
    const float shut=force?.45f:.95f;
    h.pitch=wrist+4.f*i;h.yaw=i?6.f:-6.f;
    h.at={.006f*i,.004f,-.005f};
    h.grip=n<25?0.f:shut;
    if(force) h.fingers=h.grip>0?.9f:.1f;
    if(what==0 || n<40) return h;
    if(what==4 && n%(i?120:300)>=60 && n%(i?120:300)<(i?90:280)) h.unseen=(n%(i?120:300)-59)/90.f*(i?1.f:2.4f);
    if(what==1 || what==3 || what==4){
        h.at=plus(h.at,{.055f*std::sin(t*1.7f),.015f*std::sin(t*.9f),.06f*std::sin(t*1.1f)});
        h.pitch+=22*std::sin(t*1.3f);h.roll=20*std::sin(t*.8f);h.yaw+=24*std::sin(t*1.9f);
    }
    if(what==1){
        h.trigger=std::max(0.f,std::sin(t*4));
        h.lower=std::sin(t*3.1f)>.6f;h.upper=std::sin(t*2.7f)>.7f;h.click=std::sin(t*1.7f)>.93f;
        h.thumb={std::sin(t*2.2f)*(std::sin(t*.6f)>.2f),std::cos(t*1.8f)*(std::sin(t*.6f)>.2f)};
    }
    if(what==2){h.grip=force?.03f:.60f;if(force) h.fingers=.55f;h.at=plus(h.at,{.02f*std::sin(t),.02f,.01f});}
    if(what==3 && n%150>=110){h.grip=0;if(force) h.fingers=.1f;}
    return h;
}

// The same hands in a cabin that stands still, and in one that is thrown about.
void unmoved(){
    long pictures=0,held=0,pressed=0,takes=0,hidden=0,played_=0;
    float most=0,far_=0;
    for(int controller=0;controller<3;++controller) for(int how=0;how<8;++how) for(int what=0;what<does;++what) for(int way=0;way<6;++way){
        const bool toggle=how&1,twist=how&2,push=how&4;
        if(toggle && what==3 || what==5 && (toggle || controller)) continue;
        if(controller && toggle && push && way>2) continue;
        Flight still(controller),thrown(controller);
        for(Flight* f:{&still,&thrown}){f->cabin.levers.toggle=toggle;f->cabin.levers.select(push,twist);}
        Throw t{way};
        for(int n=0;n<540;++n){
            const Hand l=doing(what,n,0,controller==0),r=doing(what,n,1,controller==0);
            const Rot tilt=n<34?Rot{0,0,0,1}:t.next(n);
            if(what==5) for(Flight* f:{&still,&thrown}){
                const auto pad=played(n);
                const XrPosef level=Pair::shifted(f->pair.panel,f->cabin.home);
                const HandInput h[2]{desktop::holding(0,pad,f->cabin.levers,level),desktop::holding(1,pad,f->cabin.levers,level)};
                f->picture(h,f==&still?Rot{0,0,0,1}:tilt);
            }else{still.picture(l,r);thrown.picture(l,r,tilt);}
            ++pictures;
            for(int i=0;i<2;++i){held+=still.stick(i).latched;most=std::max(most,std::hypot(still.stick(i).axis.x,still.stick(i).axis.y));}
            pressed+=still.pad.wButtons!=0;
            hidden+=l.unseen>0 && still.stick(0).latched;
            if(what==5){played_+=still.stick(0).latched && still.stick(1).latched;far_=std::max(far_,std::hypot(still.stick(1).axis.x,still.stick(1).axis.y));}
            takes+=n==30 && still.stick(0).latched && still.stick(1).latched;
            if(!same(still,thrown)){
                std::printf("  %s, toggle %d twist %d push %d: hands that %s, a cabin that %s, picture %d, pitch %.0f roll %.0f: held %d%d for %d%d, keys %04x for %04x\n",
                            controllers[controller],toggle,twist,push,doings[what],ways[way],n,double(t.pitch),double(t.roll),thrown.stick(0).latched,thrown.stick(1).latched,
                            still.stick(0).latched,still.stick(1).latched,thrown.pad.wButtons,still.pad.wButtons);
                CHECK(!"the pad knows of the lean");
                break;
            }
            // The gloves are on their sticks: where they are in the cabin is the same in both.
            if(what!=3 && what!=4 && n>60) for(int i=0;i<2;++i) CHECK(length(minus(still.glove(i),thrown.glove(i)))<1e-5f);
        }
        CHECK(thrown.nothingElse() && !thrown.keys==!still.keys);
    }
    CHECK(held>pictures && pressed>pictures/20 && most>.95f && takes>200 && hidden>10000 && played_>10000 && far_>.8f);     // else this says nothing
    std::printf("the same pad: %ld pictures, sticks held in %ld, keys down in %ld, held by a hand out of sight in %ld, by a gamepad in %ld\n",pictures,held,pressed,hidden,played_);
}

// A stick is taken where it is seen, and where it is when nothing leans, whatever the lean. From there it does what it always does.
void taken(){
    std::mt19937 bits{5};
    const auto any=[&](float a){return a*(float(bits()>>8)/8388608.f-1);};
    int seenAt=0,usual=0,keysMeant=0,refused=0;
    float fastest=0,farthest=0,longest=0;
    for(int controller=0;controller<3;++controller){
        const float shut=controller?.95f:.45f;
        Flight f(controller),g(controller);         // g never leans
        for(float pitch=-45;pitch<=45;pitch+=7.5f) for(float roll=-45;roll<=45;roll+=15) for(int i=0;i<2;++i) for(int look=0;look<2;++look){
            const Rot tilt=lean(pitch,roll);
            Hand off;off.at={i?-.05f:.05f,.10f,-.22f};off.pitch=wrist;if(!controller) off.fingers=.1f;
            const auto put=[&](Flight& to,const Hand& h,Rot at,bool looks){
                HandInput in[2]{};
                in[1-i]=to.input(1-i,Hand{.gone=true});
                in[i]=looks?to.seen(i,h,at):to.input(i,h);
                to.picture(in,at);
            };
            for(int n=0;n<20;++n){put(f,off,tilt,look);put(g,off,{0,0,0,1},false);}
            Hand h=off;
            h.at={any(.03f),any(.03f),any(.03f)};
            for(int n=0;n<3;++n){put(f,h,tilt,look);put(g,h,{0,0,0,1},false);}
            const int before=f.keys;
            h.grip=shut;if(!controller) h.fingers=.9f;
            const Vec from=f.glove(i);
            put(f,h,tilt,look);put(g,h,{0,0,0,1},false);
            if(!g.stick(i).latched || !f.stick(i).latched){
                std::printf("  pitch %.1f roll %.1f hand %d %s %s, beside the stick %.3f %.3f %.3f: held %d, without a lean %d;",double(pitch),double(roll),i,look?"where it is seen":"at the usual place",
                            controllers[controller],double(h.at.x),double(h.at.y),double(h.at.z),f.stick(i).latched,g.stick(i).latched);
                for(const Flight* it:{&f,&g}) std::printf(" seat %d ring %d pitch lock %d decks %d,",it->cabin.seat.owner,it->cabin.eject.owner,it->cabin.gripPick.pitch,it->cabin.deckPick.hand);
                std::printf("\n");
            }
            // Also without a lean a finger that lies nearer to one of the keys before the stick than the hand to the stick means that key (DeskKeys::meant).
            if(!g.stick(i).latched || !f.stick(i).latched){
                keysMeant+=!g.stick(i).latched;refused+=g.stick(i).latched;
                CHECK(f.nothingElse());
                for(int n=0;n<12;++n){put(f,off,tilt,look);put(g,off,{0,0,0,1},false);}
                continue;
            }
            CHECK(f.stick(i).latched && f.nothingElse());
            CHECK(std::hypot(f.stick(i).axis.x,f.stick(i).axis.y)<1e-3f && !f.pad.wButtons && !f.pad.sThumbLX && !f.pad.sThumbLY && !f.pad.sThumbRX && !f.pad.sThumbRY);
            (look?seenAt:usual)+=f.stick(i).latched;
            // The glove goes to its stick, and no faster than a hand.
            Vec last=f.glove(i);
            const bool leans=pitch!=0 || roll!=0;       // else the glove is there at once, as it always was
            if(leans) fastest=std::max(fastest,length(minus(last,from)));
            farthest=std::max(farthest,length(minus(last,g.glove(i))));
            // The hand moves by its own way, and the cabin goes on leaning.
            const HandInput start=look?f.seen(i,h,tilt):f.input(i,h),level=g.input(i,h);
            for(int n=1;n<=40;++n){
                const Vec by{.0010f*n,0,.0012f*n};
                HandInput a[2]{},b[2]{};
                a[i]=start;b[i]=level;
                a[i].position=plus(start.position,rotate(f.pair.panel.orientation,{by.x,by.y,-by.z}));
                b[i].position=plus(level.position,rotate(g.pair.panel.orientation,{by.x,by.y,-by.z}));
                const Rot o=f.pair.panel.orientation,over=after(o,after(leansWith(by),inverse(o)));        // and leans that way
                a[i].rotation=after(over,start.rotation);b[i].rotation=after(over,level.rotation);
                if(roll==0 && n>=4 && n<=6) for(HandInput* h_:{&a[i],&b[i]}){h_->tracked=h_->oriented=false;h_->unseen=.011f*(n-3);}    // out of sight for a moment
                f.picture(a,lean(pitch*(1-n/40.f),roll*std::cos(n*.05f)));g.picture(b);
                CHECK(f.stick(i).latched && std::abs(f.stick(i).axis.x-g.stick(i).axis.x)<2e-3f && std::abs(f.stick(i).axis.y-g.stick(i).axis.y)<2e-3f);
                const Vec now=f.glove(i);
                if(leans) fastest=std::max(fastest,length(minus(now,last)));
                if(length(minus(now,g.glove(i)))>1e-3f) longest=std::max(longest,float(n)/90);
                last=now;
            }
            CHECK(std::hypot(g.stick(i).axis.x,g.stick(i).axis.y)>.5f);
            CHECK(f.keys==before);
            // It opens: back to where the hand is, and on the way nothing is worked.
            HandInput open[2]{};
            open[i]=start;open[i].pressure=0;if(!controller) open[i].fingers=.1f;
            const int keys=f.keys;
            for(int n=1;n<=30;++n){
                f.picture(open,tilt);
                const Vec now=f.glove(i);
                CHECK(!f.stick(i).latched && f.nothingElse());
                if(leans) fastest=std::max(fastest,length(minus(now,last)));
                last=now;
                if(f.cabin.way[i].part<1) CHECK(f.keys==keys && !f.pad.wButtons);
            }
            CHECK(f.cabin.way[i].part==1);
            for(int n=0;n<4;++n) put(g,off,{0,0,0,1},false);
        }
    }
    std::printf("not taken: %d also without a lean, %d only with it\n",keysMeant,refused);
    CHECK(seenAt+usual+keysMeant+refused==3*13*7*2*2 && keysMeant<12 && refused<12);
    CHECK(farthest>.3f && fastest<.06f && longest<.26f);
    std::printf("taken: %d where it is seen, %d at the usual place; the glove came from up to %.0f cm away, within %.2f s, at most %.1f cm in a picture\n",seenAt,usual,double(farthest*100),double(longest),double(fastest*100));
}

// The glove goes back to a hand that is anywhere over the panels, the stick far from it: right through the switches on the way, and works none of them.
void comesBack(){
    std::mt19937 bits{9};
    const auto any=[&](float a,float b){return a+(b-a)*float(bits()>>8)/16777216.f;};
    int ways=0,pictures=0;
    float longest=0;
    for(int k=0;k<1500;++k){
        static Flight f(1);
        const Rot tilt=lean(any(-45,45),any(-45,45));
        Hand off;off.at={0,.05f,-.05f};off.pitch=wrist;
        for(int n=0;n<4;++n) f.picture(off,off);
        Hand h=off;h.grip=.95f;h.at={};
        for(int n=0;n<12;++n) f.picture(h,h,n<6?Rot{0,0,0,1}:tilt);
        CHECK(f.stick(0).latched && f.stick(1).latched);
        // Where the leaning cabin has its switches now, or a little behind.
        HandInput in[2];
        for(int i=0;i<2;++i){
            Hand to;to.pitch=any(-10,40);to.yaw=any(-20,20);
            to.at={(i?1.f:-1.f)*any(-.12f,.10f),any(-.02f,.16f),any(.02f,.26f)};
            in[i]=f.seen(i,to,tilt);
        }
        const int keys=f.keys;
        for(int n=1;n<=30 && (n<3 || f.cabin.way[0].part<1 || f.cabin.way[1].part<1);++n){
            f.picture(in,tilt);
            ++pictures;
            longest=std::max(longest,float(n)/90);
            // One of them may be there before the other, and is a hand again.
            if(f.cabin.way[0].part<1 && f.cabin.way[1].part<1){CHECK(f.keys==keys && !f.pad.wButtons);++ways;}
        }
        f.cabin.voice.mute=false;f.cabin.scan.automatic=false;
        if(f.cabin.starting() || f.cabin.armPanel.mask() || f.cabin.damageState() || f.cabin.adjusting()) {std::printf("  %d: the cabin is not as it was\n",k);break;}
    }
    CHECK(ways>8000 && longest<.27f);
    // And a hand that pushes one of the nine caps while the glove is still on its way there: not yet. Once the glove is there, it does.
    int early=0,later=0;
    for(const PushSpot& s:OptionPad::spots()) for(const float pitch:{-40.f,-25.f,25.f,40.f}) for(const bool waits:{false,true}){
        Flight f(1);
        const Rot tilt=lean(pitch,10);
        Hand off;off.at={0,.05f,-.05f};off.pitch=wrist;
        for(int n=0;n<4;++n) f.picture(off,off);
        Hand h=off;h.grip=.95f;h.at={};
        for(int n=0;n<16;++n) f.picture(h,h,n<4?Rot{0,0,0,1}:tilt);
        CHECK(f.stick(1).latched);
        // Its finger straight, so that the tip is at `p` of the cabin.
        const auto at=[&](Vec p){
            HandInput in=f.seen(1,Hand{},tilt);
            in.rotation=after(f.pair.cabin().orientation,about({1,0,0},wrist));
            GlovePose g;
            const Stands is{f.pair};
            g.update(in,is.seen);g.index=FingerPoint::straight;
            const Vec d=minus(p,Ignition::fingertip(g,1));
            in.position=plus(in.position,rotate(is.seen.orientation,{d.x,d.y,-d.z}));
            return in;
        };
        const int keys=f.keys;
        for(int n=0;n<60;++n){
            const int k=waits?n-35:n;
            HandInput in[2]{f.input(0,h),at(plus(s.face,scale(s.push,k<0?-.05f:std::min(.020f,-.05f+.006f*k))))};
            f.picture(in,tilt);
            if(f.cabin.way[1].part<1) early+=f.keys!=keys;
        }
        later+=waits && f.keys!=keys;
    }
    CHECK(!early && later==36);
    std::printf("back at the hand: %d pictures on the way, nothing worked; %d of 36 caps go in once it is there\n",ways,later);
}
// A hand that holds its stick so lightly that an Index feels no force, or feels its fingers half open, keeps it: it has gone nowhere, however far the cabin has
// carried the stick and whatever switch it carries past (StickLeave).
void lightly(){
    int kept=0,cases=0;
    for(int look=0;look<2;++look) for(float pitch=-45;pitch<=45;pitch+=5) for(float roll=-45;roll<=45;roll+=5) for(const float fingers:{.60f,.38f}){
        static Flight f(0);
        Hand off;off.at={0,.02f,-.01f};off.pitch=wrist;off.fingers=.1f;
        for(int n=0;n<12;++n) f.picture(off,off);
        const Rot tilt=lean(pitch,roll);
        Hand h=off;h.grip=.45f;h.fingers=.95f;
        const auto both=[&](const Hand& a){
            const HandInput in[2]{look?f.seen(0,a,tilt):f.input(0,a),look?f.seen(1,a,tilt):f.input(1,a)};
            f.picture(in,tilt);
        };
        both(off);both(h);both(h);
        const bool had=f.stick(0).latched && f.stick(1).latched;
        h.grip=.03f;h.fingers=fingers;
        for(int n=0;n<45;++n) both(h);
        ++cases;kept+=had && f.stick(0).latched && f.stick(1).latched;
        if(had && !(f.stick(0).latched && f.stick(1).latched) && cases-kept<4) std::printf("  let go: pitch %.0f roll %.0f, fingers %.2f, %s\n",double(pitch),double(roll),double(fingers),look?"where it is seen":"at the usual place");
    }
    CHECK(kept==cases);
    std::printf("held lightly: kept in %d of %d leans\n",kept,cases);
}

// With the sticks on the gloves nothing in the cabin fires a shot or keeps one back that goes past a hand which keeps still.
void detached(){
    long shots=0,off=0;
    for(int controller=0;controller<3;++controller) for(int place=0;place<4;++place) for(int way=0;way<6;++way){
        Flight still(controller,false),thrown(controller,false);
        Throw t{way};
        const float shut=controller?.95f:.8f,rest=controller?0.f:.15f;
        for(int n=0;n<900;++n){
            Hand h[2];
            for(int i=0;i<2;++i){
                h[i].pitch=wrist;
                const float go=std::clamp((n-60)/40.f,0.f,1.f),side=i?1.f:-1.f;
                static constexpr Vec to[]{{.05f,.12f,-.15f},{-.10f,.22f,-.05f},{-.02f,.30f,.10f},{.12f,.18f,-.25f}};
                h[i].at=scale(Vec{side*to[place].x,to[place].y,to[place].z},go);
                h[i].grip=n<20?0.f:n<50?shut:n<150?rest:(n+20*i)%45<14?shut:rest;
                if(!controller) h[i].fingers=.6f;
                if(n>150){h[i].trigger=(n+7*i)%60<20?1.f:0.f;h[i].thumb={std::sin(n*.05f),std::cos(n*.03f)};h[i].lower=n%50<9;}
            }
            for(Flight* f:{&still,&thrown}) f->cabin.detach.want=n>5;
            still.picture(h[0],h[1]);thrown.picture(h[0],h[1],n<130?Rot{0,0,0,1}:t.next(n));
            off+=still.cabin.detach.out(0) && still.cabin.detach.out(1);
            shots+=(still.pad.wButtons&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER))!=0;
            if(!same(still,thrown)){
                std::printf("  sticks on the gloves, %s, place %d, a cabin that %s, picture %d: out %d%d for %d%d, keys %04x for %04x, triggers %d %d for %d %d\n",controllers[controller],place,ways[way],n,
                            thrown.cabin.detach.out(0),thrown.cabin.detach.out(1),still.cabin.detach.out(0),still.cabin.detach.out(1),thrown.pad.wButtons,still.pad.wButtons,
                            thrown.pad.bLeftTrigger,thrown.pad.bRightTrigger,still.pad.bLeftTrigger,still.pad.bRightTrigger);
                CHECK(!"a shot of the cabin's");
                break;
            }
        }
        // Back to the mount, where that is seen.
        const Rot tilt=lean(way*15.f-40,place*20.f-30);
        for(int k=0;k<2;++k){
            const HandInput in[2]{thrown.seen(0,Hand{.at={.01f,.03f,.02f},.pitch=wrist,.grip=rest},tilt),thrown.seen(1,Hand{.at={.01f,.03f,.02f},.pitch=wrist,.grip=rest},tilt)};
            thrown.cabin.detach.want=false;
            for(int n=0;n<20;++n) thrown.picture(in,tilt);
        }
        CHECK(!thrown.cabin.detach.any());
    }
    CHECK(off>50000 && shots>10000);
    std::printf("sticks on the gloves: %ld pictures, a shoulder weapon in %ld\n",off,shots);
}

// The seat, the decks and PITCH LOCK: a hand that has their lever and keeps still moves nothing, however the cabin leans.
void levers(){
    int had=0;
    for(int way=0;way<6;++way) for(float pitch:{-30.f,0.f,25.f}){
        const Rot tilt=lean(pitch,pitch/2);
        const auto closed=[&](Flight& f,int i,Vec p,Rot at,float grip){Hand h;h.at=minus(p,plus(grips[i],{f.cabin.decks.off[i],0,0}));h.grip=grip;h.fingers=grip>0?.9f:.1f;return f.seen(i,h,at);};
        {
            Flight f;
            const auto bar=minus(scale(plus(SeatHome::rear,SeatHome::front),.5f),{0,0,0});
            HandInput h[2]{};
            h[1]=closed(f,1,bar,tilt,0);for(int n=0;n<4;++n) f.picture(h,tilt);
            h[1].pressure=.5f;h[1].fingers=.9f;f.picture(h,tilt);
            CHECK(f.cabin.seat.owner==1 && !f.stick(1).latched);
            had+=f.cabin.seat.owner==1;
            const Vec place=f.cabin.seat.position;
            Throw t{way};
            for(int n=0;n<300;++n){f.picture(h,t.next(n));CHECK(f.cabin.seat.owner==1 && !std::memcmp(&place,&f.cabin.seat.position,sizeof place));}
            h[1].position.y-=.02f;f.picture(h,tilt);
            CHECK(std::abs(f.cabin.seat.position.y-place.y-.02f)<1e-4f);
        }
        {
            Flight f;
            HandInput h[2]{};
            const Vec ring=plus(EjectHandle::grip,Pilot::seated(f.cabin.seat.position,bodysize::scale()).seat);
            h[0]=closed(f,0,ring,tilt,0);for(int n=0;n<4;++n) f.picture(h,tilt);
            h[0].pressure=.5f;h[0].fingers=.9f;f.picture(h,tilt);
            CHECK(f.cabin.eject.owner==0);
            had+=f.cabin.eject.owner==0;
            Throw t{way};
            for(int n=0;n<200;++n){f.picture(h,t.next(n));CHECK(f.cabin.eject.owner==0 && f.cabin.eject.travel<1e-4f && f.cabin.eject.pulse<0);}
        }
        {
            Flight f;
            f.cabin.deckLever.on=true;
            Throw t{way};
            float off[2]{};
            for(int n=0;n<300;++n){
                Hand h;h.pitch=wrist;h.grip=n<20?0.f:.5f;h.fingers=n<20?.1f:.9f;
                static HandInput kept[2];
                if(n<30) for(int i=0;i<2;++i) kept[i]=f.input(i,h);
                f.cabin.deckLever.on=true;
                f.picture(kept,n<30?Rot{0,0,0,1}:t.next(n));
                if(n==30) for(int i=0;i<2;++i) off[i]=f.cabin.decks.off[i];
                if(n>30) CHECK(f.stick(0).latched && f.stick(1).latched && f.cabin.decks.off[0]==off[0] && f.cabin.decks.off[1]==off[1]);
            }
        }
    }
    CHECK(had==36);
    std::printf("the seat, its ring and the decks stay where they are\n");
}

// Real hands. Each by itself, and the cabin leans as long as it holds its stick.
int real(const char* path){
    for(int i=0;i<2;++i){
        std::ifstream in(path);
        const auto frames=handreplay::read(in,controllers[0]);
        CHECK(frames.size()>100);
        for(int way:{2,3,4}){
            Flight still(0,false),thrown(0,false);
            Throw t{way};
            long held=0,other=0;
            float most=0;
            int n=0;
            for(const auto& f:frames){
                HandInput h[2]{};
                h[i]=f.hands[i];
                for(Flight* to:{&still,&thrown}) to->pair.panel=Pair::shifted(f.anchor,scale(f.home,-1));
                still.picture(h);
                thrown.picture(h,thrown.stick(i).latched?t.next(++n):Rot{0,0,0,1});
                const auto &a=still.stick(i),&b=thrown.stick(i);
                held+=a.latched;most=std::max(most,std::hypot(a.axis.x,a.axis.y));
                other+=a.latched!=b.latched || !same(a.axis,b.axis) || std::memcmp(&still.pad,&thrown.pad,sizeof still.pad);
            }
            std::printf("hand %d, a cabin that %s: %zu pictures, held in %ld, farthest %.2f, other than in a still cabin in %ld\n",i,ways[way],frames.size(),held,double(most),other);
            CHECK(!other);
        }
    }
    return failures!=0;
}
}
int main(int argc,char** argv){
    if(argc>1 && std::strcmp(argv[1],"quick")) return real(argv[1]);
    if(argc<2) unmoved();
    taken();comesBack();lightly();detached();levers();
    if(failures){std::printf("FAILED stick_level: %d\n",failures);return 1;}
    std::printf("PASS stick_level\n");
    return 0;
}
