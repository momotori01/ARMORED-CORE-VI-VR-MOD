// Standalone, CPU only. See pilot_cases.hpp for ignition, scan and purge index paths.
#include "pilot_cases.hpp"
#include "voice_panel.hpp"
#include "ally_button.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include <fstream>

namespace {
using namespace ac6;
#define REQUIRE(x) do { if(!(x)){std::fprintf(stderr,"pilot_motion:%d %s\n",__LINE__,#x);return false;} }while(0)

float distance(Vec a,Vec b){return Pilot::norm(minus(a,b));}
Vec unit(Vec v){return Pilot::unit(v,{});}

struct Track {
    Vec lastElbow{},lastRim{},lastAxis{};
    float gap{},jump{},twist{};
    int frames{};
    bool sample(const Pilot& p,const GlovePose& g,int side){
        const auto& arm=p.bone[3+side*5];
        float s=side?1.f:-1.f;
        Vec elbow=arm.at({s*.378035f,.283092f,-.084452f});
        Vec rim=arm.at({s*.550959f,.090154f,-.067180f});
        Vec wrist=arm.at({s*.586532f,.065954f,-.074236f});
        REQUIRE(finite(elbow) && finite(rim) && finite(wrist));
        REQUIRE(p.arms>=p.size && p.arms<=Pilot::armGive+.0001f);
        REQUIRE(std::abs(distance(elbow,wrist)-Pilot::forearm*p.arm(side))<.00002f);
        REQUIRE(dot(cross(arm.x,arm.y),arm.z)>.99f*p.size*p.size*p.size);
        Vec cuff=Pilot::cuff(g,side);
        if(g.actuator[3]) REQUIRE(distance(wrist,cuff)<.00002f);
        else gap=std::max(gap,distance(rim,cuff));
        Vec axis=unit(arm.z);
        if(frames++){
            jump=std::max({jump,distance(lastElbow,elbow),distance(lastRim,rim)});
            twist=std::max(twist,1-dot(lastAxis,axis));
        }
        lastElbow=elbow;lastRim=rim;lastAxis=axis;
        return true;
    }
    bool continuous() const {
        return frames>0 && gap<.014f && jump<.016f && twist<.02f;
    }
    bool report(const char* name) const {
        std::printf("%s: %d frames, free cuff %.2f mm, max step %.2f mm, axis cosine %.5f\n",
                     name,frames,1000*gap,1000*jump,1-twist);
        return continuous();
    }
};

// Optional snapshots for a local mesh review, in the same format as the shader palette.
std::ofstream output;
void capture(const char* name,const Pilot& p,const GlovePose& g,int side){
    if(!output.is_open()) return;
    output<<name<<' '<<side<<' '<<g.index<<' '<<g.grip;
    for(float x:g.actuator) output<<' '<<x;
    for(Vec v:{g.basis.right,g.basis.up,g.basis.forward,g.basis.position})
        output<<' '<<v.x<<' '<<v.y<<' '<<v.z;
    float rows[144];
    p.palette(rows);
    for(float x:rows) output<<' '<<x;
    output<<'\n';
}

bool levers(){
    Track traces[2];
    Pilot p;
    Pair pair{};
    GlovePose g[2]{};
    for(int n=-1;n<=360;++n){
        float t=n*.01745329252f;
        XrVector2f axis=n<0?XrVector2f{}:XrVector2f{std::sin(t),std::cos(t)};
        for(int i=0;i<2;++i){
            auto& h=g[i];
            h.visible=true;
            h.actuator={axis.x,axis.y,.5f+.5f*axis.x,0};
            h.onHandle(i,axis,n>=180);
            REQUIRE(h.basis.usable() && h.grip==1 && h.actuator[3]==(n>=180?2.f:1.f));
            REQUIRE(std::abs(h.index-(.691f+.05f*h.actuator[2]))<.00001f);
            // In the moving handle basis the palm must never slip or mirror incorrectly.
            auto off=minus(h.basis.position,leverPivot(i));
            Vec local{dot(off,h.basis.right),dot(off,h.basis.up),dot(off,h.basis.forward)};
            REQUIRE(distance(local,{i?.016f:-.016f,.162f,-.034f})<.00001f);
        }
        p.update(pair,g);
        for(int i=0;i<2;++i){
            if(n>=0) REQUIRE(traces[i].sample(p,g[i],i));
            if(n<0 || (n%45==0 && n<360)) capture(i?"right":"left",p,g[i],i);
        }
    }
    return traces[0].report("left stick") && traces[1].report("right stick");
}

bool purge(){
    using A=AuxSwitches;
    Pair pair{};
    pair.home=SeatTravel::rest;
    for(auto& eye:pair.eye) eye.cabin.position=plus(pair.home,{-.14f,0,.075f});
    GlovePose raw[2]{};
    raw[1].visible=true;
    raw[1].onHandle(1,{});
    auto& h=raw[0];
    h.visible=true;
    h.grip=.55f;
    h.index=.94f;
    h.basis.forward=unit({0,-.04f,1});
    h.basis.right=unit(cross({.65f,-.76f,0},h.basis.forward));
    h.basis.up=cross(h.basis.forward,h.basis.right);
    Vec pad=A::thumbtip(h,0);
    for(int k=A::LeftArm;k<A::Count;++k){
        Track track,held;
        Pilot p;
        A aux;
        int pulses=0;
        for(int n=0;n<=152;++n){
            float d=-.060f+.002f*std::min({n,36,152-n});
            h.basis.position=minus(plus(A::buttons[k],scale(A::push[k],d)),pad);
            GlovePose g[2]={raw[0],raw[1]};
            aux.update(g,.01f);
            if(aux.pulse!=A::None){
                REQUIRE(aux.pulse==k);
                ++pulses;
            }
            p.update(pair,g);
            REQUIRE(track.sample(p,g[0],0) && held.sample(p,g[1],1));
            if(n==0 || n==36) capture("thumb-purge",p,g[0],0);
        }
        REQUIRE(pulses==1 && track.report("thumb-purge") && held.continuous());
    }
    return true;
}

bool panel(bool thumb,bool dial,bool straight=false){
    VoicePanel radio;
    radio.volume=.50f;
    Pilot p;
    Pair pair{};
    // Reach around the lever. The index can flip the switch from the
    // outside. A curled index and thumb approach from the centre aisle.
    bool inside=dial || thumb;
    pair.home=SeatTravel::rest;
    for(auto& eye:pair.eye){
        eye.cabin.position=plus(pair.home,inside?Vec{.065f,0,.25f}:Vec{-.16f,0,.21f});
        eye.cabin.forward=unit(minus(radio.knob,plus(eyePoint,eye.cabin.position)));
        eye.cabin.right=unit(cross(eye.cabin.up,eye.cabin.forward));
        eye.cabin.up=cross(eye.cabin.forward,eye.cabin.right);
    }
    GlovePose g[2]{};
    g[1].visible=true;
    g[1].onHandle(1,{});
    auto& h=g[0];
    h.visible=true;
    h.grip=.55f;
    h.index=thumb?.94f:.15f;
    auto& b=h.basis;
    b.forward=unit(thumb?Vec{-.91f,-.06f,.41f}:
                   dial?Vec{-.654f,-.713f,.254f}:Vec{.405f,-.287f,.868f});
    Vec up=thumb?Vec{.22f,-.90f,.38f}:
           dial?Vec{.078f,.27f,.96f}:Vec{.673f,.736f,-.071f};
    if(straight){
        // Preserve the observed collision case, including the original
        // hand angle, so a future arm solver can be compared against it.
        b.forward=unit({-.87f,-.086f,.484f});
        up={.294f,-.88f,.373f};
    }
    b.right=unit(cross(up,b.forward));
    b.up=cross(b.forward,b.right);
    REQUIRE(b.usable());
    Vec offset=thumb?AuxSwitches::thumbtip(h,0):Ignition::fingertip(h,0);
    Track track,held;
    auto move=[&](Vec target){
        b.position=minus(target,offset);
        radio.update(g,.01f,true);
        p.update(pair,g);
        return track.sample(p,h,0) && held.sample(p,g[1],1);
    };
    const char* label=straight?"thumb-straight":thumb?(dial?"thumb-volume":"thumb-COM"):
                      (dial?"index-volume":"index-COM");
    // Begin at the right side of the knob: the circles go round it, the straight one 42 mm either way.
    Vec start=dial?plus(radio.knob,{.010f,0,0}):radio.tip();
    for(int n=30;n>=0;--n){
        REQUIRE(move(plus(start,scale(radio.out,n*.002f))));
        if(!straight && n && n%10==0) capture(label,p,h,0);
    }
    if(!straight) capture(label,p,h,0);
    Vec end=start;
    if(straight){
        const float volume=radio.volume;        // straight over it, that turns nothing
        for(int n=1;n<=21;++n) REQUIRE(move(plus(start,{n*.002f,0,0})));
        for(int n=20;n>=-21;--n) REQUIRE(move(end=plus(start,{n*.002f,0,0})));
        REQUIRE(radio.volume==volume);
        capture(label,p,h,0);
    }else if(dial){
        // Small circles, clockwise till it is as loud as it goes, and back to nothing (circle_turn.hpp).
        const auto at=[&](int n){return plus(radio.knob,plus(Vec{.010f*std::cos(n*.2f),0,0},scale(radio.up,-.010f*std::sin(n*.2f))));};
        int n=0;
        while(n<40) REQUIRE(move(at(++n)));
        REQUIRE(radio.volume==1);
        capture(label,p,h,0);
        while(n>0){
            REQUIRE(move(end=at(--n)));
            if(n%7==0 && n) capture(label,p,h,0);
        }
        REQUIRE(radio.volume==0);
        capture(label,p,h,0);
    }else{
        for(int n=1;n<=10;++n) REQUIRE(move(end=plus(start,scale(radio.up,n*.00216f))));
        REQUIRE(radio.enabled);
    }
    // Lift clear before returning towards the centre, away from the stick.
    for(int n=1;n<=30;++n){
        Vec lift=plus(end,scale(radio.out,n*.002f));
        if(dial && !straight && n>12) lift.x+=.0015f*(n-12);
        REQUIRE(move(lift));
        if((straight || n%5==0) && n!=30) capture(label,p,h,0);
    }
    capture(label,p,h,0);
    if(dial && !straight) REQUIRE(radio.volume==0);
    if(!dial){
        for(int n=29;n>=0;--n) REQUIRE(move(plus(end,scale(radio.out,n*.002f))));
        for(int n=1;n<=10;++n) REQUIRE(move(minus(end,scale(radio.up,n*.00216f))));
        REQUIRE(!radio.enabled);
    }
    return track.report(label) && held.continuous();
}

// From the stick to a switch behind it, 2 mm at a time: the forearm goes over the free stick instead of through it, and no step of
// the hand makes a large one of the elbow.
bool past(){
    const Vec caps[]={AllyButton::face,VoicePanel{}.tip(),PanelButtons::face(PanelButtons::System),PanelButtons::face(PanelButtons::Reboot),OptionPad::face(2),OptionPad::face(5),OptionPad::face(8)};
    float worst=0,least=9,sum=0;int ways=0;
    for(const Vec& cap:caps) for(const Vec& home:{SeatTravel::rest,Vec{0,.15f,.30f},Vec{0,-.15f,-.10f}}){
        const int i=cap.x>0?1:0;const float s=i?1.f:-1.f;
        GlovePose g[2]{};
        for(auto& h:g) h.visible=true;
        g[1-i].onHandle(1-i,{});
        auto& h=g[i];
        h.index=.15f;h.grip=.8f;
        auto& b=h.basis;
        b.forward=unit(minus(cap,plus(home,{s*.20f,.80f,-.25f})));
        b.right=unit(cross({0,1,0},b.forward));
        b.up=cross(b.forward,b.right);
        const Vec from=grips[i],way=minus(minus(cap,Ignition::fingertip(h,i)),from);
        Pair pair{};
        pair.home=home;
        for(auto& eye:pair.eye) eye.cabin.position=home;
        Pilot p;
        p.nativeHands=p.newStick=true;
        Vec last{};float clear=0;
        const int steps=int(Pilot::norm(way)/.002f)+1;
        for(int n=0;n<=steps;++n){
            b.position=plus(from,scale(way,float(n)/steps));
            p.update(pair,g);
            const Vec elbow=p.bone[3+i*5].at({s*.378035f,.283092f,-.084452f}),wrist=p.bone[3+i*5].at({s*.586532f,.065954f,-.074236f});
            REQUIRE(finite(elbow) && finite(wrist));
            if(n) worst=std::max(worst,distance(last,elbow));
            last=elbow;
            clear=9;
            for(int k=0;k<=20;++k) for(int m=0;m<=20;++m)
                clear=std::min(clear,distance(plus(elbow,scale(minus(wrist,elbow),k/20.f)),plus({s*.361f,.540f,.135f},scale({s*.014f,.170f,.015f},m/20.f))));
        }
        least=std::min(least,clear);sum+=clear;++ways;
    }
    std::printf("past the stick: %d ways, forearm %.0f mm from its middle, %.0f at least, max step of the elbow %.2f mm\n",ways,1000*sum/ways,1000*least,1000*worst);
    return worst<.016f;
}
}

