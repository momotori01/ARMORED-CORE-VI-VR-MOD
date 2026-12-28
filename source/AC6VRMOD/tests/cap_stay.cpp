// BACKLOG 142: a fast finger is out of a button in the picture after it clicked, and nobody sees a cap go in for 13 ms. What springs back
// is drawn at its stop for fingerfeel::stays at least, on every panel, and the click of its way up comes with it. The push itself stays
// what it was: one, at once, and the next one counts as soon as the finger has been out.
#define main fingerPushMain
#include "finger_push.cpp"
#undef main
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"cap_stay line %d: %s (%s, %d pictures a second)\n",__LINE__,#x,who.c_str(),hz);std::exit(1);}}while(0)
namespace {
std::string who;
int hz=75;
// How far in it is drawn: what the shader is given.
float drawn(const Cabin& c,const Control& w){
    switch(w.kind){
    case Start: return c.ignition.travel[Ignition::Starter];
    case Access: case Auto: case Desk:{
        const int p=int(c.aux.packed()),k=w.kind==Desk?AuxSwitches::DeskAccess+w.n:w.kind==Auto?AuxSwitches::Tag:AuxSwitches::Detach;
        float in=0;
        if((p&7)==1) for(int at:{3,11}) if((p>>at&7)==k) in=std::max(in,float(p>>at>>3&31)/31.f);
        return in;
    }
    case Override: return c.ally.travel;
    case Mute: return c.buttons.travel[PanelButtons::Mute];
    case System: return c.buttons.travel[PanelButtons::System];
    case Reboot: return c.buttons.travel[PanelButtons::Reboot];
    case Nine:{const unsigned p=unsigned(c.nine.packed(true));return int(p>>9&15)==w.n+1?float(p>>13&255)/255.f:0.f;}
    default: return c.ignition.travel[w.kind==Tab?w.n:w.kind==Key?Ignition::Arm+w.n:Ignition::BattLeft+w.n];
    }
}
}
int main(){
    for(int rate:{45,60,72,75,80,90,120,144}) for(const Control& w:all()){
        if(w.kind==Trace || w.kind==Com) continue;                  // they stay where they are put
        const bool asleep=w.kind==Tab || w.kind==Key || w.kind==Toggle; // these stay up, but not without current
        hz=rate;
        const float dt=1.f/float(rate);
        for(int side:{0,1}){
            Cabin c;
            c.ready(w);
            who=Cabin::label(size_t(Cabin::index(w.kind,w.n)));
            if(asleep) c.ignition.asleep=255;
            Aim a;
            if(asleep) a={Ignition::buttons[w.kind==Tab?w.n:w.kind==Key?Ignition::Arm+w.n:Ignition::BattLeft+w.n],Ignition::push[w.kind==Tab?w.n:w.kind==Key?Ignition::Arm+w.n:Ignition::BattLeft+w.n]};
            else{Dice d{std::mt19937(1)};a=aim(c,w,d);}
            if(w.kind==Toggle) a.push={0,-1,0};
            GlovePose hands[2];
            int clicks=0;
            const auto at=[&](float depth){
                hands[side]=hand(plus(a.face,scale(a.push,depth)),side,{});
                const auto was=c.count;
                c.frame(hands,dt);
                clicks+=c.count!=was || (asleep && c.ignition.worked[side]>=0);
            };
            const float stop=asleep?.92f:1.f;
            const float near_=w.kind==Desk && w.n==2?-.019f:-.012f;     // REPAIR KIT: from further above
            for(int round=1;round<=3;++round){
                at(-.045f);at(near_);
                CHECK(drawn(c,w)==0 && clicks==round-1);
                at(.012f);                                          // in, and in the next picture it is out again
                if(w.kind==Desk && w.n==2){                         // REPAIR KIT clicks when the finger turns back
                    CHECK(clicks==round-1 && drawn(c,w)>.2f && drawn(c,w)<.5f);
                    at(-.030f);
                }
                CHECK(clicks==round && drawn(c,w)>=stop-.003f);
                float seen=0;
                int pictures=0;
                for(;pictures<60;++pictures){
                    at(-.030f);
                    seen+=dt;
                    CHECK(clicks==round);
                    if(drawn(c,w)==0) break;
                    CHECK(drawn(c,w)>=stop-.003f);                  // it does not creep up: at its stop, then up
                }
                CHECK(seen>=fingerfeel::stays-1e-4f && seen<fingerfeel::stays+dt+1e-4f);
            }
            // Again at once: no push is lost because the cap is still shown down.
            at(near_);at(.012f);at(near_);at(.012f);at(near_);
            CHECK(clicks==5);
            // Held for longer than that, it comes up with the finger as ever.
            at(-.030f);
            for(int n=0;n<rate/4;++n) at(-.030f);
            CHECK(drawn(c,w)==0);
            at(near_);
            for(int n=0;n<rate/4;++n) at(.012f);
            CHECK(clicks==6 && drawn(c,w)>=stop-.003f);
            at(-.030f);
            CHECK(drawn(c,w)==0 && clicks==6);
            // A pause or a lost hand leaves nothing behind.
            at(near_);at(.012f);
            c.ignition.release();c.aux.reset();c.ally.release();c.buttons.release();c.nine.release();
            CHECK(drawn(c,w)==0);
        }
    }
    // The click of the way up: with the cap, once.
    for(int rate:{45,60,72,75,80,90,120,144}) for(int down=1;down<=rate/3;++down){
        hz=rate;who="the click of its way up";
        const float dt=1.f/float(rate);
        const Vec face{.1f,.2f,.3f};
        CapUp up;
        CHECK(!up.step(false,false,{},dt));
        for(int n=0;n<down;++n) CHECK(!up.step(true,true,face,dt));
        float since=float(down-1)*dt;
        int heard=0;
        float when=0;
        for(int n=0;n<rate;++n){
            since+=dt;
            if(up.step(false,false,{},dt)){++heard;when=since;CHECK(up.at.x==face.x && up.at.z==face.z);}
        }
        CHECK(heard==1);
        CHECK(when>=std::max(fingerfeel::stays,float(down)*dt)-1e-4f && when<std::max(fingerfeel::stays,float(down)*dt)+dt+1e-4f);
        // A finger that only rests on it, not deep enough: nothing.
        for(int n=0;n<9;++n) CHECK(!up.step(true,false,face,dt));
        for(int n=0;n<9;++n) CHECK(!up.step(false,false,{},dt));
        // Down, and at once down on the next: the first is not heard any more, the second once.
        CHECK(!up.step(true,true,face,dt) && !up.step(false,false,{},dt) && !up.step(true,true,{1,1,1},dt));
        heard=0;
        for(int n=0;n<rate;++n) if(up.step(false,false,{},dt)){++heard;CHECK(up.at.x==1);}
        CHECK(heard==1);
    }
    std::puts("cap_stay OK");
}
