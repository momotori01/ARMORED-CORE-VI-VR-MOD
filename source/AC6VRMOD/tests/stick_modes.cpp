// The two settings of the right stick (Levers::select): which way looks up, and tilt or twist to turn. CPU only.
// The hands are simulated ones, with the squeeze of an Index controller (force) and of a Quest controller (travel).
#include "arm_trace_controls.hpp"
#include "ac6_look_option.hpp"
#include "pad.hpp"
#include "pilot.hpp"
#include "switch_pulse.hpp"
#include <cstdio>
#include <cstring>
#include <map>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"stick_modes:%d %s\n",__LINE__,#x);return false;} }while(0)
constexpr float degree=.0174532925f;

Rot times(Rot a,Rot b){
    const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
    return {w.x,w.y,w.z,a.w*b.w-dot(u,v)};
}
Vec unit(Vec v){return scale(v,1/std::sqrt(dot(v,v)));}
// About an axis of the cabin (left-handed), in the axes of the headset.
Rot spin(Vec axis,float angle){
    axis=unit(axis);
    const float s=-std::sin(angle/2);
    return {axis.x*s,axis.y*s,-axis.z*s,std::cos(angle/2)};
}
const Vec upright{0,1,0};
const Vec columnNow=[]{ // the column of the stick at rest
    GlovePose g;
    g.visible=true;
    g.onHandle(1,{});
    return plus(scale(g.basis.up,twistColumn.y),scale(g.basis.forward,twistColumn.z));
}();

struct Hands {
    Pair pair{};
    Levers levers{};
    HandInput raw[2]{};
    Rot grabbed[2]{{0,0,0,1},{0,0,0,1}};
    float on=1,off=0;
    Hands(bool force,Rot seat,Rot hold){
        pair.panel={seat,{.3f,1.2f,-1.7f}};
        for(int i=0;i<2;++i){
            grabbed[i]=hold;
            raw[i].tracked=raw[i].oriented=true;
            raw[i].force=force;
            place(i,{});
        }
        on=force?.2f:.85f;
    }
    // The hand on its stick, `by` metres away from where it took hold, turned by the rotation of the cabin.
    void place(int i,Vec by,Rot turn={0,0,0,1}){
        const auto anchor=pair.anchor();
        const Vec seen=minus(plus(grips[i],by),eyePoint);
        raw[i].position=plus(anchor.position,rotate(anchor.orientation,{seen.x,seen.y,2-seen.z}));
        raw[i].rotation=times(anchor.orientation,times(turn,grabbed[i]));
    }
    // Leant, and turned if the stick is twisted, so that the stick says `to`.
    void lean(int i,XrVector2f to){place(i,{},Handle::turnFor(to,levers.side[i].twist));}
    // About a line of the cabin that is `centre` away from the grip.
    void turn(int i,Vec axis,float angle,Vec centre={},Vec by={}){
        axis=unit(axis);
        place(i,plus(by,minus(centre,turned(centre,axis,angle))),spin(axis,angle));
    }
    void squeeze(int i,bool held){raw[i].pressure=held?on:off;}
    void step(){levers.update(raw,pair);}
    void grab(){
        for(int i=0;i<2;++i){place(i,{});squeeze(i,false);}
        step();
        for(int i=0;i<2;++i) squeeze(i,true);
        step();
    }
    XINPUT_GAMEPAD pad() const {
        const Buttons none[2]{};
        return armtrace::pad(0,levers,none);
    }
};
bool about(int value,float share,float room=.004f){return std::abs(value/32767.f-share)<room;}

