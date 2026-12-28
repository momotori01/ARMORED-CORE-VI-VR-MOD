// Hands that do everything at once: close and open at any moment, half way too, wander off, leave the cameras' sight, go to
// sleep, send nonsense, while buttons are held and pictures come late. Millions of samples from a fixed seed, and after each
// of them what a pilot counts on, said here without the code's own words. CPU only.
#include "arm_trace_controls.hpp"
#include "switch_pulse.hpp"
#include <cstdio>
#include <limits>
#include <random>

namespace {
using namespace ac6;
constexpr float pulled=float(XINPUT_GAMEPAD_TRIGGER_THRESHOLD)/255.f;

struct Chance {
    std::mt19937 bits;
    explicit Chance(unsigned seed):bits(seed){}
    float part(){return float(bits()>>8)/16777216.f;}               // [0,1)
    float among(float a,float b){return a+(b-a)*part();}
    bool once(float in){return part()*in<1;}                        // about every `in`th time
    int of(int n){return int(bits()%unsigned(n));}
};
enum Key {Trigger,Shoulder,Second,Click,Keys};
// What the pilot does with one hand, and what is asked of the MOD for it.
struct Side {
    Vec at{},go{};
    float yaw{},face{};
    float squeeze{},want{};
    float feels{},wish{};           // how far the fingers are felt closed, on a controller that feels them
    float gone{},asleep{},out{};
    Buttons finger{};
    // The rules' own memory.
    bool opened=true,on{};          // the hand was open since it last closed; the stick is held
    long since=-1;                  // the first good sample on the stick, below 0 = none
    long began[Keys]{-1,-1,-1,-1};  // the sample a press began with, below 0 = not pressed
    bool raw[Keys]{};
    XrVector2f last{};              // the stick when the hand was last seen
};
struct Count {long samples{},taken{},far_{},resting{},fired[Keys]{},unseen{},faded{},nonsense{},late{},traced{};} count;

int failures=0;
bool fail(int line,const char* what,unsigned seed,long n,int i){
    if(++failures<=8) std::fprintf(stderr,"grip_storm:%d %s (seed %u, sample %ld, hand %d)\n",line,what,seed,n,i);
    return false;
}
#define RULE(x) do { if(!(x)) return fail(__LINE__,#x,seed,n,i); }while(0)

bool storm(unsigned seed,bool force,bool toggle,bool twist,long samples){
    Chance c(seed);
    Pair pair{};
    pair.panel={{0,0,0,1},{.3f,1.2f,-1.7f}};
    HandInput raw[2]{};
    Buttons b[2]{};
    Levers levers{};
    levers.toggle=toggle;
    levers.select(false,twist);
    armtrace::HandGate gate[2];
    SwitchPulse port;
    AuxSwitches aux{};
    Ignition ignition{};
    Side s[2];
    s[1].opened=!twist;            // the choice of a setting asks for a new grip
    ULONGLONG t=1000;
    unsigned trace=0;
    long calm=0;                   // the last sample after a long gap, or of ARM TRACE
    bool wild=true;
    const float on=force?.10f:.75f,off=force?.05f:.35f;
    const bool fingers=force && (seed-1)/8%2;   // every other flight with a force
    XINPUT_GAMEPAD out{},early{};

    // One sample, the picture of it, and every rule.
    auto sample=[&](long n,float dt)->bool {
        t+=ULONGLONG(dt*1000);
        const bool late=dt>=.09f;
        if(late){calm=n;++count.late;}
        bool latched[2],good[2],held[2];
        for(int i=0;i<2;++i){
            auto& h=raw[i];auto& m=s[i];
            latched[i]=levers.side[i].latched;
            const bool silent=m.asleep>0,seen=!silent && !(m.gone>0);
            b[i]=m.finger;
            h={};
            m.out=seen?0:m.out+dt;
            if(!silent && (seen || latched[i] || trace)){
                h.pressure=m.squeeze;h.force=force;
                if(fingers) h.fingers=m.feels;
                h.tracked=h.oriented=seen;
                h.unseen=seen?0:std::max(.001f,m.out);
                if(seen){
                    h.position=plus(pair.panel.position,Camera{}.fromXR(minus(plus(grips[i],m.at),eyePoint)));
                    h.position.z+=2;
                    h.rotation={0,-std::sin(m.yaw/2),0,std::cos(m.yaw/2)};
                }
                h.trigger=b[i].trigger;
            }else b[i]={};
            if(wild && c.once(3000)){
                const float junk[]{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-3.f,7.f};
                const float x=junk[c.of(4)];
                ++count.nonsense;
                switch(c.of(5)){
                case 0: h.pressure=x;break;
                case 1: h.position.y=std::isfinite(x)?x*1e30f:x;break;
                case 2: h.rotation.w=x;break;
                case 3: h.trigger=b[i].trigger=x;break;
                default: b[i].stick.x=x;b[i].stickValid=c.once(2);
                }
            }
        }
        port.observe(raw,b,levers,pair.panel,t,aux,ignition);
        XINPUT_STATE between{};
        port.read(between,t+1,true);
        early=between.Gamepad;
        if(trace) levers.clear(); else levers.update(raw,pair);
        Buttons use[2]{b[0],b[1]};
        for(int i=0;i<2;++i) gate[i].filter(use[i],raw[i],levers.side[i].latched,trace!=0);
        const auto p=armtrace::pad(trace,levers,use);
        port.publish(&p,t+2+unsigned(c.of(6)),true,{},trace);
        XINPUT_STATE now{};
        port.read(now,t+8,true);
        out=now.Gamepad;
        ++count.samples;
        if(trace){calm=n;++count.traced;}

        for(int i=0;i<2;++i){
            const auto& h=raw[i];auto& m=s[i];const auto& v=levers.side[i];
            const auto q=h.rotation;
            held[i]=v.latched;
            const bool number=h.pressure>=0 && h.pressure<=1 && finite(h.position);
            const bool answers=number && (h.tracked || h.unseen>0);
            const bool upright=std::abs(q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w-1)<.001f;
            good[i]=answers && upright && h.trigger>=0 && h.trigger<=1;
            const Vec away=minus(h.tracked && number?h.inSeat(pair.panel):grips[i],grips[i]);
            const float far2=dot(away,away);
            const bool shut=h.pressure>=on,open=h.pressure<=off;
            // Off the controller: where the fingers are felt it is they that say so, and a force that ends is a hand that rests.
            const bool off_=open && (toggle || !(h.fingers>.25f));

            // Taking hold and letting go.
            if(trace){RULE(!held[i]);m.opened=false;}
            else if(!answers || (!h.tracked && !latched[i])){RULE(!held[i]);m.opened=false;}
            else{
                if(open) m.opened=true;
                const bool squeezed=shut && m.opened;
                if(!toggle && off_) RULE(!held[i]);
                if(held[i] && !latched[i]) RULE(h.tracked && squeezed && far2<.0226f);
                if(!latched[i] && h.tracked && squeezed && far2<.0224f) RULE(held[i]);
                if(toggle && latched[i] && squeezed) RULE(!held[i]);
                // However far the hand goes: only opening it lets go, on toggle only the next squeeze (BACKLOG 137).
                if(latched[i] && (toggle?!squeezed:!open)) RULE(held[i]);
                count.far_+=held[i] && h.tracked && far2>.1445f;
                count.resting+=!toggle && held[i] && open;
                if(squeezed) m.opened=false;
                if(held[i] && !latched[i]) ++count.taken;
            }
            // Where the stick stands.
            const auto a=v.axis;
            RULE(std::abs(a.x)<=1.0001f && std::abs(a.y)<=1.0001f);
            if(!held[i]) RULE(!a.x && !a.y);
            else if(h.tracked) m.last=a;
            else{
                const float keep=i?.5f:4.f,size=std::hypot(a.x,a.y),was=std::hypot(m.last.x,m.last.y);
                ++count.unseen;
                if(h.unseen<=keep) RULE(a.x==m.last.x && a.y==m.last.y);
                else if(h.unseen>=keep+.2501f){RULE(!size);count.faded+=was>0;}
                else RULE(size<=was && a.x*m.last.x>=0 && a.y*m.last.y>=0);
            }
            if(!trace && !held[i]){
                if(i) RULE(!out.sThumbRX && !out.sThumbRY); else RULE(!out.sThumbLX && !out.sThumbLY);
            }
            // The buttons. A press counts if it began on the stick, and then it does count, until the finger or the hand opens.
            const bool known[Keys]{true,b[i].secondaryValid,b[i].primaryValid,b[i].clickValid};
            const bool pressed[Keys]{h.trigger>pulled && h.trigger<=1,b[i].secondaryValid && b[i].secondary,
                                     b[i].primaryValid && b[i].primary,b[i].clickValid && b[i].click};
            for(int k=0;k<Keys;++k){
                if(!known[k]){m.began[k]=0;m.raw[k]=true;continue;}    // not seen up: no new press after it
                if(!pressed[k]) m.began[k]=-1; else if(!m.raw[k]) m.began[k]=n;
                m.raw[k]=pressed[k];
            }
            if(!(good[i] && held[i])) m.since=-1; else if(m.since<0) m.since=n;
            const WORD shoulder=i?XINPUT_GAMEPAD_RIGHT_SHOULDER:XINPUT_GAMEPAD_LEFT_SHOULDER,
                       second=i?XINPUT_GAMEPAD_A:XINPUT_GAMEPAD_X,click=i?XINPUT_GAMEPAD_RIGHT_THUMB:XINPUT_GAMEPAD_LEFT_THUMB;
            const bool fired[Keys]{(i?out.bRightTrigger:out.bLeftTrigger)>XINPUT_GAMEPAD_TRIGGER_THRESHOLD,(out.wButtons&shoulder)!=0,
                                   (out.wButtons&second)!=0,(out.wButtons&click)!=0};
            if(trace) RULE(!fired[Trigger] && !fired[Shoulder]);
            else for(int k=0;k<Keys;++k){
                if(fired[k]) RULE(pressed[k] && m.since>=0 && (k<=Shoulder?m.began[k]>m.since:m.began[k]>=m.since));
                if(pressed[k] && m.since>=0 && m.began[k]>m.since && m.began[k]>calm+1 && n>calm+1) RULE(fired[k]);
                count.fired[k]+=fired[k];
            }
            // Between the sample and its picture: a weapon let go is let go already.
            if((i?early.bRightTrigger:early.bLeftTrigger)>XINPUT_GAMEPAD_TRIGGER_THRESHOLD) RULE(pressed[Trigger] && answers && (toggle || !off_));
            if(early.wButtons&shoulder) RULE(pressed[Shoulder] && answers && (toggle || !off_));
            // Never a purge.
            for(const auto& pad:{out,early}) if(pad.wButtons&XINPUT_GAMEPAD_DPAD_LEFT)
                RULE(!(pad.wButtons&(XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER)) && !pad.bLeftTrigger && !pad.bRightTrigger);
        }
        return true;
    };

    long n=1;
    for(;n<=samples;++n){
        const float dt=c.once(2000)?c.among(.1f,.4f):c.among(.008f,.03f);
        for(int i=0;i<2;++i){
            auto& m=s[i];
            if(c.once(60)){
                const float to[]{0,0,off*.9f,off*1.2f,on*.95f,on*1.02f,1,1};
                m.want=to[c.of(8)];
                if(c.once(2)) m.squeeze=m.want;     // a snap, or a slow hand
            }
            m.squeeze+=std::clamp(m.want-m.squeeze,-dt*6,dt*6);
            // The fingers do as they like: they are felt on a hand that is open, and not on one that squeezes.
            if(fingers){
                if(c.once(60)) m.wish=c.once(3)?0.f:c.once(2)?1.f:c.part();
                m.feels+=std::clamp(m.wish-m.feels,-dt*6,dt*6);
            }
            if(c.once(90)){
                const float r=c.once(12)?.5f:c.once(4)?.2f:.09f;
                m.go=c.once(4)?Vec{}:Vec{c.among(-r,r),c.among(-r,r)*.5f,c.among(-r,r)};
            }
            if(c.once(70)) m.face=c.once(3)?0.f:c.among(-.6f,.6f);
            m.yaw+=(m.face-m.yaw)*std::min(1.f,dt*c.among(0,20));
            m.at=plus(m.at,scale(minus(m.go,m.at),std::min(1.f,dt*c.among(0,20))));
            m.gone-=dt;m.asleep-=dt;
            if(!(m.gone>0) && c.once(250)) m.gone=c.once(3)?.02f:c.once(2)?c.among(.1f,.9f):c.among(.5f,6);
            if(!(m.asleep>0) && c.once(2500)) m.asleep=c.among(.02f,2);
            auto& k=m.finger;
            const float finger[]{0,.05f,.3f,1};
            if(c.once(25)) k.trigger=finger[c.of(4)];
            if(c.once(25)) k.primary=!k.primary;
            if(c.once(25)) k.secondary=!k.secondary;
            if(c.once(60)) k.click=!k.click;
            if(c.once(40)) k.stick=c.once(2)?XrVector2f{}:XrVector2f{c.among(-1,1),c.among(-1,1)};
            k.secondaryValid=!c.once(1500);
            if(!k.secondaryValid) k.secondary=false;
        }
        if(c.once(4000)) trace=trace?0:armtrace::both;
        if(!sample(n,dt)) return false;
    }
    // Whatever happened: a hand that is seen, opens and closes on its stick has it, and the weapon fires.
    trace=0;wild=false;
    for(auto& m:s){m.gone=m.asleep=m.yaw=m.squeeze=m.feels=0;m.at={};m.finger={};}
    for(int k=0;k<3;++k) if(!sample(n++,.011f)) return false;
    if(toggle && (levers.side[0].latched || levers.side[1].latched)){
        for(int i=0;i<2;++i) if(levers.side[i].latched) s[i].squeeze=1;
        if(!sample(n++,.011f)) return false;
        for(auto& m:s) m.squeeze=0;
        if(!sample(n++,.011f)) return false;
    }
    for(auto& m:s) m.squeeze=1;
    for(int k=0;k<2;++k) if(!sample(n++,.011f)) return false;
    for(int turn=0;turn<2;++turn){
        for(auto& m:s){m.finger.trigger=1;m.finger.primary=m.finger.secondary=true;}
        if(!sample(n++,.011f)) return false;
        const int i=0;
        constexpr WORD all=XINPUT_GAMEPAD_LEFT_SHOULDER|XINPUT_GAMEPAD_RIGHT_SHOULDER|XINPUT_GAMEPAD_X|XINPUT_GAMEPAD_A;
        RULE(out.bLeftTrigger==255 && out.bRightTrigger==255 && (out.wButtons&all)==all);
        for(auto& m:s) m.finger={};
        if(!sample(n++,.011f)) return false;
        RULE(!out.wButtons && !out.bLeftTrigger && !out.bRightTrigger);
    }
    return true;
}
}

int main(int argc,char** argv){
    const int flights=argc>1?std::atoi(argv[1]):60;
    bool ok=true;
    for(int k=0;k<flights;++k) for(int way=0;way<8;++way) ok=storm(1+unsigned(k*8+way),way&1,way&2,way&4,4000) && ok;
    std::printf("samples %ld, sticks taken %ld, held from more than 38 cm away %ld, by resting fingers %ld, unseen on a stick %ld (gone back to the middle %ld), nonsense %ld, late %ld, traced %ld\n"
                "samples with a weapon %ld, shoulder %ld, quick boost or jump %ld, stick pressed in %ld\n",count.samples,count.taken,count.far_,count.resting,count.unseen,
                count.faded,count.nonsense,count.late,count.traced,count.fired[0],count.fired[1],count.fired[2],count.fired[3]);
    // A storm that never holds a stick proves nothing.
    ok=ok && count.taken>flights*40 && count.far_>flights*100 && count.resting>flights*100 && count.unseen>flights*400 && count.faded>flights*20 && count.nonsense>flights*5;
    for(long k:count.fired) ok=ok && k>flights*300;
    std::puts(ok?"grip storm OK":"grip storm FAILED");
    return ok?0:1;
}