static bool seatTurnAndRoll(){
    constexpr float deg=.01745329252f;
    for(int rate:{60,75,90,120}) for(int direction:{-1,1}){
        Pair view{};view.home=SeatTravel::rest;
        Pilot p{};p.nativeHands=true;
        GlovePose g[2]{};
        for(int i=0;i<2;++i){g[i].visible=true;g[i].onHandle(i,{});}
        auto turn=[&](float angle){
            view.time+=1000000000LL/rate;
            Vec gaze{std::sin(angle*deg),0,std::cos(angle*deg)};
            for(auto& eye:view.eye){
                eye.cabin.position=plus(view.home,scale(minus(gaze,{0,0,1}),.085f));
                eye.cabin.forward=gaze;
                eye.cabin.right=cross(eye.cabin.up,gaze);
            }
            p.update(view,g);
            return p.chestYaw/deg*direction;
        };
        float last=turn(0);
        Vec seat=p.bone[0].p;
        for(int step=0;step<=2*rate;++step){
            float angle=step*90.f/rate;
            float yaw=turn(angle*direction);
            REQUIRE(yaw>=last-.001f && yaw<26.01f && yaw-last<=107.f/rate);
            REQUIRE(distance(seat,p.bone[0].p)<.00001f);
            if(step==rate) REQUIRE(yaw>11 && yaw<17);
            for(int i=0;i<2;++i){
                const auto& arm=p.bone[3+5*i];
                REQUIRE(distance(arm.at(Pilot::wristBind(i)),Pilot::nativeWrist(g[i],i))<.00003f);
            }
            last=yaw;
        }
        REQUIRE(last>25 && p.bone[1].z.x*direction>.27f*p.size);
        for(int j=0;j<rate;++j) REQUIRE(turn((j%2?179:181)*direction)>25);
        REQUIRE(p.turnChest({0,1,0},view.time+1)*direction>25*deg);
        for(int j=0;j<rate;++j) last=turn(0);
        REQUIRE(std::abs(last)<.01f);
    }
    for(int i=0;i<2;++i){
        Pilot p{};p.nativeHands=true;
        const float sign=i?1.f:-1.f;
        Vec wrist=Pilot::wristBind(i),axis=Pilot::foreAxis(i),guide=unit(cross(axis,{0,0,1}));
        Vec elbow{sign*.378035f,.283092f,-.084452f};
        auto& arm=p.bone[3+5*i];
        arm=Pilot::segment(elbow,wrist,{sign*.24f,.47f,.12f},{sign*.31f,.74f,.24f},.95f);
        Vec k=unit(arm.direction(axis)),start=arm.at(elbow),end=arm.at(wrist);
        auto& h=p.fingers[16*i];
        for(int j=0;j<=410;++j){
            float a=sign*deg*(j<=205?j:410-j);
            auto spin=[&](Vec v){return Pilot::turned(v,scale(k,a));};
            h={spin(arm.x),spin(arm.y),spin(arm.z)};
            h.p=minus(end,h.direction(wrist));
            p.followRoll(i,true);
            REQUIRE(std::abs(p.sleeve[i]-a)<.0001f);
            auto c=p.turnedCuff(i);
            REQUIRE(distance(c.at(wrist),end)<.000002f && distance(c.at(elbow),start)<.000002f);
            REQUIRE(distance(c.direction(guide),h.direction(guide))<.00001f);
            REQUIRE(distance(start,arm.at(elbow))==0 && distance(end,arm.at(wrist))==0);
        }
        p.followRoll(i,false);
        REQUIRE(!p.trackedRoll[i] && p.sleeve[i]==0);
    }
    std::puts("Seated turns: both sides at 60/75/90/120 Hz, rear seam, grips and return. Both cuffs 0..205..0 deg OK.");
    return true;
}
int main(int argc,char** argv){
    if(argc==2){
        output.open(argv[1]);
        if(!output) return 2;
        output.precision(9);
    }
    // Three sizes of the pilot. The snapshots are of the first one only, and that is 190 cm: pilot_fabric.py lays the glove and the
    // sleeve around them as large as they were made.
    bool ok=true;
    for(int step:{6,bodysize::kFirst,0}){
        bodysize::step=step;
        std::printf("%d cm\n",bodysize::kCm[size_t(step)]);
        ok=seatTurnAndRoll() && pilotCases() && levers() && purge() && ok;
        for(bool thumb:{false,true}) for(bool dial:{false,true}) ok=panel(thumb,dial) && ok;
        ok=panel(true,true,true) && ok;
        ok=past() && ok;
        if(output.is_open()) break;
    }
    if(output.is_open()){output.close(); if(!output) return 2;}
    return ok?0:1;
}