// Both settings in every combination, both kinds of squeeze, the game's own option either way, seat and hand anyhow.
bool table(){
    const Rot seats[]={{0,0,0,1},spin({0,1,0},.7f),spin({.2f,1,.1f},-2.4f)};
    const Rot holds[]={{0,0,0,1},spin({1,0,0},.6f),spin({.4f,-.3f,.8f},2.6f)};
    int seen=0;
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(bool push:{false,true}) for(bool twist:{false,true})
    for(bool reversed:{false,true}) for(Rot seat:seats) for(Rot hold:holds){
        Hands h(force,seat,hold);
        h.levers.toggle=toggle;
        h.levers.lookReversed=reversed;
        h.levers.select(push,twist);
        REQUIRE(h.levers.pushUp==push && h.levers.twist==twist);
        h.grab();
        REQUIRE(h.levers.side[0].latched && h.levers.side[1].latched);
        auto p=h.pad();
        REQUIRE(!p.sThumbRX && !p.sThumbRY && !p.sThumbLX && !p.sThumbLY);
        // What looks up in the game: RY up, or down with the option on REVERSE.
        const float up=reversed?-1.f:1.f,ahead=push?up:-up;
        h.lean(1,{0,1});h.step();p=h.pad();
        REQUIRE(about(p.sThumbRY,ahead) && !p.sThumbRX);
        h.lean(1,{0,-1});h.step();p=h.pad();
        REQUIRE(about(p.sThumbRY,-ahead) && !p.sThumbRX);
        leverfeel::chosen=0;        // how much less it says on the way is for lever_feel
        h.lean(1,{0,.5f});h.step();p=h.pad();
        REQUIRE(about(p.sThumbRY,ahead*.5f) && !p.sThumbRX);
        for(float side:{-1.f,1.f}){
            // Carried sideways, that is nothing.
            h.place(1,{side*.1f,0,0});h.step();p=h.pad();
            REQUIRE(!p.sThumbRX && !p.sThumbRY);
            // Twisted: about the wrist behind the grip, about the grip, and with a hand that is carried sideways.
            for(Vec centre:{Vec{0,0,-.08f},Vec{},Vec{.02f,0,-.07f}}) for(float away:{0.f,.06f}){
                h.turn(1,columnNow,side*26*degree,centre,{twist?-side*away:0,0,0});h.step();p=h.pad();
                if(twist) REQUIRE(about(p.sThumbRX,side) && !p.sThumbRY);
                else REQUIRE(std::abs(p.sThumbRX)<.6f*32767); // the column is not quite upright
            }
            h.turn(1,upright,side*14.5f*degree,{0,0,-.08f});h.step();p=h.pad();
            if(twist) REQUIRE(about(p.sThumbRX,side*.5f) && !p.sThumbRY);
            // The other two ways of a wrist: ahead and back are the same on every stick, a roll is nothing to one that is twisted.
            for(int lean:{0,1}){
                h.turn(1,lean?Vec{0,0,1}:Vec{1,0,0},side*26*degree);h.step();p=h.pad();
                const float x=twist || !lean?0:-side,y=lean?0:side*ahead;
                REQUIRE(about(p.sThumbRX,x) && about(p.sThumbRY,y));
            }
        }
        // The left stick is what it was.
        h.lean(0,{1,0});h.step();p=h.pad();
        REQUIRE(about(p.sThumbLX,1) && !p.sThumbLY);
        h.place(0,{},times(Handle::turnFor({0,1},false),spin(upright,.5f)));h.step();p=h.pad();
        REQUIRE(about(p.sThumbLY,1) && !p.sThumbLX);
        leverfeel::chosen=1;
        ++seen;
    }
    REQUIRE(seen==288);
    return true;
}

