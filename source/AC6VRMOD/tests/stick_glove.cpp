// A stick on the glove (BACKLOG 160, LEVER DETACH): the hand stays as it is round a stick, its forefinger alone straightens for a button, and
// the end of it that is drawn is the one that pushes. CPU only.
#include "ally_button.hpp"
#include "finger_point.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "pilot.hpp"
#include "stick.hpp"
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <span>
#include <vector>
using namespace ac6;
namespace {
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"stick_glove:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float dt=1.f/90;
const XrPosef anchor{{0,0,0,1},{0,0,0}};
Rot nod(float degrees){const float a=degrees*.0087266463f;return {std::sin(a),0,0,std::cos(a)};}
float apart(Vec a,Vec b){return Pilot::norm(minus(a,b));}
// A hand round its controller, its grip pose at p of the cabin: closed, the forefinger on the trigger.
HandInput hand(int side,Vec p,float degrees=45,float trigger=0,float squeeze=.3f){
    HandInput h{};
    h.tracked=h.oriented=h.force=true;h.rotation=nod(degrees);h.hold=handhold::of("/interaction_profiles/valve/index_controller",side);
    const Vec d=minus(p,eyePoint);
    h.position={d.x,d.y,2-d.z};
    h.trigger=trigger;h.pressure=squeeze;h.fingers=1;
    return h;
}
Vec tip(const HandInput& h,int side,float index=.15f){GlovePose g;g.update(h,anchor);g.index=index;return Ignition::fingertip(g,side);}
// As Cockpit::track has a hand with its stick on the glove.
struct Hand {
    FingerPoint point;
    GlovePose g;
    explicit Hand(bool gloves=false){point.gloves=gloves;}
    void frame(int i,const HandInput& h,bool keeps=true){
        g.update(h,anchor);
        g.grip=2;g.index=.691f+.05f*h.trigger;
        point.update(i,g,h,anchor,true,false,dt,{},!keeps);
    }
};
// The point of the hand that lies on the stick is the same on the mount and on the glove, and onGlove() leaves the hand where it is.
bool stays(){
    for(int i:{0,1}){
        // Every point of the stick, drawn on the glove of a hand that has it on the mount (the shader: the place of the hand, and from there the
        // way from contact() along its axes), is where the mount has it, however that leans.
        for(XrVector2f lean:{XrVector2f{},XrVector2f{1,0},XrVector2f{-.4f,.7f},XrVector2f{0,-1}}){
            GlovePose on;on.visible=true;on.onHandle(i,lean);
            const auto slope=leverSlope(lean);
            const Vec up=Pilot::unit({slope.x,1,slope.y},{}),right=Pilot::unit(cross(up,{0,0,1}),{}),ahead=cross(right,up),pivot=leverPivot(i);
            const auto by=[](Vec r,Vec u,Vec f,Vec v){return plus(scale(r,v.x),plus(scale(u,v.y),scale(f,v.z)));};
            for(const Vec p:{pivot,GlovePose::contact(i),Vec{i?.361f:-.361f,.543f,.132f},Vec{i?.33f:-.33f,.75f,.20f}}){
                const Vec mount=plus(pivot,by(right,up,ahead,minus(p,pivot)));
                const auto& b=on.basis;
                REQUIRE(apart(plus(b.position,by(b.right,b.up,b.forward,minus(p,GlovePose::contact(i)))),mount)<1e-5f);
            }
        }
        GlovePose g;g.update(hand(i,{i?.2f:-.2f,.85f,.1f}),anchor);
        const Vec was=g.basis.position;
        g.actuator={.3f,-.2f,.8f,0};
        g.onGlove(0,false);
        REQUIRE(g.visible && apart(g.basis.position,was)==0 && g.actuator[3]==1 && g.actuator[2]==.8f && g.grip==1 && g.straight==0);
        g.onGlove(1,true);
        REQUIRE(g.actuator[3]==2 && g.actuator[2]==0 && g.straight==1);
        g.onGlove(std::nanf(""),false);
        g.update(hand(i,{i?.2f:-.2f,.85f,.1f}),anchor);
        REQUIRE(g.straight==0);
        GlovePose none;none.onGlove(1,true);
        REQUIRE(!none.visible && none.straight==0);
        // What the straight finger has put on is taken off again.
        for(bool gloves:{false,true}){
            GlovePose far_=g;far_.grip=2;
            const Vec at=far_.basis.position,by=FingerPoint::further(far_,i,1,gloves);
            far_.basis.position=plus(at,by);
            far_.onGlove(1,false,FingerPoint::further(far_,i,1,gloves));
            REQUIRE(apart(far_.basis.position,at)<1e-6f && std::abs(Pilot::norm(by)-(gloves?.02294f:.02366f)*bodysize::scale())<.0001f && Pilot::norm(FingerPoint::further(g,i,1,gloves))==0);
        }
    }
    return true;
}
// Off the mount and back: it begins where the one hand is, ends where the other is, and is a hand on the way.
bool goes(){
    for(int i:{0,1}) for(float up:{0.f,45.f,80.f}){
        GlovePose on;on.visible=true;on.onHandle(i,{});
        GlovePose away;away.update(hand(i,{i?.2f:-.2f,.85f,.1f},up),anchor);
        Vec last=on.basis.position;
        for(int n=0;n<=20;++n){
            GlovePose g=on;g.between(away,n/20.f);
            const auto& b=g.basis;
            REQUIRE(b.usable() && std::abs(dot(b.up,b.forward))<1e-4f && std::abs(dot(b.up,b.right))<1e-4f && std::abs(Pilot::norm(b.right)-1)<1e-4f);
            REQUIRE(apart(cross(b.up,b.forward),b.right)<1e-4f);
            REQUIRE(apart(b.position,last)<apart(on.basis.position,away.basis.position)/20+1e-5f);
            last=b.position;
            if(n==0) REQUIRE(apart(b.up,on.basis.up)<1e-4f && apart(b.position,on.basis.position)<1e-5f);
            if(n==20) REQUIRE(apart(b.up,away.basis.up)<1e-3f && apart(b.forward,away.basis.forward)<1e-3f && apart(b.position,away.basis.position)<1e-5f);
        }
        GlovePose none,g=on;g.between(none,.5f);
        REQUIRE(apart(g.basis.position,on.basis.position)==0);
    }
    return true;
}
// The middle line of the drawn forefinger of the pilot's body, its three parts, in the space of the rest mesh: the middles of its outline from the back
// of the hand and from the side, measured on pilot.ac6mesh. That mesh is bent (BACKLOG 189), and no bone says so.
constexpr Vec middleLine[3]={{.74579f,-.64990f,.14640f},{.67899f,-.72420f,.12043f},{.73373f,-.58853f,.33951f}};
struct Bends {float second,first,end;};
// How far the finger breaks sideways, that is out of the plane of its first part and the back of the hand: at the second joint, at the first one, and its
// end against its root. In degrees, to the thumb above 0.
Bends sideways(const Pilot& p,int i){
    const float s=i?1.f:-1.f;
    const auto& palm=p.fingers[16*i];
    const auto line=[&](int k){const Vec v=middleLine[k];return Pilot::unit(p.fingers[16*i+1+k].direction({s*v.x,v.y,v.z}),{});};
    const Vec back=Pilot::unit(palm.direction({s*.72194f,.69196f,0}),{}),root=line(0);
    Vec side=Pilot::unit(cross(back,root),{});
    if(dot(side,palm.z)<0) side=scale(side,-1);     // the thumb is there
    const auto out=[&](int k){return 57.29578f*std::asin(std::clamp(dot(line(k),side),-1.f,1.f));};
    return {out(1),out(2)-out(1),out(2)};
}
// Straight sideways in everything that it does: a free hand from pointing to a fist, on the trigger all its way, off it with the stick on the glove and half
// way there, round PITCH LOCK. Both hands, every size (189).
bool straight(){
    const int was=bodysize::step;
    float worst=0,apart_=0;
    int seen=0;
    const auto look=[&](const char* what,int i,const GlovePose& g){
        Pilot p;p.nativeHands=p.newStick=true;p.size=bodysize::scale();
        const float s=i?1.f:-1.f;
        p.poseHand(i,g,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(g,i,true));
        const Bends b=sideways(p,i);
        worst=std::max({worst,std::abs(b.second),std::abs(b.first),std::abs(b.end)});++seen;
        if(worst>=1.5f) std::printf("%s, %s hand of %d cm: %+.1f degrees at the second joint, %+.1f at the first, the end %+.1f\n",what,i?"right":"left",bodysize::kCm[size_t(bodysize::step.load())],b.second,b.first,b.end);
        return p;
    };
    for(int tall=0;tall<int(bodysize::kCm.size());++tall) for(int i:{0,1}) for(float up:{0.f,45.f,80.f}){
        bodysize::step=tall;
        GlovePose g;g.update(hand(i,{i?.2f:-.2f,.85f,.1f},up),anchor);
        for(float grip:{.15f,1.f}) for(int n=0;n<=17;++n){
            g.actuator={};g.grip=grip;g.index=.15f+.05f*float(n);
            const Pilot p=look("a free hand",i,g);
            if(n) continue;
            // Straight, it ends within its pad of where the switches have it.
            apart_=std::max(apart_,apart(p.fingers[16*i+3].at({(i?1.f:-1.f)*.715f,-.050f,-.021f}),Ignition::fingertip(g,i))/bodysize::scale());
        }
        g.grip=2;g.index=.15f;
        for(int n=0;n<=20;++n) for(float part:{0.f,.25f,.5f,.75f,1.f}){
            GlovePose on=g;on.onGlove(0,false);on.actuator[2]=float(n)/20*(1-part);on.straight=part;
            look(part==0?"on the trigger":"off the trigger",i,on);
        }
        GlovePose lock=g;lock.straight=0;lock.actuator={0,0,0,-1};
        look("round PITCH LOCK",i,lock);
    }
    bodysize::step=was;
    std::printf("body: the forefinger breaks sideways by %.2f degrees at most, in %d hands; pointing, its end is within %.1f mm of where it pushes\n",worst,seen,apart_*1000);
    REQUIRE(worst<1.5f && apart_<.0074f);
    return true;
}
// The hand of the pilot's body: its forefinger ends where the switches have it, and has the same slight bend as the pointing finger of a free hand, corner by corner (BACKLOG 170).
// On its way there and back the last two joints open by the same part. And it lies to the palm as that of a free hand: neither to the thumb, seen from the
// side, nor back, seen from above (183).
bool body(){
    float worst=0,unlike=0,apace=0,held=1e3f,beside=0,back=0;
    const int was=bodysize::step;
    for(int tall=0;tall<int(bodysize::kCm.size());++tall) for(int i:{0,1}) for(float up:{0.f,45.f,80.f}) for(float part:{0.f,.1f,.25f,.5f,.75f,.9f,1.f}){
        bodysize::step=tall;
        const float size=bodysize::scale();
        GlovePose g;g.update(hand(i,{i?.2f:-.2f,.85f,.1f},up),anchor);
        g.actuator={};
        g.grip=2;g.index=.15f;
        const Vec put=FingerPoint::further(g,i,part),was_=g.basis.position;
        g.basis.position=plus(was_,put);
        const Vec works=Ignition::fingertip(g,i);
        g.onGlove(part,false,put);
        REQUIRE(apart(g.basis.position,was_)<1e-6f);
        Pilot p;p.nativeHands=p.newStick=true;p.size=size;
        const float s=i?1.f:-1.f;
        p.poseHand(i,g,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(g,i,true));
        const Vec end=p.fingers[16*i+3].at({s*.715f,-.050f,-.021f});
        const float off=apart(end,works);
        if(part==1) worst=std::max(worst,off);
        else if(part==0) REQUIRE(off>.04f);     // round the stick it is far from there
        const auto bent=[&](const Pilot& of,int k){
            // Without what makes the stored finger straight: each bone has that turn of its own in it.
            const auto axis=[&](int n){const auto& t=Pilot::straightened[n];return Pilot::unit(of.fingers[16*i+1+n].direction({t.x.x,s*t.y.x,s*t.z.x}),{});};
            return 57.29578f*std::acos(std::clamp(dot(axis(k),axis(k+1)),-1.f,1.f));
        };
        GlovePose on=g;on.straight=0;
        Pilot round_;round_.nativeHands=round_.newStick=true;round_.size=size;
        round_.poseHand(i,on,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(on,i,true));
        for(int k:{0,1}){
            const float arc=k?3.f:4.5f;
            apace=std::max(apace,std::abs(bent(p,k)-((1-part)*bent(round_,k)+part*arc)));
            held=std::min(held,bent(round_,k));
        }
        if(part==1){
            GlovePose f;f.update(hand(i,{i?.2f:-.2f,.85f,.1f},up),anchor);
            f.actuator={};f.index=FingerPoint::straight;
            Pilot open;open.nativeHands=open.newStick=true;open.size=size;
            open.poseHand(i,f,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(f,i,true));
            // A corner of the finger, as the two last bones carry it, seen from the first.
            const auto seen=[&](const Pilot& of,int k,Vec v){
                const auto& a=of.fingers[16*i+1];
                const Vec d=minus(of.fingers[16*i+1+k].at(v),a.p);
                return Vec{dot(d,a.x)/(size*size),dot(d,a.y)/(size*size),dot(d,a.z)/(size*size)};
            };
            // Every bone of it against the palm: along the back of the hand, to the thumb, and out of the back.
            const auto lies=[&](const Pilot& of,int k){
                const auto &h=of.fingers[16*i],&a=of.fingers[16*i+1+k];
                const Vec along=Pilot::unit(h.direction({s*.06861f,-.06541f,.0133f}),{}),thumb_=Pilot::unit(minus(h.z,scale(along,dot(h.z,along))),{}),out_=cross(thumb_,along);
                const Vec bone{s*middleLine[k].x,middleLine[k].y,middleLine[k].z},d=a.direction(bone);
                return std::pair{57.29578f*std::atan2(dot(d,thumb_),dot(d,along)),57.29578f*std::atan2(s*dot(d,out_),dot(d,along))};
            };
            for(int k:{0,1,2}){
                const auto a=lies(p,k),b=lies(open,k);
                beside=std::max(beside,std::abs(a.first-b.first));back=std::max(back,std::abs(a.second-b.second));
                REQUIRE(std::abs(b.first-lies(open,0).first)<1.5f && std::abs(b.first)<8 && std::abs(b.second)<15);     // that of a free hand is straight
            }
            for(int k:{1,2}) for(const Vec v:{Vec{s*.67889f,-.02271f,-.02883f},Vec{s*.69542f,-.03864f,-.02308f},Vec{s*.715f,-.050f,-.021f},Vec{s*.70f,-.020f,-.040f}})
                unlike=std::max(unlike,apart(seen(p,k,v),seen(open,k,v)));
        }
        // Nothing else of the hand moves for it.
        GlovePose h=g;h.straight=0;
        Pilot q;q.nativeHands=q.newStick=true;q.size=size;
        q.poseHand(i,h,{s*.586532f,.065954f,-.074236f},Pilot::nativeWrist(h,i,true));
        for(int k=0;k<16;++k) if(k<1 || k>3) REQUIRE(apart(p.fingers[16*i+k].p,q.fingers[16*i+k].p)<1e-6f);
    }
    bodysize::step=was;
    std::printf("body: the end of the gently curved forefinger is %.1f mm from where it pushes, nowhere more than %.3f mm unlike that of a free hand; its joints go "
                "together within %.2f degrees, from %.0f and more\n",worst*1000,unlike*1000,apace,held);
    std::printf("body: against its palm it lies within %.2f degrees to the thumb and %.2f back as that of a free hand\n",beside,back);
    REQUIRE(beside<.5f && back<.5f);
    // Round the stick they are bent by 51 and 30 degrees; the smallest hand lies a third further open round it.
    REQUIRE(worst<.002f && unlike<.0001f && apace<.2f && held>19);
    return true;
}
// In front of a button the forefinger is straight, whatever the hand holds; with nothing near it stays on the trigger; and the thumb, which is on
// the hat, works nothing of the cabin.
bool points(bool gloves){
    int seen=0;
    std::vector<Vec> faces(std::begin(Ignition::buttons),std::end(Ignition::buttons));
    for(int k=0;k<PanelButtons::Count;++k) faces.push_back(PanelButtons::face(k));
    for(const Vec p:AuxSwitches::buttons) faces.push_back(p);
    for(int i:{0,1}) for(const Vec face:faces) for(float up:{20.f,45.f}) for(float trigger:{0.f,1.f}) for(float squeeze:{.2f,1.f}){
        // The end of the finger that is seen, the straight one, stands there.
        const Vec put=minus(plus(face,{0,.01f,-.02f}),tip(hand(i,{},up),i));
        GlovePose out;out.update(hand(i,put,up),anchor);out.grip=2;
        const Vec p=minus(put,FingerPoint::further(out,i,1,gloves));
        const auto from=[&](Vec v){return apart(p,v);};
        if(from(SeatHome::nearest(p))<.13f) continue;
        const HandInput h=hand(i,p,up,trigger,squeeze);
        Hand one(gloves);
        for(int n=0;n<60;++n) one.frame(i,h);
        REQUIRE(one.point.on[i] && one.point.amount[i]>.9f && one.g.index<.25f && Ignition::point(one.g,i));
        ++seen;
        // On the way there and back no thumb: neither for the rockers nor for COM and VOL.
        for(int n=0;n<60;++n){
            one.frame(i,hand(i,plus(p,{0,.010f*n,-.010f*n}),up,trigger,squeeze));
            REQUIRE(Ignition::point(one.g,i) || !(one.g.grip>=0 && one.g.grip<=1));
        }
        REQUIRE(!one.point.on[i] && one.point.amount[i]==0 && one.g.index>.65f);
    }
    REQUIRE(seen>200);
    // Over the empty mount it goes for the keys beside that as well, but not once the stick is to come back.
    const Vec over=plus(grips[1],{0,.02f,-.02f});
    Hand keeps(gloves),returns(gloves);
    for(int n=0;n<60;++n){keeps.frame(1,hand(1,over));returns.frame(1,hand(1,over),false);}
    std::printf("points: %d hands in front of a switch; over the mount %s, coming back %s\n",seen,keeps.point.on[1]?"straight":"on the trigger",returns.point.on[1]?"straight":"on the trigger");
    REQUIRE(!returns.point.on[1]);
    return true;
}
// Hands with a stick on them that mean one button: 22 cm away, onto it within 4 mm of its middle, up to 2 cm too deep, and away again. As
// fast as a hand is, turned as it happens to be, and some with the trigger still pulled.
bool works(bool gloves){
    struct Panel {const char* name;std::span<const PushSpot> spots;};
    const Panel panels[]={{"MUTE",PanelButtons::spot(PanelButtons::Mute)},{"SYSTEM",PanelButtons::spot(PanelButtons::System)},{"the nine",OptionPad::spots()},
                          {"scan, access, auto, repair",AuxSwitches::spots},{"ally",AllyButton::spots},{"start",Ignition::spots}};
    std::mt19937 dice(160);
    const auto of=[&](float a,float b){return a+(b-a)*float(dice()%10001)/10000.f;};
    int all=0,right=0;
    for(const auto& panel:panels){
        int hands=0,meant=0,other=0,twice=0,on_trigger=0,beside=0;
        for(int n=0;n<40000 && hands<2000;++n){
            const auto& s=panel.spots[dice()%panel.spots.size()];
            if(s.flick || s.push.y<-.99f) continue;         // tabs are flipped; the rockers and the keys of the desk from above have tests of their own
            const int i=s.face.x>0?1:0;
            const float up=of(-10,50),deep=of(.004f,.020f),in=of(.25f,.60f),stays=of(.03f,.15f),trigger=dice()%4?0.f:1.f;
            const Vec aim=plus(s.face,plus(scale(s.up(),of(-.004f,.004f)),{of(-.004f,.004f),0,0}));
            const Vec side=plus(scale(s.up(),of(-.03f,.03f)),{of(-.03f,.03f),0,0});
            const HandInput at=hand(i,{},up,trigger);
            GlovePose seen;seen.update(at,anchor);seen.grip=2;     // the finger that is seen goes there, and that is straight
            const Vec off=plus(minus(tip(at,i),at.inSeat(anchor)),FingerPoint::further(seen,i,1,gloves));
            if(apart(minus(aim,off),SeatHome::nearest(minus(aim,off)))<.13f) continue;
            ++hands;
            Hand one(gloves);PushFinger finger;
            int fired=0,wrong=0;
            HandInput last{};
            for(float t=-.3f;t<in*2+stays+.3f;t+=dt){
                const float k=t<in?std::clamp(t/in,0.f,1.f):1-std::clamp((t-in-stays)/in,0.f,1.f),e=k*k*(3-2*k);
                const Vec to=plus(aim,plus(scale(s.push,-.22f*(1-e)+deep*e),scale(side,1-e)));
                last=hand(i,plus(minus(to,off),{of(-.0007f,.0007f),of(-.0007f,.0007f),of(-.0007f,.0007f)}),up,trigger);
                one.frame(i,last);
                finger.step(Ignition::point(one.g,i,finger.on),panel.spots);
                if(finger.fired) ++(panel.spots[size_t(finger.over)].key==s.key?fired:wrong);
            }
            meant+=fired>0;other+=wrong>0;twice+=fired>1;
            // 22 cm away it is on the trigger again, but for a hand that is at the next switch there.
            const bool next=GripPick::atSwitch(last,i,anchor)<FingerPoint::out;
            on_trigger+=one.g.index>.65f || next;beside+=next;
        }
        std::printf("a button of %-28s %5d hands, %5d pushed it, %d another, %d twice; %d back on the trigger, %d at the next switch\n",panel.name,hands,meant,other,twice,on_trigger-beside,beside);
        all+=hands;right+=meant;
        REQUIRE(!hands || (meant>=.98f*hands && other<=.002f*hands && !twice && on_trigger==hands && beside<hands));
    }
    REQUIRE(all>=5000);
    std::printf("%d hands with a stick on them, %.2f %% pushed what they meant\n",all,100.f*float(right)/float(all));
    return true;
}
// stick.ac6mesh as it is on this PC: what stays on the deck and what goes with the hand; and the closed glove of that file, bent by the numbers
// that the vertex shader has.
bool file(const std::filesystem::path& path){
    std::ifstream in(path,std::ios::binary);
    if(!in){std::puts("no stick.ac6mesh here: its parts are not looked at");return true;}
    char name[8]{};uint32_t head[2]{};
    in.read(name,8);in.read(reinterpret_cast<char*>(head),8);
    REQUIRE(in && !std::memcmp(name,"AC6STK01",8) && head[0]%3==0 && head[0]<1000000 && head[1]<1000000);
    std::vector<std::array<float,9>> v(head[0]),held(head[1]);
    in.read(reinterpret_cast<char*>(v.data()),std::streamsize(v.size()*36));
    in.read(reinterpret_cast<char*>(held.data()),std::streamsize(held.size()*36));
    std::array<float,117> c{};
    in.read(reinterpret_cast<char*>(c.data()),std::streamsize(c.size()*4));
    REQUIRE(bool(in));
    const Vec column{0,.99520647f,.0977963f};
    int deck=0,goes=0;
    float top=0,low=1;
    for(size_t k=0;k<v.size();++k){
        const auto& p=v[k];
        REQUIRE(p[8]==v[k-k%3][8]);
        const Vec d=minus({std::abs(p[0]),p[1],p[2]},{.361f,.515f,.129f});
        const float h=dot(d,column),r=Pilot::norm(minus(d,scale(column,h)));
        if(p[8]==102 || p[8]==103){++deck;top=std::max(top,h);REQUIRE((p[8]==103)==(p[0]>0));}
        else if(r<.045f){++goes;low=std::min(low,h);}
    }
    std::printf("file: %d corners stay on the deck, up to %.1f mm; what goes with the hand begins at %.1f mm\n",deck,top*1000,low*1000);
    if(!deck){std::puts("  (the file of before 160)");return true;}
    REQUIRE(goes>1000 && top<.0345f && low>.0135f && low<.0155f);
    // The seam of the forefinger that Ignition::fingertip goes by, in the closed glove.
    if(held.empty()) return true;
    // The closed glove, as the vertex shader bends it: from the trigger to where the switches have the straight finger.
    const auto rest=[](const std::array<float,9>& h){return scale(Vec{57-h[2],97-h[0],h[1]-343},.00064f);};
    size_t tip_=0;
    float near_=1;
    for(size_t k=0;k<held.size();++k) if(const float d=apart(rest(held[k]),{-.02609f,.01218f,.07899f});d<near_){near_=d;tip_=k;}
    REQUIRE(near_<.0005f);
    const auto bent=[&](const std::array<float,9>& h,float part){
        const Vec at=rest(h);
        Vec a=at;
        const float share=(h[7]-std::floor(h[7]))/.9f;
        for(int j=2;j>=0;--j){
            const float* q=&c[size_t(7*(3+j))];
            const Vec joint{q[0],q[1],q[2]},w=scale(StickMount::straight[j],part);
            const float x=std::clamp((dot(minus(at,joint),{q[3],q[4],q[5]})+q[6])/(2*q[6]),0.f,1.f);
            a=plus(joint,Pilot::turned(minus(a,joint),scale(w,x*x*(3-2*x))));
        }
        return plus(at,scale(minus(a,at),share));
    };
    GlovePose g;
    g.basis={{1,0,0},{0,1,0},{0,0,1},{}};g.visible=true;g.index=FingerPoint::straight;g.grip=2;
    const int was=bodysize::step;
    bodysize::step=int(bodysize::kCm.size())-1;
    const Vec goal=plus(Ignition::fingertip(g,1),FingerPoint::further(g,1,1,true));
    bodysize::step=was;
    const float off=apart(bent(held[tip_],1),goal);
    std::printf("the closed glove: the end of its straight forefinger is %.1f mm from there, %.0f mm on the trigger\n",off*1000,apart(rest(held[tip_]),goal)*1000);
    REQUIRE(off<.002f);
    // Its middle in nine places along it: from the side a line that does not go to the thumb, from above the end not further back than the middle
    // joint (183). The open glove has 1.9 degrees and 0.7 mm; 42r had 6.2 and 2.0, and its end 3 mm back.
    std::array<Vec,9> middle{};
    for(int j=0;j<9;++j){
        const float at=c[23]+.020f+.008f*float(j);
        Vec low{1,1,1},high{-1,-1,-1};int n=0;
        for(const auto& h:held){
            if((h[7]-std::floor(h[7]))/.9f<=.9f) continue;
            const Vec v=bent(h,1);
            if(std::abs(v.z-at)>=.003f) continue;
            low={std::min(low.x,v.x),std::min(low.y,v.y),v.z};high={std::max(high.x,v.x),std::max(high.y,v.y),v.z};++n;
        }
        REQUIRE(n>50);
        middle[size_t(j)]={(low.x+high.x)/2,(low.y+high.y)/2,.008f*float(j-4)};
    }
    float mean=0,slope=0,squares=0,bow=0;
    for(const Vec m:middle){mean+=m.y/9;squares+=m.z*m.z;}
    for(const Vec m:middle) slope+=m.y*m.z/squares;
    for(const Vec m:middle) bow=std::max(bow,std::abs(m.y-mean-slope*m.z));
    std::printf("the closed glove: from the side its straight forefinger goes %.1f degrees to the thumb, %.1f mm off a line; from above its end is %.1f mm back of its middle\n",
                57.29578f*std::atan(slope),bow*1000,(middle[8].x-middle[4].x)*1000);
    REQUIRE(std::abs(57.29578f*std::atan(slope))<4.5f && bow<.0014f && middle[8].x<middle[4].x);
    return true;
}
}
int main(int argc,char** argv){
    const std::filesystem::path root=argc>1?argv[1]:"offline/addons/stick.ac6mesh";
    const bool ok=stays() && goes() && straight() && body() && points(false) && points(true) && works(false) && works(true) && file(root);
    if(ok) std::puts("stick_glove ok");
    return ok?0:1;
}
