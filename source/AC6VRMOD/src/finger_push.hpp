#pragma once
// How a finger works the switches and buttons of the cabin (docs/switch_touch.md, BACKLOG 105). There is nothing that stops a real
// hand: it goes at the panel as fast as at any other, ends centimetres behind it, and is a centimetre beside what it meant. So the way of
// the fingertip counts, from the last picture to this one: where it goes through the plane of a face from the outside, that button
// is the one, however fast, however far it goes on, whatever way the hand is held. What lies beside belongs to the neighbour.
// The fingertip is that of the real hand, but no further on than the drawn one can follow (HandStop::held, BACKLOG 128): a finger that is
// seen off a button does not push it.
// Under PITCH LOCK the cabin leans past a hand that keeps still (cabin_sway.hpp). A panel that comes at a finger takes that along, as a real one would: it brings it
// to just before the face and no further, however far behind that the real hand is then. From there on the finger pushes by its own way.
#include "controls.hpp"
#include "finger_feel.hpp"
#include <array>
#include <bitset>
#include <span>
#include <utility>

namespace ac6 {
struct PushSpot {
    static constexpr float seam=fingerfeel::seam,round=fingerfeel::round;
    int key{};                          // which control
    Vec face{},push{};                  // the middle of its face, seat metres; the way in, length 1, nothing of it sideways
    // So far beside the middle a finger is on it: what is drawn of it, and the pad of the fingertip (seam). Beside a neighbour up to the
    // middle between the two. `high` towards up().
    float left{},right{},low{},high{};
    bool flick{};                       // a second way to work it, not into its face: a toggle pushed over
    float rise=fingerfeel::rise;        // so far in front of it the finger has to be again before it can push
    float back{};                       // drawn back so far it comes up; 0 = as chosen (fingerfeel::now)
    bool stands{};                      // clear of the panel, as a toggle does: beside it there is air, not the inside of a panel
    constexpr bool open() const {return flick || stands;}
    constexpr Vec up() const {return {0,push.z,-push.y};}
    // x to the right, y towards up(), z how far behind the face
    Vec in(Vec p) const {
        const Vec d=minus(p,face);
        return {d.x,dot(d,up()),dot(d,push)};
    }
    float beside(Vec at) const {return std::max({-left-at.x,at.x-right,-low-at.y,at.y-high});}
};
// What a finger is on, for the hand that is drawn: its tip belongs on `face`, which moves with the cap.
struct FingerTouch {
    bool on{};
    Vec face{},push{};
    float depth{};      // how far the real fingertip is behind the face as it stands untouched
};

// What is seen of a cap. A fast finger has clicked it and is gone again 13 ms later: it stays at its stop for a moment (fingerfeel::stays).
struct CapStay {
    float left{};
    bool on() const {return left>0;}
    // Once per stereo pair. How far it is in, 0..1: as the finger has it -> as it is drawn.
    float see(float part,bool clicked,float dt){
        left=clicked?fingerfeel::stays:std::max(0.f,left-dt);
        return on()?1.f:part;
    }
};
// When a button is heard coming up: when it is seen to (CapStay). For each hand, once per stereo pair.
struct CapUp {
    Vec at{};                   // where, when step() says so
    // touches: a finger is on something; down: it has clicked it, and it springs back; there: its face.
    bool step(bool touches,bool down,Vec there,float dt){
        const bool stays=stay.see(0,down && !was,dt)>0;
        was=down;
        if(down){under=true;at=there;return false;}
        if(touches || stays) return false;
        return std::exchange(under,false);
    }
private:
    CapStay stay;
    bool under{},was{};
};

class PushFinger {
public:
    static constexpr float fires=fingerfeel::fires,off=fingerfeel::off,slip=fingerfeel::slip,early=fingerfeel::early;
    static constexpr float jump=.12f;       // further between two pictures no finger goes: 5 m/s at 45 pictures
    static constexpr float nears=fingerfeel::nears;
    int over=-1;        // the spot in front of which, or on which, the finger is
    bool on{},held{};   // it touches it; it has pushed it, and is still there
    bool began{},fired{};   // the same two in the update in which they come
    float depth{},stray{};  // behind the face; beside its own place
    int close=-1;       // the spot that it is at, in front or behind, however it has come there
    Vec aside{};        // so far the drawn finger goes sideways to the middle of the cap: 9 mm at most
    static constexpr float away=.15f;       // off its side behind the panel: so far from it, it is no longer the same push
    static constexpr float brings=.006f;    // so near before its face a panel that comes at the finger brings it: a finger that trembles pushes nothing from there
    static constexpr float carries=.030f;   // and only one that is no further beside the button
    void gone(){*this=PushFinger{};}
    // Once per stereo pair with the real fingertip; none = no finger that points. `sway`: of a cabin that leans.
    void step(const std::optional<Vec>& tip,std::span<const PushSpot> spots,const CabinSway& sway={}){
        began=fired=false;
        aside={};
        if(!tip || !finite(*tip)){gone();return;}
        const Vec p=*tip;
        const Vec by=sway.at(p),gap=minus(minus(p,last),by);
        const bool way=seen && dot(gap,gap)<jump*jump;
        if(seen && !way) gone();            // it has not come here by itself
        // How far each of them has taken the finger along. From there, its own way since the last picture: only that goes through a face.
        if(way) for(size_t i=0;i<spots.size();++i) if(sway.moves || taken[i]>0){
            // One that has gone away sideways has left the finger where that is: behind its face, and it has not come there through this.
            if(taken[i]>0 && spots[i].beside(spots[i].in(p))>carries) through[i]=false;
            taken[i]=along(spots[i],p,by,taken[i]);
        }
        const auto at_=[&](size_t i){Vec v=spots[i].in(p);v.z-=taken[i];return v;};
        const auto was_=[&](size_t i){Vec v=spots[i].in(plus(last,by));v.z-=taken[i];return v;};
        stray=0;
        if(inside>=0){
            // Pushed, and slid off sideways behind the panel: it is still that push until the finger is out again.
            const auto& s=spots[size_t(inside)];
            const Vec d=minus(p,s.face);
            const float z=dot(d,s.push)-taken[size_t(inside)];
            if(z<=-off || dot(d,d)>away*away){inside=-1;flicked=true;from=p;}
        }
        close=-1;
        if(held){
            const auto& s=spots[size_t(over)];
            const Vec at=at_(size_t(over));
            stray=std::max(0.f,s.beside(at));
            depth=at.z;
            close=over;
            deepest=std::max(deepest,at.z);
            const bool up=deepest-at.z>=(s.back>0?s.back:fingerfeel::now().back);
            if(at.z<=-off || past(s,at.z) || stray>slip || up){
                if(at.z>-off && !past(s,at.z) && !s.open()) inside=over;
                else{flicked=true;from=p;}
                on=held=false;
                stray=0;
                clear.reset();
            }
        }
        if(flicked){const Vec d=minus(p,from);flicked=dot(d,d)<.030f*.030f;}
        if(!held){
            const int before=on?over:-1;
            on=false;
            over=close=-1;
            depth=0;
            if(inside<0){
                // A finger may go through the faces of two before it has pushed one, a fast one in a single picture: onto a toggle, and
                // over it. Each counts, and the first that it is deep enough in is the one.
                float best=1,first=1;
                int pushed=-1;
                std::bitset<32> gone_in;                // in this picture
                struct {int key=-1;float far_=1;} nearest[2];   // at one and the same panel it is one button: the nearer one
                for(size_t i=0;i<spots.size();++i){
                    const auto& s=spots[i];
                    const Vec now=at_(i);
                    if(way && clear[i] && now.z>=0){
                        const Vec was=was_(i);
                        const Vec q=plus(was,scale(minus(now,was),was.z/(was.z-now.z)));
                        if(was.z<0 && s.beside(q)<=0){
                            const float far_=q.x*q.x+q.y*q.y;
                            if(auto& n=nearest[s.flick];far_<n.far_) n={s.key,far_};
                            gone_in[i]=true;
                        }
                    }
                    // From the outside only: who is behind the face, beside the button, has to come out first, and who turns up close
                    // to one, off the lever or out of nowhere, is looked at twice. The hand that has just pushed one of them does not
                    // flick the next on its way back.
                    if(now.z>=0) clear[i]=false;
                    else if(now.z<=-(way?s.rise:nears) && !(s.flick && flicked)) clear[i]=true;
                    if(close<0 && s.beside(now)<=0 && now.z>-nears && now.z<.055f) close=int(i);
                }
                // Of a tab or a toggle it is in both that it has gone through: whichever it is deep enough in first.
                for(size_t i=0;i<spots.size();++i) if(gone_in[i] && spots[i].key==nearest[spots[i].flick].key) through[i]=true;
                for(size_t i=0;i<spots.size();++i) if(through[i]){
                    const auto& s=spots[i];
                    const Vec now=at_(i);
                    const float far_=now.x*now.x+now.y*now.y;
                    if(far_<first && deep(s,now,was_(i))){first=far_;pushed=int(i);}
                    if(now.z<=-off || s.beside(now)>early) through[i]=false;
                    // Out in front again and nothing pushed: it may go on, without a run-up.
                    if(now.z<=-off && !(s.flick && flicked)) clear[i]=true;
                    else if(far_<best){best=far_;over=int(i);}
                }
                if(pushed>=0){
                    over=pushed;
                    // Of two faces for one and the same way in (a tab: from above, and into its slope) the first is the one that it is on from now on.
                    if(!spots[size_t(over)].flick) for(int i=over;i--;) if(spots[size_t(i)].key==spots[size_t(over)].key && !spots[size_t(i)].flick) over=i;
                    held=fired=true;through.reset();deepest=at_(size_t(over)).z;
                }
                if(over>=0){
                    const auto& s=spots[size_t(over)];
                    on=true;
                    began=over!=before;
                    close=over;
                    depth=at_(size_t(over)).z;
                    stray=std::max(0.f,s.beside(s.in(p)));
                }else for(size_t i=0;i<spots.size();++i){
                    const Vec at=at_(i);
                    const float far_=at.x*at.x+at.y*at.y;
                    if(clear[i] && at.z<0 && at.z>-nears && spots[i].beside(at)<=0 && far_<best){best=far_;over=int(i);}
                }
            }
        }
        if(over>=0){
            const auto& s=spots[size_t(over)];
            const Vec at=at_(size_t(over));
            const float length=std::sqrt(at.x*at.x+at.y*at.y);
            const float pull=std::min(1.f,fingerfeel::pull/std::max(.001f,length))*std::clamp((at.z+nears)/.022f,0.f,1.f);
            aside=scale(plus({at.x,0,0},scale(s.up(),at.y)),-pull);
        }
        last=p;
        seen=true;
    }
    // It has pushed one and is not out again: what else it goes through is behind the panel.
    bool busy() const {return held || inside>=0;}
    // 0..1 of its way, as it is seen: behind the finger, and down to its stop when it clicks.
    float part() const {return on?held?1.f:fingerfeel::now().lags*std::clamp(depth/fingerfeel::now().fires,0.f,1.f):0.f;}
private:
    // Long gone on from it, to something else that lies in the same direction.
    static bool past(const PushSpot& s,float z){return z>(s.flick?.090f:away);}
    // It has gone far enough in, and was not far beside it there. Where a fast finger is by now does not matter.
    bool deep(const PushSpot& s,Vec at,Vec was) const {
        const float enough=fingerfeel::now().fires;
        if(at.z<enough) return false;
        const float t=at.z>was.z?std::clamp((enough-was.z)/(at.z-was.z),0.f,1.f):1.f;
        return s.beside(plus(was,scale(minus(at,was),t)))<=early;
    }
    // How far a face that comes and goes with the cabin has the finger with it that is at `p` now: it was `with`, and the cabin has gone `by` past it. Never one that is
    // in front of the face anyway.
    static float along(const PushSpot& s,Vec p,Vec by,float with){
        const Vec at=s.in(p);
        if(!(at.z>-brings) || s.beside(at)>carries) return 0;
        const float in_=dot(by,s.push);
        if(!(in_>0)) return std::max(0.f,with+in_);
        const float stood=at.z-in_-with;    // where the finger would be, without what the face has just come on
        return with+std::max(0.f,in_-std::max(0.f,-brings-stood));
    }
    std::array<float,32> taken{};       // of each spot: so far it has the finger with it
    std::bitset<32> clear,through;      // of each spot: the finger has been in front of it since; it has gone in there, and is not deep enough yet
    Vec last{},from{};
    float deepest{};                    // behind the face of the button that is down
    bool seen{},flicked{};
    int inside=-1;
};

// A small lever that stands out of the panel and goes over up or down: a finger takes its end along. `up` and `out` of the panel.
// It comes from the side that it pushes from and goes past the end, how fast does not matter; or it comes to the end from in front
// and takes it along from there. One flick is one place. Then the finger has to leave: its way back takes nothing along.
class LeverFlick {
public:
    static constexpr float wide=.0122f;     // beside the lever: its end is 10 mm wide, and a finger beside it
    static constexpr float behind=.005f;    // behind its foot
    static constexpr float proud=.012f;     // in front of its end: a hand that goes by over the panel leaves it alone
    static constexpr float goes=.004f;      // past its end
    static constexpr float near_=.015f,drag=.010f;  // so near the end it has it, and moves it by going so far
    static constexpr float away=.028f,front=.024f;
    void gone(){*this=LeverFlick{};}
    bool busy() const {return on!=0 || has;}
    // p from the foot of the lever; the end of the lever from there, along `up` and along `out`. 1 up, -1 down, 0 nothing yet.
    // `by`: what the cabin has carried the lever past the finger since the last picture (CabinSway). That takes nothing along.
    int step(const std::optional<Vec>& fromFoot,Vec up,Vec out,float endUp,float endOut,bool mayUp,bool mayDown,Vec by={}){
        if(!fromFoot || !finite(*fromFoot)){gone();return 0;}
        const Vec p{fromFoot->x,dot(*fromFoot,up),dot(*fromFoot,out)};
        if(seen && dot(by,by)>0){
            last=plus(last,{by.x,dot(by,up),dot(by,out)});
            start+=dot(by,up);
            swayed+=dot(by,up);
        }
        const Vec gap=minus(p,last);
        const bool way=seen && dot(gap,gap)<PushFinger::jump*PushFinger::jump;
        if(seen && !way) gone();
        const auto within=[&](Vec q){return std::abs(q.x)<=wide && q.z>=-behind && q.z<=endOut+proud;};
        int done=0;
        for(const int s:{1,-1}) if(way && !done){
            const float was=float(s)*(last.y-endUp),now=float(s)*(p.y-endUp);
            const bool goes_by=clear && !on && was<0 && now>=0 && within(plus(last,scale(gap,was/(was-now))));
            if(s>0?!mayUp:!mayDown){
                against|=goes_by;
                continue;
            }
            if(goes_by && !against){on=s;swayed=0;}
            if(on!=s) continue;
            const float own=now-float(s)*swayed;        // a lever that the cabin carries off a finger has not been pushed by that
            if(own>=goes && now>=goes) done=s;
            else if(std::min(own,now)<-goes || (swayed!=0 && now>away) || !within(p)) on=0;
        }
        const Vec end=minus(p,{0,endUp,endOut});
        if(!done && has){
            if(mayUp && p.y-start>=drag) done=1;
            else if(mayDown && start-p.y>=drag) done=-1;
            else if(!within(p) || std::abs(end.y)>away) has=false;
        }else if(!done && clear && dot(end,end)<near_*near_){has=true;start=p.y;}
        if(done){on=0;has=clear=false;}
        else if(p.z<-behind) clear=false;
        else if(p.z>.005f && (std::abs(p.x)>away || std::abs(p.y-endUp)>away || p.z>endOut+front)){clear=true;against=false;}
        last=p;
        seen=true;
        return done;
    }
private:
    Vec last{};
    float start{};
    float swayed{};     // so far the cabin has carried its end past the finger, since that is at it
    bool seen{},clear{},has{},against{};
    int on{};
};
} // namespace ac6