bool twisting(){
    Hands h(true,spin({0,1,0},.4f),spin({1,0,0},.5f));
    h.levers.select(false,true);
    h.grab();
    // Turned to the right and leant ahead, degrees, by a hand that the body has carried off a little.
    const auto share=[&](float degrees,float ahead=0){h.place(1,{.02f,-.01f,.05f},times(spin({1,0,0},ahead*degree),spin(upright,degrees*degree)));h.step();return h.levers.side[1].axis;};
    for(float d:{0.f,1.f,-3.9f}) REQUIRE(share(d).x==0);
    float last=0;
    for(float d=4.5f;d<24.9f;d+=.5f){const float x=share(d).x;REQUIRE(x>last && x<1 && std::abs(share(-d).x+x)<1e-3f);last=x;}
    for(float d:{25.1f,60.f,120.f,150.f}) REQUIRE(share(d).x==1 && share(-d).x==-1);
    last=0;                         // all the way round, both ways: never a jump from one side to the other
    for(float d=0;d<=400;++d){const float x=share(d).x;REQUIRE(std::abs(x-last)<.06f);last=x;}
    for(float d=400;d>=-400;--d){const float x=share(d).x;REQUIRE(std::abs(x-last)<.06f);last=x;}
    // Both at their end: the rim, in the same direction. The stick itself is drawn as the hand holds it.
    const auto both=share(26,-18);
    REQUIRE(both.x==1 && both.y==-1);
    auto p=h.pad();
    REQUIRE(about(p.sThumbRX,.70711f) && about(p.sThumbRY,.70711f)); // pulled: looks up
    // Neither changes the other below that.
    const auto one=share(14,10),turnOnly=share(14),pushOnly=share(0,10);
    REQUIRE(std::abs(one.x-turnOnly.x)<.02f && std::abs(one.y-pushOnly.y)<.08f);
    // A wrist that nods 15 and rolls 10 degrees while it goes ahead, as an arm does.
    h.place(1,{.03f,.01f,.1f},times(spin({1,0,0},18*degree),spin({0,0,1},10*degree)));h.step();
    REQUIRE(h.levers.side[1].axis.x==0 && h.levers.side[1].axis.y>.8f);
    // The hand's place counts from where it took hold, also when it was twisted then.
    h.squeeze(1,false);h.turn(1,upright,20*degree);h.step();
    REQUIRE(!h.levers.side[1].latched && !h.pad().sThumbRX);
    h.squeeze(1,true);h.step();
    REQUIRE(h.levers.side[1].latched && !h.pad().sThumbRX);
    h.turn(1,upright,45.5f*degree);h.step();
    REQUIRE(about(h.pad().sThumbRX,1));
    h.turn(1,upright,5.5f*degree);h.step();
    REQUIRE(about(h.pad().sThumbRX,leverfeel::says({-.5f,0},true).x));
    // The seat moves under the hand: nothing changes.
    const auto was=h.levers.side[1].axis;
    h.levers.shift({0,.02f,.03f});
    h.turn(1,upright,5.5f*degree,{},{0,.02f,.03f});h.step();
    REQUIRE(std::abs(h.levers.side[1].axis.x-was.x)<1e-3f && std::abs(h.levers.side[1].axis.y-was.y)<1e-3f);
    // Without an orientation, or with a broken one, the stick says nothing.
    for(int broken=0;broken<3;++broken){
        Hands q(false,{0,0,0,1},{0,0,0,1});
        q.levers.select(true,true);
        q.grab();
        q.turn(1,columnNow,.4f,{},{0,0,.1f});
        if(broken==0) q.raw[1].oriented=false;
        if(broken==1) q.raw[1].rotation={};
        if(broken==2) q.raw[1].rotation.x=std::numeric_limits<float>::quiet_NaN();
        q.step();
        REQUIRE(q.levers.side[1].latched && q.pad().sThumbRX==0 && q.pad().sThumbRY==0);
    }
    // The first orientation after the grab is the zero.
    Hands q(false,{0,0,0,1},{0,0,0,1});
    q.levers.select(true,true);
    q.raw[1].oriented=false;
    q.grab();
    q.raw[1].oriented=true;
    q.turn(1,upright,.4f);q.step();
    REQUIRE(q.levers.side[1].latched && q.pad().sThumbRX==0);
    q.turn(1,upright,.4f+14.5f*degree);q.step();
    REQUIRE(about(q.pad().sThumbRX,leverfeel::says({.5f,0},true).x));
    return true;
}

// An arm is no spindle. The numbers are those of a simulated one: shoulder, elbow and wrist, hands of 6 to 10 cm.
bool arm(){
    for(bool force:{true,false}) for(float seat:{0.f,1.9f}) for(float points:{-20.f,0.f,20.f,35.f}) for(float nod:{0.f,.6f}){
        // Where the hand points as it takes hold. The nod is a runtime's own idea of a grip.
        const float to=points*degree;
        Hands h(force,spin(upright,seat),times(spin(upright,to),spin({1,0,0},nod)));
        h.levers.select(false,true);
        h.grab();
        // Turned about a wrist somewhere, and leant ahead, degrees.
        const auto axis=[&](float degrees,Vec centre,float over=0){
            h.place(1,minus(centre,turned(centre,upright,degrees*degree)),times(spin({1,0,0},over*degree),spin(upright,degrees*degree)));h.step();return h.levers.side[1].axis;
        };
        const auto behind=[&](float metres){return Vec{-metres*std::sin(to),0,-metres*std::cos(to)};};
        // A twist about a wrist that stays, one that gives way half, and a grip that stays: neither up nor down.
        for(float hand:{.06f,.08f,.10f}) for(float t:{-30.f,-25.f,-18.f,-10.f,-5.f,5.f,10.f,18.f,25.f,30.f}) for(float part:{1.f,.5f,0.f}){
            const auto a=axis(t,scale(behind(hand),part),.1f*t);     // it nods a little, too
            REQUIRE(a.y==0 && (t>0)==(a.x>0) && a.x!=0 && (std::abs(t)<25 || std::abs(a.x)>.999f));
        }
        // The whole forearm swings 6 cm: that is no push either.
        for(float t:{-10.f,10.f}) REQUIRE(axis(t,behind(.10f+.27f)).y==0);
        // Pushed and pulled with a stiff wrist, which turns with the forearm: the AC does not turn.
        for(float over:{-18.f,21.f}) for(float own:{-6.f,-3.f,3.f,6.f}){
            const auto a=axis(own,{},over);
            REQUIRE(a.x==0 && std::abs(a.y)==1);
        }
        for(float over:{-10.5f,12.f}) for(float own:{-4.8f,4.8f}) REQUIRE(axis(own,{},over).x==0);
        // Back from the end and a little too far: still.
        REQUIRE(axis(25.5f,behind(.08f)).x==1 && axis(-3.5f,behind(.08f),-2).x==0 && h.levers.side[1].axis.y==0);
        // The same hand made up from what the stick shall say.
        for(int i=-5;i<=5;++i) for(int j=-5;j<=5;++j){
            const auto by=Handle::twistedBy({i*.2f,j*.2f});
            const auto a=axis(by.x/degree,{},by.y/degree);
            REQUIRE(std::abs(a.x-i*.2f)<.002f && std::abs(a.y-j*.2f)<.002f);
        }
    }
    return true;
}

