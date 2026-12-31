// A free hand in front of a panel points, and one on its way to a stick does not (BACKLOG 142). CPU only.
#include "finger_point.hpp"
#include "hand_stop.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include <cstdio>
#include <random>
#include <vector>
using namespace ac6;
namespace {
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"finger_point:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float dt=1.f/90;
const XrPosef anchor{{0,0,0,1},{0,0,0}};
Rot nod(float degrees){const float a=degrees*.0087266463f;return {std::sin(a),0,0,std::cos(a)};}
// A hand on its controller, its grip pose at p of the cabin, turned up by `degrees`.
HandInput hand(int side,Vec p,float degrees,float trigger=0,float squeeze=0,float fingers=-1){
    HandInput h{};
    h.tracked=h.oriented=h.force=true;h.rotation=nod(degrees);h.hold=handhold::of("/interaction_profiles/valve/index_controller",side);
    const Vec d=minus(p,eyePoint);
    h.position={d.x,d.y,2-d.z};
    h.trigger=trigger;h.pressure=squeeze;h.fingers=fingers;
    return h;
}
Vec tip(const HandInput& h,int side,float index=.35f){GlovePose g;g.update(h,anchor);g.index=index;return Ignition::fingertip(g,side);}
std::vector<Vec> faces(){
    std::vector<Vec> v(std::begin(Ignition::buttons),std::end(Ignition::buttons));
    for(const Vec p:AuxSwitches::buttons) v.push_back(p);
    v.push_back(ScanPanel::lower);
    for(int k=0;k<PanelButtons::Count;++k) v.push_back(PanelButtons::face(k));
    for(int k=0;k<OptionPad::Count;++k) v.push_back(OptionPad::face(k));
    return v;
}
// Whatever the trigger, the squeeze and the fingers say: 2 cm in front of a switch the finger is straight and can push.
bool points(){
    int seen=0;
    for(int side:{0,1}) for(const Vec face:faces()) for(float up:{20.f,45.f}) for(float trigger:{0.f,.3f,1.f}) for(float squeeze:{0.f,.5f}) for(float felt:{0.f,1.f}){
        HandInput h=hand(side,{},up,trigger,squeeze,felt);
        const Vec p=minus(plus(face,{0,.01f,-.02f}),tip(h,side));
        const auto from=[&](Vec v){v=minus(p,v);return std::sqrt(dot(v,v));};
        if(from(grips[side])<.13f || from(SeatHome::nearest(p))<.13f) continue;
        FingerPoint point;
        GlovePose g;
        for(int n=0;n<60;++n){
            h=hand(side,p,up,trigger,squeeze,felt);
            g.update(h,anchor);point.update(side,g,h,anchor,true,false,dt);
        }
        REQUIRE(point.on[side] && g.index<.20f && g.grip>.80f && g.grip<.90f && Ignition::point(g,side));
        // It is the end of that finger that comes first to where it points: no other one is within a centimetre of its plane.
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(side,g,at,r);
        const Vec way=Pilot::unit(minus(at[0],at[2]),{0,0,1});
        for(int k=0;k<HandStop::count;++k) if((HandStop::balls[k].digit&7)!=1) REQUIRE(dot(minus(at[0],at[k]),way)+r[0]-r[k]>.010f);
        // And what is held is left alone.
        GlovePose held;held.update(h,anchor);const float index=held.index,grip=held.grip;
        point.update(side,held,h,anchor,false,false,dt);
        REQUIRE(held.index==index && held.grip==grip && !point.on[side]);
        ++seen;
    }
    REQUIRE(seen>200);
    std::printf("pointing: %d hands in front of a switch\n",seen);
    return true;
}
// A hand as Cockpit::track has it: over a side deck it is taken off by the way of the deck, with the finger as it is seen.
struct Seen {
    FingerPoint point;
    DeckSlide decks{};
    GlovePose g;
    float slid{};
    // It has something else, and lets go of that later.
    void holds(int side,const HandInput& h,float step){
        g.update(h,anchor);
        slid=decks.at(Ignition::fingertip(g,side));
        g.basis.position.x-=slid;
        g.close(true,step);
        point.update(side,g,h,anchor,false,false,step,decks);
    }
    void frame(int side,const HandInput& h,float step,bool with=true){
        g.update(h,anchor);
        slid=decks.at(Ignition::fingertip(g,side));
        g.basis.position.x-=slid;
        g.close(false,step);
        if(!with) return;
        point.update(side,g,h,anchor,true,false,step,decks);
        if(point.amount[side]>0){
            g.basis.position.x+=slid;
            slid=decks.at(Ignition::fingertip(g,side));
            g.basis.position.x-=slid;
        }
    }
};
// Where a thing of the stock cabin is seen with the decks moved: the place that DeckSlide::at() takes back to it. What stands on a deck goes all
// the way with that, as it is drawn, and what stands beside it stays.
bool seenAt(const DeckSlide& decks,Vec p,Vec& at){
    float s=0;
    for(int k=0;k<200;++k) s=decks.at(plus(p,{s,0,0}));         // each round leaves up to .83 of what is missing
    at=plus(p,{s,0,0});
    return std::abs(s)<.0002f || std::abs(s-decks.off[p.x<0?0:1])<.0002f;
}
// The side decks moved (BACKLOG 141): the finger comes to the rockers where they stand now, and to what stays where it was as well.
bool decks(){
    int seen=0;
    float worst=0;
    for(const std::array<float,2> to:{std::array{DeckSlide::in,-DeckSlide::in},std::array{-DeckSlide::out,DeckSlide::out}})
        for(int side:{0,1}) for(const Vec face:faces()) for(float up:{0.f,-40.f,30.f}) for(float trigger:{0.f,1.f}){
            Seen moved,stock;
            moved.decks.place(to);
            // Where it is seen: what stands on a deck goes with it, and between the deck and the panel in front of it by a part.
            Vec at;
            REQUIRE(seenAt(moved.decks,face,at));
            const auto from=[&](Vec v,Vec w){v=minus(w,v);return std::sqrt(dot(v,v));};
            const HandInput bent=hand(side,{},up,1,1);
            const Vec off=plus(tip(bent,side,FingerPoint::straight),{0,-.01f,.01f});
            const Vec p=minus(at,off),q=minus(face,off);
            if(from(plus(grips[side],{moved.decks.off[side],0,0}),p)<.13f || from(grips[side],q)<.13f || from(SeatHome::nearest(p),p)<.13f) continue;
            if(FingerPoint::atThumb([&]{GlovePose g;g.update(hand(side,q,up,1,1),anchor);return g;}(),side)<.05f) continue;
            for(int n=0;n<60;++n){
                moved.frame(side,hand(side,p,up,trigger,0,1),dt);
                stock.frame(side,hand(side,q,up,trigger,0,1),dt);
            }
            REQUIRE(stock.point.on[side] && moved.point.on[side] && moved.g.index<.20f);
            // In the metres of the stock cabin the finger is at its switch in both.
            const float away=from(Ignition::fingertip(moved.g,side),Ignition::fingertip(stock.g,side));
            worst=std::max(worst,away);
            REQUIRE(away<.006f);
            ++seen;
        }
    REQUIRE(seen>200);
    std::printf("the side decks moved: %d hands, the finger at most %.1f mm from where it is with them in their place\n",seen,double(1000*worst));
    return true;
}
Rot turned(float yaw,float pitch,float roll){
    const auto about=[](Vec v,float degrees){const float a=degrees*.0087266463f,s=std::sin(a);return Rot{v.x*s,v.y*s,v.z*s,std::cos(a)};};
    const auto by=[](Rot a,Rot b){return Rot{a.w*b.x+a.x*b.w+a.y*b.z-a.z*b.y,a.w*b.y-a.x*b.z+a.y*b.w+a.z*b.x,a.w*b.z+a.x*b.y-a.y*b.x+a.z*b.w,a.w*b.w-a.x*b.x-a.y*b.y-a.z*b.z};};
    return by(by(about({0,1,0},yaw),about({1,0,0},pitch)),about({0,0,1},roll));
}
// The hand stands still and only its finger goes out: it has just let go of a lever, or nothing says any more that it comes with its thumb. A
// switch that the straight finger would be in, or behind, is not pushed by that.
bool still(const std::array<float,2>& to={}){
    Seen moved;
    moved.decks.place(to);
    std::vector<std::span<const PushSpot>> panels{Ignition::spots,AuxSwitches::spots,PanelButtons::spot(0),PanelButtons::spot(1),AllyButton::spots,OptionPad::spots()};
    std::mt19937 dice(150);
    const auto of=[&](float a,float b){return a+(b-a)*float(dice()%10001)/10000.f;};
    int hands=0,pushed=0,began=0,pointed=0,later=0,again=0;
    for(int n=0;n<4000000 && hands<20000;++n){
        const auto& panel=panels[dice()%panels.size()];
        const auto& s=panel[dice()%panel.size()];
        const int side=dice()%2;
        HandInput h=hand(side,{},0,1,of(0,1),1);
        h.rotation=turned(of(-60,60),of(-70,70),of(-70,70));
        GlovePose g;g.update(h,anchor);g.index=FingerPoint::straight;
        const Vec off=minus(Ignition::fingertip(g,side),h.inSeat(anchor));
        Vec face;
        REQUIRE(seenAt(moved.decks,s.face,face));
        const Vec aim=plus(plus(face,scale(s.push,of(-.005f,.045f))),plus(scale(s.up(),of(-s.low,s.high)),{of(-s.left,s.right),0,0}));
        const Vec p=minus(aim,off);
        const auto from=[&](Vec v){v=minus(p,v);return std::sqrt(dot(v,v));};
        if(from(plus(grips[side],{moved.decks.off[side],0,0}))<.13f || from(SeatHome::nearest(p))<.13f) continue;
        const Vec d=minus(p,eyePoint);h.position={d.x,d.y,2-d.z};
        // The hand itself is on this side of the panel.
        g.update(h,anchor);
        if(dot(minus(g.basis.position,s.face),s.push)>-.02f) continue;
        ++hands;
        Seen seen=moved;
        PushFinger finger;
        bool fired=false,on=false,point=false;
        for(int k=0;k<60;++k){
            if(k<10) seen.holds(side,h,dt);
            else seen.frame(side,h,dt);
            finger.step(Ignition::point(seen.g,side,finger.on),panel);
            fired|=finger.fired;on|=finger.on;point|=seen.point.on[side];
        }
        pushed+=fired;began+=on;pointed+=point;
        // And then a push that is meant: 6 cm back along the way in, and in again.
        const Vec there=p;
        bool worked=false;
        for(int k=0;k<72;++k){
            const float way=k<36?.06f*k/36:.06f*(72-k)/36;
            const Vec q=minus(minus(there,scale(s.push,way)),eyePoint);h.position={q.x,q.y,2-q.z};
            seen.frame(side,h,dt);
            finger.step(Ignition::point(seen.g,side,finger.on),panel);
            later+=k<36 && finger.fired;
            worked|=k>=36 && finger.fired;
        }
        again+=worked;
    }
    std::printf("only the finger goes out, the decks at %.0f and %.0f mm: %d hands, %d point, %d touch, %d push; on the way back %d push; back and in again %d work\n",double(1000*to[0]),double(1000*to[1]),hands,pointed,began,pushed,later,again);
    REQUIRE(hands>=5000);
    REQUIRE(!pushed && !later);
    return true;
}
// The same with everything beside a panel that is no button: the rockers and the wheel of ARM TRACE, COM, VOL, the lever of the whole volume.
// Their own judges say whether they went over. Every second hand is one that has just let go of PITCH LOCK, 9 cm left of ARM TRACE.
bool sweeps(const std::array<float,2>& to){
    Seen moved;
    moved.decks.place(to);
    std::mt19937 dice(151+unsigned(1000*std::abs(to[0])));
    const auto of=[&](float a,float b){return a+(b-a)*float(dice()%10001)/10000.f;};
    int hands[2]{},pointed[2]{},gone[2][4]{};
    for(int n=0;n<4000000 && std::min(hands[0],hands[1])<10000;++n){
        const int lever=n&1,side=lever?1:int(dice()%2);
        HandInput h=hand(side,{},0,1,of(0,1),1);
        h.rotation=lever?turned(of(-45,45),of(-40,70),of(-95,95)):turned(of(-60,60),of(-70,70),of(-70,70));
        VoicePanel voice;
        voice.set(dice()%2);
        MasterLever master;
        master.put(int(dice()%3)-1);
        armtrace::Panel trace;
        const Vec places[]={voice.tip(),master.tip(),VoicePanel::knob,armtrace::Panel::pivot(0),armtrace::Panel::pivot(1),armtrace::TraceDial::top()};
        const Vec place=lever?PitchLever{}.tip():places[dice()%6];
        const Vec near_{of(-.02f,.02f),of(-.025f,.025f),of(-.02f,.02f)};
        GlovePose g;g.update(h,anchor);
        g.index=FingerPoint::straight;
        // The middle of the closed hand at the lever, or the end of the straight finger at the other things.
        const Vec off=lever?minus(g.basis.position,h.inSeat(anchor)):minus(Ignition::fingertip(g,side),h.inSeat(anchor));
        Vec at;
        REQUIRE(seenAt(moved.decks,place,at));
        const Vec p=minus(plus(at,near_),off);
        const auto from=[&](Vec v){v=minus(p,v);return std::sqrt(dot(v,v));};
        if(from(plus(grips[side],{moved.decks.off[side],0,0}))<.13f || from(SeatHome::nearest(p))<.13f) continue;
        const Vec d=minus(p,eyePoint);h.position={d.x,d.y,2-d.z};
        g.update(h,anchor);
        if(dot(minus(g.basis.position,place),VoicePanel::out)<(lever?-.02f:.02f)) continue;
        ++hands[lever];
        const bool com=voice.enabled;
        const int stood=master.place;
        const float loud=voice.volume;
        Seen seen=moved;
        bool point=false;
        const auto frame=[&](bool free){
            if(free) seen.frame(side,h,dt);
            else seen.holds(side,h,dt);
            GlovePose pose[2]{};
            pose[side]=seen.g;
            trace.update(pose,dt,true);
            voice.update(pose,dt,true);
            master.update(pose,dt,true);
        };
        const auto count=[&](int (&all)[4]){
            const bool did[4]{trace.mask()!=0,voice.enabled!=com,master.place!=stood,std::abs(voice.volume-loud)>.02f};
            for(int k=0;k<4;++k){
                all[k]+=did[k];
                if(did[k] && all[k]<4)
                    std::printf("  %s, %s hand %.3f %.3f %.3f turned %.4f %.4f %.4f %.4f\n",std::array{"ARM TRACE","COM","MASTER","VOL"}[size_t(k)],side?"right":"left",p.x,p.y,p.z,h.rotation.x,h.rotation.y,h.rotation.z,h.rotation.w);
            }
        };
        for(int k=0;k<60;++k){frame(k>=10);point|=seen.point.on[side];}
        pointed[lever]+=point;
        count(gone[lever]);
    }
    for(int k:{0,1}) std::printf("%s: %d hands, %d point; by the finger alone ARM TRACE %d, COM %d, MASTER %d, VOL %d\n",k?"let go of PITCH LOCK":"beside the levers",hands[k],pointed[k],gone[k][0],gone[k][1],gone[k][2],gone[k][3]);
    REQUIRE(hands[0]>=5000 && hands[1]>=5000 && pointed[0]>1000);
    for(const auto& k:gone) for(int v:k) REQUIRE(!v);
    return true;
}
// A closed hand that comes with its thumb, to a rocker of the purge, COM, VOL or the lever of the whole volume, stays closed; one that
// comes with its index finger to the same place, closed on the trigger, points.
bool thumbs(){
    struct Place {Vec at,push;};
    std::vector<Place> places;
    for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) places.push_back({AuxSwitches::buttons[k],AuxSwitches::push[k]});
    for(const Vec v:{plus(VoicePanel::socket,scale(VoicePanel::out,.034f)),VoicePanel::knob,plus(MasterLever::socket,scale(VoicePanel::out,.028f))}) places.push_back({v,scale(VoicePanel::out,-1)});
    std::mt19937 dice(142);
    const auto of=[&](float a,float b){return a+(b-a)*float(dice()%10001)/10000.f;};
    int bad=0;
    for(int digit:{0,1}){
        int hands=0,wrong=0,late=0,flips=0;
        std::vector<int> tried(places.size()),wrongs(places.size());
        for(int n=0;n<400000 && hands<3000;++n){
            const int side=n%5?0:1;
            const auto& to=places[size_t(n/5)%places.size()];
            HandInput h=hand(side,{},0,1,digit?1.f:of(0,1),1);
            h.rotation=turned(of(-60,60),of(-70,70),digit?of(-180,180):of(-60,60));
            GlovePose g;g.update(h,anchor);
            Vec at[HandStop::count];float r[HandStop::count];
            if(!digit) g.index=FingerPoint::straight;
            HandStop::place(side,g,at,r);
            const Vec none{0,0,1},way=digit?Pilot::unit(minus(at[20],at[22]),none):Pilot::unit(minus(at[0],at[2]),none);
            if(dot(way,to.push)<.5f || dot(Pilot::unit(minus(at[digit?20:0],at[30]),none),to.push)<.3f) continue;
            const Vec end=digit?AuxSwitches::thumbtip(g,side):Ignition::fingertip(g,side);
            const Vec grip=h.inSeat(anchor),off=minus(end,grip),aim=plus(to.at,{of(-.008f,.008f),0,of(-.008f,.008f)});
            const auto from=[&](Vec v,Vec w){v=minus(w,v);return std::sqrt(dot(v,v));};
            const Vec last=minus(aim,off);
            if(from(grips[side],last)<.13f || from(SeatHome::nearest(last),last)<.13f) continue;
            ++hands;
            const float speed=of(.1f,.8f);
            Seen seen;
            bool was=false,late_=false,wrong_=false;
            for(float s=-.18f;s<(digit?.004f:.040f);s+=speed*dt){     // a push goes on behind the panel
                const Vec d=minus(plus(last,scale(way,s)),eyePoint);
                h.position={d.x,d.y,2-d.z};
                seen.frame(side,h,dt);
                flips+=seen.point.on[side]!=was;was=seen.point.on[side];
                if(digit) wrong_|=s>-.015f && seen.point.amount[side]>.3f;       // straight as the thumb arrives
                else if(s>-.004f) wrong_|=!was,late_|=was && seen.g.index>.45f;    // not to be read as a finger that points
            }
            ++tried[size_t(n/5)%places.size()];wrongs[size_t(n/5)%places.size()]+=wrong_;
            wrong+=wrong_;late+=late_ && !wrong_;
        }
        std::printf("%s: %d hands, %d wrong, %d late, %.2f changes for each\n",digit?"with the thumb":"with the finger",hands,wrong,late,double(flips)/std::max(1,hands));
        // A closed hand that comes with its finger must never close on the way through a button: that is what counts. One that comes with
        // its thumb looks the same for most of the way. At a rocker of the purge it is to stay closed; at the small levers it may point
        // as well, and the finger does there what the thumb would have done.
        const int rockers=AuxSwitches::Count-AuxSwitches::LeftArm;
        int at[2]{},off[2]{};
        for(int k=0;k<int(places.size());++k){at[k>=rockers]+=tried[size_t(k)];off[k>=rockers]+=wrongs[size_t(k)];}
        if(digit) std::printf("  of these at a rocker %d of %d, at a small lever %d of %d\n",off[0],at[0],off[1],at[1]);
        bad+=hands<3000 || (digit?off[0]*8>at[0]:wrong*100>hands) || late*50>hands;
    }
    REQUIRE(!bad);
    return true;
}
// The thumb of a closed hand along the end of COM and of the lever beside it, up and down as it puts them over: wherever the hand has come
// from, the index finger stays closed there. And a hand that comes to a lever that it would take does not snap out of its shape.
bool levers(){
    std::mt19937 dice(143);
    const auto of=[&](float a,float b){return a+(b-a)*float(dice()%10001)/10000.f;};
    int hands=0,wrong=0;
    for(int n=0;n<400000 && hands<2000;++n){
        const Vec socket=n%2?VoicePanel::socket:MasterLever::socket;
        const float far_=n%2?.03435f:MasterLever::length,over=n%4<2?1.f:-1.f;
        HandInput h=hand(0,{},0,1,1,1);
        h.rotation=turned(of(-50,60),of(-70,60),of(-180,180));
        GlovePose g;g.update(h,anchor);
        Vec at[HandStop::count];float r[HandStop::count];
        HandStop::place(0,g,at,r);
        const Vec thumb=Pilot::unit(minus(at[20],at[22]),{0,0,1}),palm=Pilot::unit(minus(at[20],at[30]),{0,0,1});
        // The thumb points at the panel or along the way that it goes, and the hand is on this side of the panel.
        if(dot(palm,VoicePanel::out)>-.3f || (dot(thumb,VoicePanel::out)>-.4f && over*dot(thumb,VoicePanel::up)<.4f)) continue;
        const Vec grip=h.inSeat(anchor),off=minus(AuxSwitches::thumbtip(g,0),grip);
        const Vec end=plus(socket,plus(scale(VoicePanel::out,far_+of(-.006f,.006f)),{of(-.004f,.004f),0,0}));
        const Vec from=plus(end,plus(scale(VoicePanel::up,-over*.035f),plus(scale(VoicePanel::out,of(.06f,.16f)),{of(-.08f,.12f),of(-.06f,.06f),0})));
        const auto apart=[&](Vec v,Vec w){v=minus(w,v);return std::sqrt(dot(v,v));};
        if(apart(grips[0],minus(end,off))<.13f) continue;
        ++hands;
        Seen seen;
        const float speed=of(.15f,.8f);
        bool wrong_=false;
        const auto go=[&](Vec a,Vec b,bool looks){
            const float all=apart(a,b);
            for(float s=0;s<all;s+=speed*dt){
                const Vec d=minus(minus(plus(a,scale(minus(b,a),s/all)),off),eyePoint);
                h.position={d.x,d.y,2-d.z};
                seen.frame(0,h,dt);
                if(looks) wrong_|=Ignition::point(seen.g,0).has_value();
            }
        };
        const Vec low=plus(end,scale(VoicePanel::up,-over*.025f)),high=plus(end,scale(VoicePanel::up,over*.030f));
        go(from,low,false);
        go(low,high,true);
        wrong+=wrong_;
    }
    std::printf("the thumb along the ends of two levers: %d hands, %d with the index finger out\n",hands,wrong);
    REQUIRE(hands>=1000);
    for(int side:{0,1}){
        const Vec face=side?AuxSwitches::buttons[AuxSwitches::RightArm]:ScanPanel::lower;
        const HandInput h=hand(side,minus(plus(face,{0,.02f,-.03f}),tip(hand(side,{},30),side)),30,1,0,0);
        FingerPoint point;
        float last=-1;
        for(int n=0;n<80;++n){
            GlovePose g;g.update(h,anchor);
            point.update(side,g,h,anchor,true,n>=40,dt);
            if(n==39) REQUIRE(point.on[side] && g.index<.20f);
            if(n>=40) REQUIRE(!point.on[side] && std::abs(g.index-last)<.25f);
            last=g.index;
        }
        REQUIRE(last>.99f);
    }
    return true;
}
// In within 10 cm, out at 13, without a flicker for a hand that shakes between, and without a jump.
bool edge(){
    for(int side:{0,1}){
        const Vec face=side?AuxSwitches::buttons[AuxSwitches::RightArm]:ScanPanel::lower;
        FingerPoint point;
        int flips=0;bool was=false;float last=-1,leap=0;
        const Vec off=tip(hand(side,{},30),side);
        const auto at=[&](float d){
            const HandInput h=hand(side,minus(plus(face,{0,.6f*d,-.8f*d}),off),30,1,0,0);
            GlovePose g;g.update(h,anchor);point.update(side,g,h,anchor,true,false,dt);
            flips+=point.on[side]!=was;was=point.on[side];
            if(last>=0) leap=std::max(leap,std::abs(g.index-last));
            last=g.index;
        };
        for(int n=0;n<120;++n) at(.25f-.19f*n/120);
        REQUIRE(was && flips==1);
        for(int n=0;n<300;++n) at(.11f+.008f*std::sin(n*.7f));
        REQUIRE(was && flips==1);
        for(int n=0;n<120;++n) at(.10f+.20f*n/120);
        REQUIRE(!was && flips==2 && leap<.22f && last>.99f);
    }
    return true;
}
// A hand that has its stick on the glove (BACKLOG 170), as Cockpit::track has it. On a controller that feels the finger on its trigger: off it, and in front of a
// switch, the finger goes out all the way; on it, it is bent within a tenth of a second, wherever the hand is, and stays so. It takes a moment to go out, so one that
// is felt on and off does not beat. Contact counts from the first frame, even for a bare hand.
bool feels(){
    for(int side:{0,1}) for(const float step:{1.f/72,1.f/90,1.f/144}){
        const Vec face=side?AuxSwitches::buttons[AuxSwitches::RightArm]:ScanPanel::lower;
        FingerPoint point,bare,before;
        point.loose[side]=true;
        GlovePose g;
        constexpr float bent=.691f;
        bool valid=true;
        float lain=0,last=-1;       // seconds that the finger of the bare hand has been on its trigger, and how far that was bent
        const auto go=[&](float seconds,float touch,float away=0){
            HandInput h=hand(side,{},30,0,0,0);
            h=hand(side,minus(plus(face,{0,.02f+away,-.03f-away}),tip(h,side,FingerPoint::straight)),30,0,0,0);
            for(float t=0;t<seconds;t+=step){
                h.touch=touch;
                g.update(h,anchor);
                g.grip=2;g.index=bent;
                point.update(side,g,h,anchor,true,false,step,{},false);
                // The trigger pulled, so that it is this that puts the finger out.
                HandInput k=h;k.trigger=1;
                GlovePose a,b;
                a.update(k,anchor);bare.update(side,a,k,anchor,true,false,step);
                k.touch=-1;
                b.update(k,anchor);before.update(side,b,k,anchor,true,false,step);
                // It closes round the trigger, in front of a switch no quicker than in `bends` for the way from straight to resting (BACKLOG 237).
                lain=touch>0?lain+step:0;
                if(touch>0) valid&=!bare.on[side] && bare.amount[side]==0 && (a.index>.99f || lain<.3f && a.index>=last-1e-5f);
                if(touch>0 && last>=0 && away==0) valid&=a.index-last<=1.01f*step/FingerPoint::bends*(FingerPoint::relaxed-FingerPoint::straight);
                last=a.index;
                if(touch<0 && t>.3f) valid&=std::abs(a.index-b.index)<.005f && bare.on[side]==before.on[side];
            }
        };
        go(.5f,1,.25f);
        go(.5f,1);REQUIRE(!point.on[side] && g.index==bent);
        go(.5f,-1);REQUIRE(point.on[side] && g.index<.16f);
        go(.5f,0);REQUIRE(point.on[side] && point.amount[side]>.999f && g.index<.151f);
        for(int n=0;n<3;++n){
            go(step,1);REQUIRE(!point.on[side] && point.amount[side]==0 && g.index==bent);
            go(.03f,0);REQUIRE(!point.on[side] && point.amount[side]==0 && g.index==bent);
        }
        go(.15f,1);REQUIRE(!point.on[side] && g.index==bent);
        go(.35f,0);REQUIRE(point.on[side]);
        go(.2f,0,.03f);REQUIRE(point.on[side] && point.amount[side]>.99f);          // further from it there is nothing to push: at once
        go(step,1,.03f);REQUIRE(!point.on[side]);
        go(.10f,1,.03f);REQUIRE(g.index>bent-.03f);
        go(.5f,1);REQUIRE(!point.on[side] && point.amount[side]==0 && std::abs(g.index-bent)<.001f && !Ignition::point(g,side));
        go(FingerPoint::lifts-1.5f*step,0);REQUIRE(!point.on[side]);
        go(step,1);go(FingerPoint::lifts-1.5f*step,0);REQUIRE(!point.on[side] && point.amount[side]==0);
        go(.35f,0);REQUIRE(point.on[side] && point.amount[side]>.99f && Ignition::point(g,side));
        go(.5f,0,.25f);REQUIRE(!point.on[side] && point.amount[side]==0);           // nothing near it: closed as it is on its controller
        go(.5f,-1);REQUIRE(point.on[side] && g.index<.16f);
        REQUIRE(valid && before.on[side]);
        // Free hand, front of a key, no pull: touching alone must bend
        // without generating trigger input or forcing a pointing fist.
        HandInput h=hand(side,{},30,0,0,0);
        h=hand(side,minus(plus(face,{0,.02f,-.03f}),tip(h,side,FingerPoint::straight)),30,0,0,0);
        FingerPoint free;
        bool first=true;
        for(float touch:{1.f,0.f,1.f,0.f}){
            h.touch=touch;
            for(int n=0;n<72;++n){
                const float had=n?g.index:touch?FingerPoint::straight:FingerPoint::relaxed;
                g.update(h,anchor);
                free.update(side,g,h,anchor,true,false,step);
                REQUIRE(g.actuator[2]==0);
                if(touch) REQUIRE(!free.on[side] && Ignition::point(g,side) && g.grip<.16f && g.index<=FingerPoint::relaxed);
                // In front of the key it bends and goes out in `bends` (BACKLOG 237).
                if(!first) REQUIRE(std::abs(g.index-had)<=1.01f*step/FingerPoint::bends*(FingerPoint::relaxed-FingerPoint::straight));
                if(touch && (first || n*step>FingerPoint::bends)) REQUIRE(std::abs(g.index-FingerPoint::relaxed)<1e-6f);
            }
            if(!touch) REQUIRE(free.on[side] && g.index<.16f && Ignition::point(g,side));
            first=false;
        }
        // A light pull is none in front of a key, and the finger works that with its tip as it is seen; a firm one closes the hand, and that is no leap (BACKLOG 237).
        h.touch=1;
        const auto pulls=[&](float pull,float expect,bool points,float most){
            h.trigger=pull;
            for(float t=0;t<.3f;t+=step){
                const float had=g.index;
                g.update(h,anchor);
                free.update(side,g,h,anchor,true,false,step);
                REQUIRE(std::abs(g.index-had)<=most && g.actuator[2]==pull && !free.on[side]);
            }
            REQUIRE(bool(Ignition::point(g,side))==points && std::abs(g.index-expect)<.0001f);
            return true;
        };
        const float slowly=1.01f*step/FingerPoint::bends*(FingerPoint::relaxed-FingerPoint::straight);
        for(float pull:{0.f,.05f,.43f,.50f}) REQUIRE(pulls(pull,.405f,true,slowly));
        for(float pull:{.81f,1.f}) REQUIRE(pulls(pull,1.f,false,slowly));
        REQUIRE(pulls(0,.405f,true,1.01f*step/FingerPoint::quick*(FingerPoint::relaxed-FingerPoint::straight)));
        // Far from everything the finger goes with the trigger, as ever.
        h=hand(side,plus(face,{0,.02f,-.40f}),30,0,0,0);
        h.touch=1;
        for(float pull:{0.f,.05f,.43f,.81f,1.f}){
            h.trigger=pull;g.update(h,anchor);
            free.update(side,g,h,anchor,true,false,step);
            const float expect=pull<=.05f?.405f:pull>=.81f?1.f:.7025f;
            REQUIRE(bool(Ignition::point(g,side))==(pull<=.05f));
            REQUIRE(std::abs(g.index-expect)<.0001f && g.actuator[2]==pull && !free.on[side]);
        }
    }
    return true;
}
// The same hand 1 to 9 cm in front of every switch, level or pointing down, whatever lever is beside it: the finger is out. In the headset (12-25) it was bent in six
// pictures of ten there: the hand was as near to the lever of PITCH LOCK, or lay across it, and "would take" that. It does when it closes, and then the finger is no switch's.
bool beside(){
    int seen=0,was_=0,took=0;
    for(int side:{0,1}) for(const Vec face:faces()) for(float up:{-10.f,10.f,30.f,45.f}) for(float high:{.010f,.03f,.06f}) for(const bool lever:{false,true}){
        const Vec p=minus(plus(face,{0,high,-high}),tip(hand(side,{},up),side));
        const HandInput h=hand(side,p,up,0,0,0);
        FingerPoint point,before,closed;
        point.loose[side]=true;
        GlovePose g,b,c;
        const auto one=[&](FingerPoint& to,GlovePose& pose,const HandInput& in,bool takes){pose.update(in,anchor);pose.grip=2;pose.index=.691f;to.update(side,pose,in,anchor,true,takes,dt,{},false);};
        // From 12 cm further back, as a hand comes. There is no lever yet.
        for(int n=0;n<=70;++n){
            const float back=.12f*std::max(0.f,1-n/40.f);
            const HandInput in=hand(side,plus(p,{0,.7f*back,-.7f*back}),up,0,0,0);
            const bool there=lever && back<.05f;
            one(point,g,in,there);one(before,b,in,there);one(closed,c,in,there);
        }
        REQUIRE(point.on[side] && g.index<.16f && Ignition::point(g,side));
        was_+=!lever && !before.on[side];took+=lever && !closed.on[side];
        ++seen;
    }
    REQUIRE(seen>800 && took==seen/2);
    std::printf("with the stick on the glove: %d hands in front of a switch, all straight; with no lever there %d of them would have been bent before, beside one all\n",seen,was_);
    return true;
}
// To the stick, from in front of the chest and from the panels: the hand opens and closes as it is felt.
bool stick(){
    int ways=0;
    for(int side:{0,1}) for(int from=0;from<9;++from) for(float up:{40.f,70.f}){
        const Vec start=plus(grips[side],{(side?-1.f:1.f)*(.05f+.10f*(from%3)),.05f+.10f*(from/3),-.20f});
        FingerPoint point;
        for(int n=0;n<=60;++n){
            const float t=n/60.f;
            const HandInput h=hand(side,plus(start,scale(minus(grips[side],start),t)),up,.2f,0,.4f);
            GlovePose g,plain;g.update(h,anchor);plain=g;
            point.update(side,g,h,anchor,true,false,dt);
            if(n>=45) REQUIRE(std::abs(g.grip-plain.grip)<.12f && std::abs(g.index-plain.index)<.05f);     // the last quarter of the way
        }
        REQUIRE(!point.on[side]);
        ++ways;
    }
    std::printf("to the stick: %d ways\n",ways);
    return true;
}
}
int main(){
    for(const std::array<float,2> to:{std::array{0.f,0.f},std::array{DeckSlide::in,-DeckSlide::in},std::array{-DeckSlide::out,DeckSlide::out},std::array{.0338f,-.0094f}})
        if(!still(to) || !sweeps(to)) return 1;
    if(!points() || !decks() || !thumbs() || !levers() || !edge() || !feels() || !beside() || !stick()) return 1;
    std::puts("PASS finger point: in front of every switch, with the decks moved, thumbs, edge, on the trigger and off it, beside a lever, on the way to the stick");
}
