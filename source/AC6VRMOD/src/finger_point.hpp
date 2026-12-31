#pragma once
// A free hand in front of a panel points unless a finger is sensed on the trigger. The other three bend (BACKLOG 142, 227,
// chapter 5 of the design). A hand on a controller has them closed or open as it holds that, and a finger that lies on the trigger is
// bent; at a panel it is the one switch that counts. It comes within 10 cm of a switch and goes 13 cm from it.
#include "ally_button.hpp"
#include "deck_pick.hpp"
#include "grip_pick.hpp"
#include "master_lever.hpp"
#include "display_switch.hpp"
#include "stick_keys.hpp"
#include "switch_near.hpp"

namespace ac6 {
struct FingerPoint {
    static constexpr float in=.10f,out=.13f;    // the fingertip from the nearest switch
    static constexpr float straight=.15f,bent=.85f,time=.05f;
    static constexpr float soon=.05f,quick=.02f;        // this near to the button it has to be straight in time
    static constexpr float thumbs=.010f;    // the thumb is so much nearer to what it works than the finger is to anything
    static constexpr float deep=.045f;      // a real finger that pushes goes so far behind the button
    static constexpr float lifts=.06f;      // so long off its trigger it goes out: a finger that hovers right over that is felt on and off
    // The fingertip arcs to 30% curl on capacitive contact. The same pose
    // supplies the switch pad and the visual without synthesizing a trigger pull.
    static constexpr float relaxed=GlovePose::resting;
    // BACKLOG 237: the finger that lies on its trigger works everything in the cabin with its tip where that is seen. So near a switch it keeps the
    // shape in which it has come there. The sensor lets go of a finger for up to .17 s while the hand moves, once for .41, and has one for up to
    // .09 s that hovers over it (12-31, 00:17): each time the tip went 35 mm to the side. And who pushes a panel presses the trigger a little as well, which bent the finger
    // until it was none that points: from .107 on nothing could be pushed. Now a light pull bends nothing there, a firm one closes the hand as ever.
    static constexpr float keeps=.25f,catches=.12f;     // seconds: that long off the trigger, or on it, near a switch, before the finger goes out or bends. Off it twice as long right at one
    static constexpr float light=DeskKeys::lightly,firm=.80f;   // of the trigger
    static constexpr float bends=.08f;                  // seconds from the one shape to the other, near a switch. What a light pull has bent comes back in `quick`
    float bend[2]{-1,-1};                               // the forefinger of a bare hand, as the switches have it; -1: there is none
    bool on[2]{};
    float amount[2]{};
    float free_[2]{1,1};                    // seconds since that hand has let go of what it had
    CameBy reach[2];
    bool loose[2]{};                        // it has its stick on the glove, and closes round nothing else: Cockpit::track, before update()
    float off[2]{lifts,lifts};               // no delay on the first sample if the trigger is clear
    bool lets[2]{};                         // a clear trigger has been observed (controller diagnostics)
    // 227b: MimikakiTest FingerCurve. On Index the capacitive channel
    // reports fingers resting against the controller well before a squeeze.
    // Never use these display values to grab a stick or to operate a button.
    static float ease(float a,float b,float x){
        const float t=std::clamp((x-a)/(b-a),0.f,1.f);
        return t*t*(3-2*t);
    }
    static float squeeze(const HandInput& h){
        if(!h.force) return straight+(1-straight)*ease(.05f,.95f,h.pressure);
        const float force=ease(.10f,.70f,h.pressure);
        const float contact=std::clamp(h.fingers>0?h.fingers:0.f,0.f,1.f);
        // A missing/incomplete capacitive sample must not prevent a fist.
        const float wrapped=straight+(.55f-straight)*std::max(contact,ease(0,.10f,h.pressure));
        return wrapped+(1-wrapped)*force;
    }
    float visual[2]{-1,-1};
    float raised[2]{},clearTime[2]{};
    // After all physical controls and HandStop. The caller keeps the thumb
    // factor separately so the pilot and separate gloves use the same pose.
    float draw(int i,GlovePose& g,const HandInput& h,bool free,float dt){
        if(!free || !g.visible || !h.tracked || g.actuator[3]!=0 || g.grip>1){
            visual[i]=-1;
            raised[i]=clearTime[i]=0;
            return 0;
        }
        const float target=squeeze(h);
        if(visual[i]<0) visual[i]=target;
        else visual[i]+=(target-visual[i])*(1-std::exp(-30*std::clamp(dt,0.f,.1f)));
        if(std::abs(target-visual[i])<.001f) visual[i]=target;
        const float wrap=ease(.55f,1.f,visual[i]);
        const float clear=ease(.04f,.10f,atThumb(g,i));
        // The trigger sensor distinguishes a pointing fist from a closed one.
        // At light contact follow the reference's 30% index rest. A firm
        // squeeze can finish the fist without firing the weapon.
        if(off[i]<lifts){
            // Keep a fist in free space. A closed grip must not hide the
            // curled trigger finger behind the knuckles when pushing a key.
            const float nearKey=SwitchNear::of(Ignition::fingertip(g,i));
            const float least=std::min(relaxed,g.index);
            g.index=std::max(g.index,least+(1-least)*wrap*(1-ease(0,1,nearKey)));
        }
        g.grip=std::max(visual[i],straight+(bent-straight)*amount[i]);
        // A thumb moving from a face button to the pad crosses an unsensed
        // gap. Require a continuous release, then ease up independently of
        // the trigger. Keep the calibrated tip at the rocker / radio.
        const float step=std::clamp(dt,0.f,.1f);
        clearTime[i]=h.thumb==0?std::min(lifts,clearTime[i]+step):0.f;
        const float up=clearTime[i]>=lifts?1.f:0.f;
        raised[i]+=(up-raised[i])*(1-std::exp(-step/.070f));
        if(std::abs(up-raised[i])<.001f) raised[i]=up;
        return clear*((1-raised[i])*ease(.24f,1.f,g.grip)-raised[i]);
    }
    bool gloves{};                          // the gloves alone are drawn, not the hands of the pilot's body: Cockpit::track, before update()
    // A finger that lies on the trigger is bent, and is seen so (BACKLOG 170). A controller that does not feel it leaves it as it was.
    bool rests(int i,const HandInput& h,float dt){
        if(h.touch<0){off[i]=lifts;return false;}
        off[i]=h.touch>0?0.f:std::min(lifts,off[i]+std::clamp(dt,0.f,.1f));
        lets[i]|=off[i]>=lifts;
        return off[i]<lifts;
    }
    // The same before anything looks at the hands, once for each pair of pictures: what the sensor of the trigger says, without its flicker near a switch. `holds`: the
    // hand has a lever, `pushes`: its finger is on something, and keeps its shape as long as that lasts.
    float steady(int i,const HandInput& h,const XrPosef& anchor,const DeckSlide& decks,bool holds,bool pushing_,float dt){
        pushing[i]=pushing_;
        GlovePose g;
        g.update(h,anchor);
        const bool knew=std::exchange(known[i],g.visible && h.touch>=0),lies=h.touch>0;
        if(!known[i]){other[i]=0;return h.touch;}
        const float step=std::clamp(dt,0.f,.1f);
        if(!knew) rest[i]=lies;
        other[i]=rest[i]==lies?0.f:other[i]+step;
        if(!holds) g.basis.position.x-=decks.at(Ignition::fingertip(g,i));
        const float by=holds?0.f:at(g,i);
        const bool near_=by>0;
        if(rest[i]!=lies && !(near_ && pushing_) && other[i]>=(near_?lies?catches:keeps*(1+by):lies?0.f:lifts)){rest[i]=lies;other[i]=0;}
        off[i]=rest[i]?0.f:lifts;
        return rest[i]?1.f:0.f;
    }
    // How near the forefinger is to anything that a finger works, straight or bent, 0..1 (SwitchNear).
    static float at(GlovePose g,int i){
        g.index=straight;
        const float out_=SwitchNear::of(Ignition::fingertip(g,i));
        g.index=relaxed;
        return std::max(out_,SwitchNear::of(Ignition::fingertip(g,i)));
    }
    // What a closed hand works with its thumb: the rockers of the purge, VOL, and the ends of COM and of the lever of the whole volume,
    // wherever these stand. Not SENS: the finger does there what the thumb does, and L ARM and R ARM beside it are to be hit by it.
    static float atThumb(const GlovePose& g,int side){return toThumbs(AuxSwitches::thumbtip(g,side));}
    static float toThumbs(Vec tip){
        float d=1e3f;
        const auto near_=[&](Vec v){v=minus(tip,v);d=std::min(d,std::sqrt(dot(v,v)));};
        for(int k=AuxSwitches::LeftArm;k<AuxSwitches::Count;++k) near_(AuxSwitches::buttons[k]);
        near_(VoicePanel::knob);
        for(const PushSpot& s:DisplaySwitch::spots) near_(s.face);
        const auto lever=[&](Vec socket,float high,float far_){
            for(const float to:{-high,0.f,high}) near_(plus(socket,plus(scale(VoicePanel::out,far_),scale(VoicePanel::up,to))));
        };
        lever(VoicePanel::socket,.0108f,.03435f);
        lever(MasterLever::socket,MasterLever::length*std::sin(MasterLever::lean),MasterLever::length*std::cos(MasterLever::lean));
        return d;
    }
    // The hand round a stick (`grip` above 1) lies otherwise to its controller than a free one, and so its forefinger, that is as straight as
    // that of a free hand, does not end where Ignition::fingertip has it: 2 cm beside, and a little further on. There it pushes. The closed
    // glove is another hand than that of the body (`gloves`). In metres of the cabin, of a finger that is out by `part`.
    static Vec further(const GlovePose& g,int side,float part,bool gloves=false){
        if(g.grip<=1) return {};
        const float s=part*bodysize::scale();
        const Vec by=gloves?Vec{-.01950f,-.00843f,.00865f}:Vec{-.00751f,-.01791f,.01351f};
        return plus(scale(g.basis.right,(side?1.f:-1.f)*by.x*s),plus(scale(g.basis.up,by.y*s),scale(g.basis.forward,by.z*s)));
    }
    // Would the finger go through the face of a switch by nothing but going out? Not then, for a hand that has let go of a lever beside it, or
    // that has come with its thumb, would push that without a move of its own. Drawn back so far that it ends in front of it, it goes out.
    static constexpr float before=.004f,about=.008f;
    static bool pushes(const GlovePose& g,int i,const DeckSlide& decks,bool gloves=false,float to=straight){
        constexpr int steps=32;     // it goes out in a bow of up to 12 cm
        std::array<Vec,steps+1> way;
        GlovePose out_=g;
        // The hand is here in the metres of the stock cabin already, by the deck that its finger is over now. Where the finger goes to, that is
        // another one, or none.
        const Vec now=Ignition::fingertip(g,i);
        float slid=0;           // each round leaves up to .83 of what is missing, with a deck all the way in
        size_t counts=0;        // from here on it is a finger that points (Ignition::point)
        for(int k=0;k<40;++k) slid=decks.at(plus(now,{slid,0,0}));
        for(int k=0;k<=steps;++k){
            out_.index=g.index+(to-g.index)*float(k)/steps;
            const Vec tip=plus(plus(Ignition::fingertip(out_,i),further(g,i,float(k)/steps,gloves)),{slid,0,0});
            way[size_t(k)]=minus(tip,{decks.at(tip),0,0});
            if(out_.index>.45f) counts=size_t(k)+1;
        }
        if(leans(way) || meets(way,counts)) return true;
        // No picture shows all of that way: at first the finger goes a fifth or a half of it at once (update), and what is between two
        // pictures counts as straight. From 72 pictures a second to 144, with both of its times.
        for(const float part:{.13f,.16f,.20f,.25f,.30f,.35f,.43f,.50f}){
            std::array<Vec,steps+1> seen;
            seen[0]=way[0];
            size_t n=1,from=counts?1:0;
            float left=1;
            for(int k=0;k<steps && n<seen.size();++n){
                left*=1-part;
                k=int(std::lround(steps*(1-left)));
                seen[n]=way[size_t(k)];
                if(size_t(k)<counts) from=n+1;
            }
            if(meets(std::span(seen).first(n),from)) return true;
        }
        return false;
    }
    // counts: from there on it is a finger that points.
    static bool meets(std::span<const Vec> way,size_t counts){
        const auto any=[&](std::span<const PushSpot> spots){
            for(const auto& s:spots){
                Vec was=s.in(way[0]);
                if(was.z>=0) continue;
                for(size_t k=1;k<way.size();++k){
                    const Vec q=s.in(way[k]);
                    if(q.z>=-before && (s.beside(q)<about || (was.z<-before && s.beside(was)<about))) return true;
                    was=q;
                }
            }
            return false;
        };
        for(int k=0;k<PanelButtons::Count;++k) if(any(PanelButtons::spot(k))) return true;
        // The rockers of ARM TRACE, whichever end stands out: that is not known here.
        for(unsigned k=0;k<2;++k) for(const float end:{-.0185f,.0185f}){
            const PushSpot s[]{{int(k),plus(armtrace::Panel::pivot(k),plus(scale(VoicePanel::up,end),scale(VoicePanel::out,armtrace::Panel::high))),
                                scale(VoicePanel::out,-1),.0134f,.0134f,.0140f,.0140f}};
            if(any(s)) return true;
        }
        // Its judge sees it from where it points, or has seen it before that.
        if(sweeps(way,true) || sweeps(way,false) || sweeps(way.subspan(std::min(counts,way.size())),false)) return true;
        return any(Ignition::spots) || any(AuxSwitches::spots) || any(OptionPad::spots()) || any(DisplaySwitch::spots) || any(AllyButton::spots);
    }
    // The levers of the small panel, COM and that of the whole volume, wherever they stand. What LeverFlick makes of a finger hangs on where
    // the pictures happen to show it, so here it is asked whether any two or three places of the way would do: near the end of the lever, and
    // later so far along; or from one side of it to the other in one picture, and later past its end. `gap`: between two places of the way.
    static bool leans(std::span<const Vec> way){
        constexpr float gap=.0035f,reach=LeverFlick::near_+.5f*gap,beside=LeverFlick::wide+.001f;
        const auto lever=[&](Vec foot,float high,float far_,bool up,bool down){
            std::array<Vec,64> p;       // beside it, above its end, out from its foot
            const size_t n=std::min(way.size(),p.size());
            for(size_t k=0;k<n;++k){const Vec d=minus(way[k],foot);p[k]={d.x,dot(d,VoicePanel::up)-high,dot(d,VoicePanel::out)};}
            const auto later=[&](size_t from,float y,float by){
                for(size_t k=from;k<n;++k) if((up && p[k].y-y>=by) || (down && y-p[k].y>=by)) return true;
                return false;
            };
            for(size_t a=0;a+1<n;++a){
                const Vec end{p[a].x,p[a].y,p[a].z-far_};
                if(dot(end,end)<reach*reach && later(a+1,p[a].y,LeverFlick::drag-gap)) return true;
                for(size_t b=a+1;b<n && b<=a+1+(n-a)/2;++b){
                    if((p[a].y<0)==(p[b].y<0)) continue;
                    const Vec q=plus(p[a],scale(minus(p[b],p[a]),p[a].y/(p[a].y-p[b].y)));
                    if(std::abs(q.x)>beside || q.z<-LeverFlick::behind || q.z>far_+LeverFlick::proud) continue;
                    for(size_t c=b;c<n;++c) if(p[a].y<0?up && p[c].y>=LeverFlick::goes-gap:down && p[c].y<=gap-LeverFlick::goes) return true;
                }
            }
            return false;
        };
        for(const bool on:{false,true}) if(lever(VoicePanel::socket,on?.0108f:-.0108f,.03435f,!on,on)) return true;
        for(const int to:{-1,0,1}){
            const float lean=MasterLever::lean*float(to);
            if(lever(MasterLever::socket,MasterLever::length*std::sin(lean),MasterLever::length*std::cos(lean),to<1,to>-1)) return true;
        }
        return false;
    }
    // And what a finger takes along that goes across it: the wheel of ARM TRACE; its own judge says so. from: as if the finger had come there
    // from in front of it. VOL has it as soon as it is on the knob.
    static bool sweeps(std::span<const Vec> way,bool from){
        if(way.empty()) return false;
        const Vec first=plus(way[0],scale(VoicePanel::out,.06f));
        armtrace::TraceDial wheel;
        if(from) wheel.step(0,first);
        for(const Vec v:way) if(wheel.step(0,v)) return true;
        const auto knob=[](Vec v){v=minus(v,VoicePanel::knob);return dot(v,v)<.019f*.019f;};
        return !knob(way[0]) && std::ranges::any_of(way,knob);
    }
    // After GlovePose::close. free: the hand holds nothing. takes: closed, it would take a lever. A hand over a side deck is in the metres of
    // the stock cabin here (deck_slide.hpp). mount: its stick stands there, to be taken; false for a hand that has it on the glove and is to
    // keep it. Such a hand has its thumb on the hat (`grip` above 1): its forefinger alone works the cabin (BACKLOG 160).
    // Felt on its trigger that finger does not go out, and one that comes back to it is bent at once (BACKLOG 170).
    void update(int i,GlovePose& g,const HandInput& h,const Stands& stands,bool free,bool takes,float dt,const DeckSlide& decks={},bool mount=true){
        free_[i]=free?std::min(1.f,free_[i]+std::clamp(dt,0.f,.1f)):0.f;
        const bool rested=rests(i,h,dt);
        // An arm that the AC's own follows has its finger as the trigger has it. The switch that this finger is on begins that and ends it: it does not leap on there.
        const float had=std::max(std::exchange(bend[i],-1.f),std::exchange(led[i],-1.f));
        g.both=false;
        if(!free && g.visible && g.actuator[3]==0){
            if(h.touch>0){shape(i,g,had,ease(0,1,at(g,i)),dt,decks);bend[i]=-1;}
            led[i]=g.index;
        }
        if(!free || !g.visible || g.actuator[3]!=0){on[i]=false;amount[i]=0;return;}
        const XrPosef& anchor=stands.seen;
        const Vec p=h.inSeat(anchor),byStick=stands.hand(h,i,decks.off[i]),off=minus(byStick,plus(grips[i],{decks.off[i],0,0}));
        const float toStick=std::sqrt(dot(off,off));
        const auto from=[&](Vec v){v=minus(p,v);return std::sqrt(dot(v,v));};
        float finger=1e3f;        // as the tape measures it, however the hand lies
        const float d=GripPick::atSwitch(h,i,anchor,0,decks,&finger);
        // Only the local panel hand. Do not change raw HandInput, restart
        // samples, trigger output, or the separate geometry of a held grip.
        if(rested){
            reach[i].step(h,d<out,stands);
            on[i]=false;
            amount[i]=0;
            if(g.grip<=1){
                // Far from everything the finger goes with the trigger. Near a switch a light pull is none.
                const float pull=std::clamp((g.index-straight)/(1-straight),0.f,1.f),near_=ease(0,1,at(g,i));
                g.index=relaxed;
                g.index+=(1-relaxed)*pull*(1-near_*(1-ease(light,firm,h.trigger)));
                shape(i,g,had,near_,dt,decks);
                g.both=!pushing[i];     // its thumb works the levers of the small panel as that of a closed hand does
            }
            return;
        }
        // On its way to a stick or to the lever of the seat the hand is to take hold: what it is nearer to counts. So it is with a closed
        // one that comes with its thumb.
        const bool was=on[i];
        const float thumb=g.index>.45f && g.grip<=1?atThumb(g,i):1e3f;
        if(thumb<1){GlovePose open=g;open.index=std::min(open.index,.35f);finger=std::min(finger,toThumbs(Ignition::fingertip(open,i)));}
        on[i]=!takes && d<(was?out:in) && (!mount || d<toStick) && d<from(SeatHome::nearest(p)) &&
              !(thumb<(was?finger-thumbs:finger+thumbs) && !(amount[i]>.95f && finger<deep));
        // A bare hand is straight anyway with its trigger let go, whatever stands beside it. One that has its stick on the glove is so only
        // from here: near a switch it goes out as well where a lever or the seat is nearer than that, as long as it does not close round it.
        if(g.grip>1 && loose[i]){
            finger=std::min(finger,GripPick::atDesk(h,i,anchor,decks)+GripPick::first);
            on[i]=finger<(was?out:in) && (!mount || finger<from(plus(grips[i],{decks.off[i],0,0})));
        }
        // The keys before the right stick: every hand passes them that goes there. Only for one that has come for them (stick_keys.hpp).
        if(!on[i] && !takes && free_[i]>=StickKeys::after){
            GlovePose open=g;
            open.index=straight;
            const Vec tip=Ignition::fingertip(open,i);
            on[i]=StickKeys::meant(tip,i?byStick:p,decks.off[1],was);
            if(on[i]) finger=std::min(finger,StickKeys::to(tip));
        }
        // A resting finger has already returned above.
        // The forefinger of a hand with its stick on it is on the trigger, and no switch that the cabin carries past takes it away from there.
        if(const bool own=reach[i].step(h,on[i] || d<out,stands);!own && g.grip>1) on[i]=false;
        if(on[i] && !was && g.index>straight && pushes(g,i,decks,gloves)) on[i]=false;
        amount[i]+=((on[i]?1.f:0.f)-amount[i])*(1-std::exp(-std::clamp(dt,0.f,.1f)/(on[i] && finger<soon?quick:time)));
        if(amount[i]<.002f) amount[i]=0;
        g.basis.position=plus(g.basis.position,further(g,i,amount[i],gloves));      // until GlovePose::onGlove
        g.index+=(std::min(g.index,straight)-g.index)*amount[i];
        if(g.grip<=1){
            g.grip+=(bent-g.grip)*amount[i];
            if(h.touch>=0) shape(i,g,had,ease(0,1,at(g,i)),dt,decks);
        }
    }
private:
    bool rest[2]{},known[2]{},pushing[2]{};
    float led[2]{-1,-1};
    float other[2]{};                       // seconds that the sensor has said something else than `rest`
    // From the one shape to the other near a switch: not in one picture, not on a button, and never so that the finger pushes something by that alone.
    void shape(int i,GlovePose& g,float had,float near_,float dt,const DeckSlide& decks){
        if(had>=0 && near_>0 && std::abs(g.index-had)>1e-4f){
            const float to=g.index,most=near_*std::clamp(dt,0.f,.1f)/(to<had && to>=relaxed?quick:bends)*(relaxed-straight)+(1-near_);
            g.index=had;
            if(!pushing[i] && !pushes(g,i,decks,false,to)) g.index+=std::clamp(to-had,-most,most);
        }
        bend[i]=g.index;
    }
};
}