// A change in flight: the right stick lets go and says nothing until it is taken hold of anew.
bool switching(){
    for(bool force:{true,false}) for(bool toggle:{false,true}) for(int from=0;from<4;++from) for(int to=0;to<4;++to){
        Hands h(force,{0,0,0,1},{0,0,0,1});
        h.levers.toggle=toggle;
        h.levers.select(from&1,from&2);
        h.grab();
        const auto all=[&]{h.lean(1,{.7f,.7f});h.lean(0,{0,1});h.step();return h.pad();};
        auto p=all();
        REQUIRE(p.sThumbRX && p.sThumbRY && about(p.sThumbLY,1));
        if(toggle){for(int i=0;i<2;++i) h.squeeze(i,false);p=all();REQUIRE(p.sThumbRX && about(p.sThumbLY,1));}
        h.levers.select(to&1,to&2);
        if(from==to){REQUIRE(h.pad().sThumbRX==p.sThumbRX && h.levers.side[1].latched);continue;}
        const Buttons fire[2]{{{},1,true,true,true},{{},1,true,true,true}};
        for(int n=0;n<5;++n){ // at once, and as long as the hand stays closed
            p=armtrace::pad(0,h.levers,fire);
            REQUIRE(!p.sThumbRX && !p.sThumbRY && !p.bRightTrigger && !(p.wButtons&(XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_A)));
            REQUIRE(about(p.sThumbLY,1) && p.bLeftTrigger==255); // the left hand flies on
            all();
        }
        h.squeeze(1,false);
        p=all();
        REQUIRE(!p.sThumbRX && !p.sThumbRY);
        h.place(1,{});h.step();
        h.squeeze(1,true);h.step();
        p=h.pad();
        REQUIRE(h.levers.side[1].latched && !p.sThumbRX && !p.sThumbRY);
        h.lean(1,{0,1});h.step();
        REQUIRE(about(h.pad().sThumbRY,to&1?1.f:-1.f));
        h.turn(1,upright,26*degree);h.step();
        REQUIRE(about(h.pad().sThumbRX,to&2?1.f:0.f));
    }
    return true;
}

// The hand and the stick are drawn as one piece, about the same column: what the vertex shader does with a point.
bool drawn(){
    const auto shader=[](Vec p,XrVector2f slope,float turn){
        const Vec foot{.361f,.515f,.129f},column{0,.99520647f,.09779630f},pivot{.369f,.499f,.155f};
        p=plus(foot,turned(minus(p,foot),column,turn));
        const Vec up=unit({slope.x,1,slope.y}),right=unit(cross(up,{0,0,1})),d=minus(p,pivot);
        return plus(pivot,plus(scale(right,d.x),plus(scale(up,d.y),scale(cross(right,up),d.z))));
    };
    REQUIRE(std::abs(dot(twistColumn,twistColumn)-1)<1e-6f);
    for(int i=0;i<2;++i) for(float x:{-1.f,-.4f,0.f,.4f,1.f}) for(float y:{-1.f,0.f,1.f}){
        Handle s;
        s.twist=i==1;
        s.axis={x,y};
        REQUIRE(s.lean().y==y && s.lean().x==(i?0:x) && std::abs(s.turn()-(i?x*25*degree:0))<1e-6f);
        GlovePose g;
        g.visible=true;
        g.onHandle(i,s.lean(),false,s.turn());
        const auto& b=g.basis;
        REQUIRE(b.usable());
        if(i){
            REQUIRE(x==0 || (b.forward.x>0)==(x>0)); // to the right with the wrist
            const auto slope=leverSlope(s.lean());
            for(Vec p:{Vec{},Vec{.03f,.04f,-.05f},Vec{-.04f,.02f,.06f}}){
                const Vec hand=plus(b.position,plus(scale(b.right,p.x),plus(scale(b.up,p.y),scale(b.forward,p.z))));
                const Vec apart=minus(hand,shader(plus({.385f,.661f,.121f},p),slope,s.turn()));
                REQUIRE(dot(apart,apart)<1e-12f);
            }
        }
        if(x==0 || !i){ // as it always was
            GlovePose old;
            old.visible=true;
            old.onHandle(i,{x,y});
            REQUIRE(!std::memcmp(&old.basis,&b,sizeof(b)));
        }
    }
    return true;
}

