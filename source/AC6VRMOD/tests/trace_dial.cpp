// BACKLOG 121: the ribbed wheel beside the rockers of ARM TRACE. Drawn down it puts both on, drawn up both off, once for each touch and
// whatever they were. A hand that crosses it, grazes it or pokes at it does nothing, and the rockers beside it stay what they are.
//   trace_dial cockpit.ac6mesh [strokes]     prints what it has counted; 0 = all good
#include "arm_trace_controls.hpp"
#include "switch_feel.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
using namespace ac6;
namespace {
using armtrace::TraceDial;
using Panel=armtrace::Panel;
#define CHECK(expr) do {if(!(expr)){std::fprintf(stderr,"trace_dial:%d %s\n",__LINE__,#expr);std::exit(1);}} while(false)
constexpr float mm=.001f;
struct Dice {
    std::mt19937 g;
    float in(float a,float b){return std::uniform_real_distribution<float>(a,b)(g);}
    int of(int n){return int(std::uniform_int_distribution<int>(0,n-1)(g));}
};
// A place from the axis of the wheel: across, up the panel, out of it. Millimetres.
Vec at(float x,float y,float z){return plus(TraceDial::axis,plus({x*mm,0,0},plus(scale(VoicePanel::up,y*mm),scale(VoicePanel::out,z*mm))));}
GlovePose hand(Vec tip,int side,Vec turn,float index=.15f){
    GlovePose g;
    g.visible=true;
    g.index=index;
    g.grip=.9f;
    for(Vec* v:{&g.basis.right,&g.basis.up,&g.basis.forward}){
        *v=turned(*v,{0,0,1},turn.z);
        *v=turned(*v,{1,0,0},turn.x);
        *v=turned(*v,{0,1,0},turn.y);
    }
    g.basis.position=minus(tip,Ignition::fingertip(g,side));
    return g;
}
struct Run {
    Panel panel;
    int changes{},ribs{},last=-1;
    unsigned arms=3;
    // The fingertip goes along these places; the other hand is away.
    void go(std::initializer_list<Vec> places,int side,float speed,float rate,Vec turn={},float index=.15f){
        const float step=speed/rate;
        const Vec* from=places.begin();
        frame(*from,side,rate,turn,index);
        float left=step;
        for(const Vec* to=from+1;to!=places.end();from=to++){
            const Vec way=minus(*to,*from);
            const float length=std::sqrt(dot(way,way));
            float gone=0;
            while(length-gone>left){gone+=left;left=step;frame(plus(*from,scale(way,gone/length)),side,rate,turn,index);}
            left-=length-gone;
        }
        frame(*(places.end()-1),side,rate,turn,index);
    }
    void frame(Vec tip,int side,float rate,Vec turn,float index){
        GlovePose both[2]{};
        both[side]=hand(tip,side,turn,index);
        const unsigned was=panel.mask();
        panel.update(both,1/rate,true);
        panel.limit(arms);
        if(panel.mask()!=was){++changes;last=panel.by;}
        CHECK((panel.mask()!=was)==(panel.by>=0) || arms!=3);
        ribs+=panel.dial.rattled[side];
        CHECK(std::abs(panel.dial.angle())<=.5f*TraceDial::rib+1e-5f);
    }
    // Puts the rockers to this, as a finger does.
    void set(unsigned mask){
        for(int k=0;k<2;++k) if((panel.mask()^mask)>>k&1){
            const Vec to=panel.tip(unsigned(k));
            go({plus(to,scale(VoicePanel::out,.05f)),plus(to,scale(VoicePanel::out,-.01f)),plus(to,scale(VoicePanel::out,.05f))},1,.4f,90);
        }
        CHECK(panel.mask()==mask);
        panel.reset(true);
        changes=ribs=0;
        last=-1;
    }
};
constexpr float rates[]={45,60,72,75,80,90,120};

void geometry(const char* path){
    struct Vertex {Vec pos,normal;float u,v,part;};
    std::ifstream in(path,std::ios::binary);
    std::vector<char> raw{std::istreambuf_iterator<char>(in),{}};
    CHECK(raw.size()>12);
    unsigned count;
    std::memcpy(&count,raw.data()+8,4);
    std::vector<Vertex> mesh(count);
    CHECK(raw.size()>=12+count*sizeof(Vertex));
    std::memcpy(mesh.data(),raw.data()+12,count*sizeof(Vertex));
    int seen=0;
    float reach=0;
    for(unsigned i=0;i<count;++i){
        const Vec d=minus(mesh[i].pos,TraceDial::axis);
        const float y=dot(d,VoicePanel::up),z=dot(d,VoicePanel::out),r=std::sqrt(y*y+z*z);
        const bool wheel=i>=22419*3 && i<22561*3;
        // What the vertex shader turns: the ribs of this wheel, and nothing else of the cabin.
        const bool turns=mesh[i].part==0 && std::abs(d.x)<.0082f && r>.0284f && r<.0312f && z>.0100f && std::abs(std::atan2(y,z))<1.0123f;
        CHECK(!turns || wheel);
        if(!wheel) continue;
        CHECK(std::abs(d.x)<=TraceDial::half+.0001f);
        seen+=turns;
        reach=std::max(reach,r);
        // One rib is as the next.
        if(turns && r>.0300f && std::abs(std::atan2(y,z))<.90f){
            bool same=false;
            const float a=std::atan2(y,z)+TraceDial::rib,want=std::atan2(y,z)>.7f?a-2*TraceDial::rib:a;
            for(unsigned k=22419*3;k<22561*3 && !same;++k){
                const Vec e=minus(mesh[k].pos,TraceDial::axis);
                const float b=dot(e,VoicePanel::up),c=dot(e,VoicePanel::out);
                same=std::abs(std::atan2(b,c)-want)<.012f && std::abs(std::sqrt(b*b+c*c)-r)<.0003f;
            }
            CHECK(same);
        }
    }
    CHECK(seen>150 && std::abs(reach-TraceDial::radius)<.0002f);
    std::printf("wheel: %d corners turn, %.1f mm\n",seen,reach*1000);
}

// As a hand in the air does it: it comes from in front, lands anywhere on it, draws, goes in deeper on the way and lifts off.
void strokes(int number){
    Dice d{std::mt19937(121)};
    Run r;
    int missed=0,wrong=0,twice=0,hands=0,by[3][2]{};     // up to 1 m/s; faster with 72 pictures or more; faster with fewer
    for(int n=0;n<number;++n){
        const unsigned was=unsigned(d.of(4));
        const bool down=d.of(2);
        const int side=d.of(2);
        const float s=down?-1.f:1.f,speed=d.in(.05f,2.f),length=d.in(18,42),x=d.in(-10,10);
        const float rate=rates[d.of(7)],land=-s*d.in(0,16),top=std::sqrt(30.6f*30.6f-land*land),deep=d.in(0,22);
        r.set(was);
        r.go({at(x+d.in(-15,15),land-s*d.in(0,14),top+d.in(35,80)),at(x,land,top),at(x+d.in(-.3f,.3f)*length,land+s*length,top-deep),
              at(x+d.in(-20,20),land+s*(length+d.in(0,25)),top+60)},side,speed,rate,{d.in(-.6f,.6f),d.in(-.6f,.6f),d.in(-.6f,.6f)});
        const unsigned want=down?3u:0u;
        const int bin=speed<=1?0:rate>=72?1:2;
        ++by[bin][0];
        if(r.panel.mask()!=want){r.panel.mask()==was?++missed:++wrong;++by[bin][1];}
        twice+=r.changes>1;
        hands+=r.changes && r.last!=side;
        CHECK(was!=want || r.changes==0);
    }
    std::printf("%d strokes, .05 to 2 m/s: %d missed, %d wrong, %d twice, %d by the other hand\n",number,missed,wrong,twice,hands);
    std::printf("  missed up to 1 m/s: %d of %d; 1 to 2 m/s with 72 to 120 pictures: %d of %d, with 45 and 60: %d of %d\n",by[0][1],by[0][0],by[1][1],by[1][0],by[2][1],by[2][0]);
    // At 2 m/s and 45 pictures a finger goes 44 mm from one to the next: there it is not always seen on the wheel.
    CHECK(!wrong && !twice && !hands && !by[0][1] && by[1][1]*500<=by[1][0] && by[2][1]*15<=by[2][0]);
}

void others(int number){
    Dice d{std::mt19937(1210)};
    Run r;
    int moved[6]{};
    for(int n=0;n<number;++n){
        const unsigned was=unsigned(d.of(4));
        const int side=d.of(2),what=n%6;
        const float speed=d.in(.05f,2.f),rate=rates[d.of(7)],s=d.of(2)?1.f:-1.f;
        const Vec turn{d.in(-.6f,.6f),d.in(-.6f,.6f),d.in(-.6f,.6f)};
        r.set(was);
        if(what==0){        // across it, on the way to a rocker or back, at any height; the rockers begin at the right
            const float h=d.in(12,35),y=d.in(-20,20);
            if(n%12) r.go({at(-60,y+d.in(-15,15),h),at(-20,y,h),at(12,y+d.in(-6,6),h),at(12,y,h+60)},side,speed,rate,turn);
            else{               // laid on it from in front, and off sideways at a slant
                const float over=d.in(20,30),down=s*d.in(8,.9f*over),top=std::sqrt(30.6f*30.6f-25);
                r.go({at(-15,-s*5,top+50),at(-12,-s*5,top),at(-12+over,-s*5+down,top),at(-12+over,-s*5+down,top+60)},side,speed,rate,turn);
            }
        }else if(what==1){  // along the panel over it, up or down
            const float h=d.in(12,35.4f),x=d.in(-10,10);
            r.go({at(x,-s*90,h),at(x+d.in(-10,10),s*90,h),at(x,s*90,h+60)},side,speed,rate,turn);
        }else if(what==2){  // poked at it as at a button: a centimetre beside, up to 27 degrees askew, centimetres past it, and out again
            const float x=d.in(-10,10),y=d.in(-16,16),top=std::sqrt(30.6f*30.6f-y*y),deep=d.in(4,70),a=d.in(0,6.28f),off=std::min(18.f,.5f*deep);
            const Vec in=at(x+off*std::cos(a),y+off*std::sin(a),top-deep);
            r.go({at(x,y,top+50),at(x,y,top),in,at(x,y,top+50)},side,speed,rate,turn);
        }else if(what==3){  // grazed
            const float x=d.in(-10,10),y=d.in(-10,10),top=std::sqrt(30.6f*30.6f-y*y),way=d.in(2,8);
            r.go({at(x,y,top+40),at(x,y,top),at(x,y+s*way,top),at(x,y+s*way,top+40)},side,speed,rate,turn);
        }else if(what==4){  // a fist, or a hand with the finger at the trigger
            r.go({at(0,s*15,70),at(0,s*15,28),at(0,-s*20,26),at(0,-s*20,70)},side,speed,rate,turn,.95f);
        }else{              // beside it, down to the panel and along its flank
            const float x=d.in(-60,-19);
            r.go({at(x,s*25,60),at(x,s*25,14),at(x,-s*25,8),at(x,-s*25,60)},side,speed,rate,turn);
        }
        if(r.changes){
            if(!moved[what]) std::printf("  first of %d: n=%d speed=%.2f rate=%.0f from %u to %u\n",what,n,speed,rate,was,r.panel.mask());
            ++moved[what];
        }
    }
    std::printf("%d others: across %d, along %d, poked %d, grazed %d, fist %d, beside %d\n",number,moved[0],moved[1],moved[2],moved[3],moved[4],moved[5]);
    for(int m:moved) CHECK(!m);
}

// The rockers as before: each on its own, and none of these pushes turns the wheel.
void rockers(int number){
    Dice d{std::mt19937(27)};
    Run r;
    int bad=0;
    for(int n=0;n<number;++n){
        const unsigned was=unsigned(d.of(4)),k=unsigned(d.of(2));
        r.set(was);
        const Vec to=r.panel.tip(k),side{d.in(-9,9)*mm,0,0};
        const float y=d.in(-9,9)*mm;
        const Vec on=plus(plus(to,side),scale(VoicePanel::up,y));
        const float deep=d.in(10,60),speed=d.in(.1f,2.f),rate=rates[d.of(7)];
        const int side_=d.of(2);
        const Vec front=plus(on,scale(VoicePanel::out,.06f)),end=plus(on,scale(VoicePanel::out,-deep*mm));
        r.go({front,end},side_,speed,rate);
        for(int i=0;i<int(.04f*rate);++i) r.frame(end,side_,rate,{},.15f);     // no hand turns round in no time
        r.go({end,front},side_,speed,rate);
        if(r.panel.mask()!=(was^(1u<<k)) || r.changes!=1 || r.ribs){
            if(++bad<=6) std::printf("  k=%u was=%u now=%u changes=%d ribs=%d beside=%.1f,%.1f deep=%.0f speed=%.2f rate=%.0f\n",k,was,r.panel.mask(),r.changes,r.ribs,side.x*1000,y*1000,deep,speed,rate);
        }
    }
    std::printf("%d pushes of the rockers: %d bad\n",number,bad);
    CHECK(!bad);
}

void rules(){
    Run r;
    const auto draw=[&](float s,int side=1){r.go({at(0,-s*8,70),at(0,-s*8,29),at(0,s*20,24),at(0,s*20,70)},side,.3f,90);};
    // One on, the other off: both go where it is drawn.
    for(unsigned was=0;was<4;++was) for(float s:{-1.f,1.f}){
        r.set(was);
        draw(s,int(was&1));
        CHECK(r.panel.mask()==(s<0?3u:0u) && r.changes==(was!=(s<0?3u:0u)));
        CHECK(r.panel.red(0)==(s<0) && r.panel.red(1)==(s<0));
        // The end that is pushed in is the one it is drawn to: what stands out is the other.
        CHECK(dot(minus(r.panel.tip(0),Panel::pivot(0)),VoicePanel::up)*s<0);
        const int once=r.changes;
        draw(s);
        CHECK(r.changes==once);
        CHECK(r.ribs>=8 && r.ribs<=20);
    }
    // One touch does one thing: back and forth without lifting it stays with the first.
    r.set(0);
    r.go({at(0,8,70),at(0,8,29),at(0,-12,28),at(0,14,26),at(0,-14,28),at(0,0,70)},1,.3f,90);
    CHECK(r.panel.mask()==3 && r.changes==1);
    // Slowly, with stops, and with a finger that trembles.
    r.set(0);
    {
        Dice d{std::mt19937(5)};
        for(int k=0;k<40;++k) r.frame(at(d.in(-.6f,.6f),10+d.in(-1.2f,1.2f),70-float(k)),1,90,{},.15f);
        for(int k=0;k<400;++k) r.frame(at(d.in(-.6f,.6f),10+d.in(-1.2f,1.2f),29),1,90,{},.15f);
        CHECK(!r.changes && r.ribs<=1);
        for(int k=0;k<400;++k) r.frame(at(d.in(-.6f,.6f),10-float(k)*.035f+d.in(-1.2f,1.2f),29),1,90,{},.15f);
        CHECK(r.panel.mask()==3 && r.changes==1);
    }
    // An arm that cannot follow gets no switch; with neither there is nothing to tell a hand.
    for(unsigned arms:{0u,1u,2u}){
        r.set(0);
        r.arms=arms;
        draw(-1);
        CHECK(r.panel.mask()==arms);
        draw(1);
        CHECK(!r.panel.mask());
        r.arms=3;
    }
    // A finger that slides over to the rocker on its way, and in deep enough to push it, still has only the wheel.
    r.set(0);
    r.go({at(11,0,70),at(11,0,30),at(14,-4,26),at(15,-5,17),at(15,-26,17),at(15,-26,70)},1,.2f,90);
    CHECK(r.panel.mask()==3 && r.changes==1);
    // Two hands on it: the first has it. And a hand that is lost on it has to come again.
    r.set(0);
    {
        const auto two=[&](Vec a,Vec b){GlovePose both[2]{hand(a,0,{}),hand(b,1,{})};r.panel.update(both,1/90.f,true);};
        for(int k=0;k<=40;++k) two(at(-6,8,70-float(k)),at(6,-8,80-float(k)));
        for(int k=0;k<=12;++k) two(at(-6,8-float(k),29),at(6,float(k)-8,29));
        CHECK(r.panel.mask()==3 && !r.panel.dial.on(1));
        r.set(0);
        for(int k=0;k<=41;++k) r.frame(at(0,8,70-float(k)),1,90,{},.15f);
        CHECK(r.panel.dial.on(1));
        GlovePose none[2]{};
        r.panel.update(none,1/90.f,true);
        CHECK(!r.panel.dial.on(1));
        for(int k=0;k<=20;++k) r.frame(at(0,8-float(k),29),1,90,{},.15f);
        CHECK(!r.panel.mask());
    }
    // Where ARM TRACE cannot be used the wheel is dead, and a stroke that began there does not go on.
    r.set(0);
    {
        for(int k=0;k<=70;++k){
            GlovePose both[2]{{},hand(k<=41?at(0,8,70-float(k)):at(0,8-float(k-41),29),1,{})};
            r.panel.update(both,1/90.f,k>50);
            CHECK(!r.panel.mask() && !r.panel.dial.rattled[1]);
        }
    }
    r.panel.reset();
    CHECK(!r.panel.mask());
}

// What the hand feels: ribs weakly and not too fast, and the click of the rockers over them.
void feel(){
    SwitchFeel f;
    Run r;
    r.set(0);
    int ribs=0,clicks=0,loud=0;
    unsigned heard=0;
    std::int64_t now=1'000'000'000,before=0;
    for(int k=0;k<=75;++k){
        now+=11'111'111;
        f.begin(now);
        const unsigned was=r.panel.mask();
        GlovePose both[2]{{},hand(k<=41?at(0,8,70-float(k)):at(0,8-.8f*float(k-41),29),1,{})};
        r.panel.update(both,1/90.f,true);
        if(r.panel.dial.rattled[1]) f.rattle(1,TraceDial::top());
        if(r.panel.mask()!=was) f.press(r.panel.by,Panel::pivot(0));
        CHECK(!f.out[0].ms && f.click[0].serial==0);
        if(f.click[1].serial==heard) continue;
        heard=f.click[1].serial;
        if(f.click[1].faint){
            ++ribs;
            CHECK(f.out[1].strength==SwitchFeel::rib.strength && f.out[1].ms==SwitchFeel::rib.ms && now-before>=SwitchFeel::gap);
            before=now;
        }else{
            ++clicks;
            loud=k;
            CHECK(f.out[1].strength==SwitchFeel::push.strength && f.out[1].ms==SwitchFeel::push.ms);
        }
    }
    CHECK(clicks==1 && ribs>=2 && ribs<=9);
    CHECK(SwitchFeel::rib.strength<SwitchFeel::notch.strength);
    std::printf("feel: %d ribs, the click after %.0f mm\n",ribs,.8f*float(loud-41));
    CHECK(.8f*float(loud-41)>=9.9f && .8f*float(loud-41)<=11.7f);
}
}
int main(int argc,char** argv){
    const int number=argc>2?std::atoi(argv[2]):12000;
    CHECK(argc>1);
    geometry(argv[1]);
    rules();
    feel();
    strokes(number);
    others(number);
    rockers(number/2);
    std::puts("trace_dial ok");
}