// The arm of the pilot's body follows the hand that twists.
bool body(){
    constexpr float s[2]={-1,1};
    float bend[3]{};
    for(bool own:{true,false}) for(int n=0;n<=48;++n) for(float y:{-1.f,0.f,1.f}){
        const float x=(n-24)/24.f;
        GlovePose g[2];
        for(int i=0;i<2;++i){
            g[i].visible=true;
            g[i].onHandle(i,{0,y},false,i?x*twistFull:0);
        }
        Pilot p;
        p.nativeHands=true;
        p.newStick=own;
        p.update(Pair{},g);
        for(int i=0;i<2;++i){
            const Vec wrist=p.bone[3+5*i].at({s[i]*.586532f,.065954f,-.074236f}),elbow=p.bone[3+5*i].at({s[i]*.378035f,.283092f,-.084452f});
            REQUIRE(finite(wrist) && Pilot::norm(minus(wrist,Pilot::nativeWrist(g[i],i,own)))<2e-5f);
            for(int k=0;k<16;++k) REQUIRE(finite(p.fingers[16*i+k].p) && dot(cross(p.fingers[16*i+k].x,p.fingers[16*i+k].y),p.fingers[16*i+k].z)>.99f*p.size*p.size*p.size);
            if(i && own && y==0 && n%24==0) bend[n/24]=std::acos(dot(unit(minus(wrist,elbow)),g[i].basis.forward))/degree;
        }
    }
    std::printf("wrist of the body bent by %.0f, %.0f, %.0f degrees at full left, rest, full right\n",bend[0],bend[1],bend[2]);
    return true;
}

// ARM TRACE: the thumb's sticks look and turn as a gamepad's do, whatever the stick of the cabin is set to.
bool thumbs(){
    const Buttons b[2]={{{.5f,-1.f}},{{-.25f,1.f}}};
    for(int mode=0;mode<8;++mode) for(unsigned mask:{1u,2u,3u}){
        Levers levers;
        levers.select(mode&1,mode&2);
        levers.lookReversed=mode&4;
        const auto p=armtrace::pad(mask,levers,b);
        REQUIRE(p.sThumbLX==16384 && p.sThumbLY==-32767 && p.sThumbRX==-8192 && p.sThumbRY==32767);
    }
    return true;
}

struct FakeMemory final : mem::Memory {
    std::map<uintptr_t,uint8_t> bytes;
    void word(uintptr_t at,uintptr_t v){for(int i=0;i<8;++i) bytes[at+i]=uint8_t(v>>(8*i));}
    bool read(uintptr_t at,void* out,size_t size) const noexcept override {
        for(size_t i=0;i<size;++i){
            const auto b=bytes.find(at+i);
            if(b==bytes.end()) return false;
            static_cast<uint8_t*>(out)[i]=b->second;
        }
        return true;
    }
    bool write(uintptr_t,const void*,size_t) const noexcept override {return false;}
    uintptr_t base() const noexcept override {return 0x140000000;}
};
bool option(){
    using namespace lookoption;
    FakeMemory m;
    REQUIRE(!lookoption::read(m));
    m.word(0x144E03A08,0);
    REQUIRE(!lookoption::read(m));
    m.word(0x144E03A08,0x20000000);
    REQUIRE(!lookoption::read(m));
    m.word(0x200000A8,0x30000000);
    REQUIRE(!lookoption::read(m));
    for(int x=0;x<2;++x) for(int y=0;y<2;++y){
        m.bytes[0x30000013]=uint8_t(x);m.bytes[0x30000014]=uint8_t(y);
        const auto r=lookoption::read(m);
        REQUIRE(r && r->leftRight==!x && r->upDown==!y);
    }
    m.bytes[0x30000014]=7;
    REQUIRE(!lookoption::read(m));
    return true;
}
}

int main(){
    if(!table() || !twisting() || !arm() || !switching() || !drawn() || !body() || !thumbs() || !option()) return 1;
    std::puts("stick modes OK");
    return 0;
}
