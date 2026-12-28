#pragma once
#include "desk_keys.hpp"
#include "ignition.hpp"
#include "scan_panel.hpp"
#include <cmath>

namespace ac6 {
struct AuxSwitches {
    enum Slot : int { None=-1, Scan, LeftArm, RightArm, LeftShoulder, RightShoulder, Count };
    // `Scan` stands for the keys that one finger pushes, below. The four orange rockers beside the left lever run top to bottom in
    // reverse Slot order (right shoulder first).
    // The keys: LEVER DETACH (BACKLOG 160) and under it ALLY TAG (220) on the right panel, then ACCESS, AUTO SCAN and REPAIR KIT before the
    // right stick (BACKLOG 144, desk_keys.hpp).
    enum Key : int { Detach, Tag, DeskAccess, Auto, Repair, Keys };
    static constexpr Vec keyFace[Keys]={ScanPanel::upper,ScanPanel::lower,DeskKeys::face(DeskKeys::Access),DeskKeys::face(DeskKeys::Auto),DeskKeys::face(DeskKeys::Repair)};
    static constexpr Vec keyPush[Keys]={ScanPanel::push,ScanPanel::push,DeskKeys::push,DeskKeys::push,DeskKeys::push};
    static constexpr Vec buttons[Count]={
        ScanPanel::upper,
        {-.46718f,.5212f,.00958f},{-.46718f,.5212f,.08271f},
        {-.46718f,.5212f,.15505f},{-.46718f,.5212f,.22580f}
    };
    static constexpr Vec push[Count]={
        ScanPanel::push,{0,-1,0},{0,-1,0},{0,-1,0},{0,-1,0}
    };
    // Where a finger works them: the keys in their order, then the rockers, which a thumb works as well. What a rocker does cannot be
    // taken back: the finger goes well away from one before the next. REPAIR KIT cannot either, and
    // there are few of them: a finger comes down to it from 18 mm above, more down than along, onto what is drawn of the cap,
    // and stops there or turns back.
    static constexpr float desk=.0106f+PushSpot::seam,above=.018f;
    static constexpr std::array<PushSpot,Keys+Count-1> spots{{
        {Detach,keyFace[Detach],keyPush[Detach],.016f,.016f,.0123f,.0140f,false,fingerfeel::rise},
        {Tag,keyFace[Tag],keyPush[Tag],.016f,.016f,.0140f,.0125f,false,fingerfeel::rise},
        {DeskAccess,keyFace[DeskAccess],keyPush[DeskAccess],desk,desk,desk,desk,false,fingerfeel::rise,fingerfeel::keeps},
        {Auto,keyFace[Auto],keyPush[Auto],desk,desk,desk,desk,false,fingerfeel::rise},
        {Repair,keyFace[Repair],keyPush[Repair],.0122f,.0122f,.0120f,.0120f,false,above},
        {Keys,buttons[LeftArm],push[LeftArm],.0137f,.0137f,.016f,.020f,false,.018f,fingerfeel::keeps},
        {Keys+1,buttons[RightArm],push[RightArm],.0137f,.0137f,.016f,.020f,false,.018f,fingerfeel::keeps},
        {Keys+2,buttons[LeftShoulder],push[LeftShoulder],.0137f,.0137f,.016f,.020f,false,.018f,fingerfeel::keeps},
        {Keys+3,buttons[RightShoulder],push[RightShoulder],.0137f,.0137f,.016f,.020f,false,.018f,fingerfeel::keeps}
    }};
    static float faceDepth(int k,float t){
        // Vertical intersection of the pressed rocker at the contact Z.
        // CAB03 moves 7.25 mm here, rotating 0.46 radians about the hinge.
        return k==Scan?.002f*t:t*(.00725f+.0012f*(1-t));
    }
    Slot pulse=None;                 // One update only. Compare with None, as Scan is zero.
    float travel[Count]{};           // 0..1. Of `Scan`: the two on the panel (Pilot::scanFit)
    bool hover[Count]{};
    float progress{};                // 1 once the active cap has fired, 0 during approach
    int pulseHand() const {return pulse==None?-1:pulse==Scan?accessHand:owner%2;}
    Vec pulseAt() const {return pulse==None?Vec{}:pulse==Scan && accessHand>=0 && press[accessHand].key>=0?keyFace[press[accessHand].key]:buttons[pulse];}
    // Who has pushed one of the others, in the update that says so.
    int autoHand=-1,tagHand=-1,detachHand=-1,repairHand=-1;
    Vec held[2]{};                   // so far the hands come here from the real ones, for the index finger (HandStop::held). Before each update.
    // ACCESS, the game's Y: for as long as a finger holds the key down, and never so short that the game misses it.
    static constexpr float tap=.15f;
    bool access() const {return down[0]>0 || down[1]>0;}
    // REPAIR KIT, the game's D-pad up: a push is one, and no longer than that however long the finger stays.
    bool repair() const {return mend>0;}
    float came[2]{};                 // metres a second: so fast that finger came down to it. It clicks where the finger stops (ends)
    // This hand has its finger at one of the three before the right stick.
    bool atDesk(int hand) const {return press[hand].key>=DeskAccess;}
    // How far one of the keys is in, 0..1.
    float in(int k) const {return std::max(press[0].key==k?press[0].part:0.f,press[1].key==k?press[1].part:0.f);}
    // A conflicting touch prevents activation, but still inhibits AUTO scan.
    bool purging() const {return active>=LeftArm || purgeContact;}
    void reset(){*this=AuxSwitches{};}

    static Vec thumbtip(const GlovePose& glove,int side){
        // Distal pad vertex of the free glove (part 8). At this vertex both
        // bend weights are 1. Match the grip curl and mirror in cockpit.cpp.
        auto bend=[](XrVector2f p,float a){
            float c=std::cos(a),s=std::sin(a);
            return XrVector2f{p.x*c-p.y*s,p.x*s+p.y*c};
        };
        float curl=glove.grip-.55f;
        auto d=bend({392.5425f-349,91.72018f-67},.12f*curl);
        d=bend({d.x+54,d.y+24},.38f*curl);
        const auto& b=glove.basis;
        Vec local=plus(scale(b.right,(side?-1.f:1.f)*(d.y-14)),
                       plus(scale(b.up,97-7.13754f),scale(b.forward,d.x-48)));
        return plus(b.position,scale(local,.00064f*bodysize::scale()));
    }

    // Fits a single numeric float in the root constants. Bits 0..2: 0 nothing, 1 keys, else a rocker, its slot+1.
    // Of a rocker 3..10 = travel, 11..18 = confirmation, both UNORM8. Of the keys two bytes, one for each hand: which (7 none) and from
    // the fourth bit on how far, 0..31 (keyDown in desk_keys.hpp).
    float packed() const {
        auto byte=[](float v){return int(v*255.f+.5f);};
        if(active!=None) return float((active+1) | (byte(travel[active])<<3) | (byte(progress)<<11));
        int s=1;
        bool any=false;
        for(int i=0;i<2;++i){
            Press p=press[i];
            if(stay[i].on() && p.part<1) p={stayed[i],1};
            any|=p.key>=0;
            s|=(p.key<0?7:p.key | int(p.part*31.f+.5f)<<3)<<(i?11:3);
        }
        return any?float(s):0.f;
    }

    bool byThumb(int hand) const {return owner==hand+2;}
    // For the hand that is drawn; the touch is that of the index finger.
    Vec aside(int hand) const {return press[hand].key>=0?fingers[hand].aside:owner>=0 && owner%2==hand?fingers[owner].aside:Vec{};}
    FingerTouch touch(int hand) const {
        const auto& f=fingers[hand];
        if(!f.on) return {};
        if(const auto& p=press[hand];p.key>=0) return {true,plus(keyFace[p.key],scale(keyPush[p.key],faceDepth(Scan,p.part))),keyPush[p.key],f.depth};
        if(owner!=hand) return {};
        return {true,plus(buttons[active],scale(push[active],faceDepth(active,travel[active]))),push[active],f.depth};
    }
    // Once per stereo pair, with the hands as they are. Disable while starting, paused or unfocused. No delayed events survive
    // disable/reset.
    void update(const GlovePose (&poses)[2],float dtSeconds,bool enabled=true,bool allowPurge=true){
        if(!enabled || !(dtSeconds>0 && dtSeconds<=.2f)){reset();return;}
        pulse=None;
        autoHand=tagHand=detachHand=repairHand=accessHand=-1;
        mend=std::max(0.f,mend-dtSeconds);
        for(int i=0;i<2;++i){
            down[i]=std::max(0.f,down[i]-dtSeconds);
            stay[i].see(0,false,dtSeconds);
            press[i]={};
        }
        travel[Scan]=0;hover[Scan]=false;
        if(active!=None){
            hover[active]=false;
            travel[active]=0;
        }
        purgeContact=false;
        // Index L/R, thumb L/R. Only a new inward crossing by the selected digit can fire.
        int found=-1;
        bool clash=false,touched[2]{};
        for(int i=0;i<digits;++i){
            auto& f=fingers[i];
            const auto& g=poses[i%2];
            const bool thumb=i>=2;
            std::optional<Vec> tip;
            if(!thumb) tip=Ignition::point(g,i,f.on);
            else if(g.visible && g.basis.usable() && g.actuator[3]==0 && g.grip>=0 && g.grip<=1) tip=minus(thumbtip(g,i%2),held[i%2]);
            f.step(tip,thumb?std::span(spots).subspan(Keys):std::span(spots),thumb?g.sway.bare():g.sway);
            if(!thumb){
                if(!tip) down[i]=0;             // out of sight, or closed: ACCESS goes up with it at once
                falls(i,tip,dtSeconds,g.sway);
            }
            const int k=slot(i,f.over);
            if(!f.on || (k!=Scan && (!allowPurge || f.stray>.010f))) good[i]=false; // ARM TRACE: who is on a rocker then has to come again
            else if(f.began) good[i]=k!=Scan || f.over!=Repair || fall[i].steep;
            const int at=slot(i,f.close);
            if(at!=None && (at==Scan || allowPurge)){
                touched[i%2]=true;
                purgeContact|=at!=Scan;         // however it has come there: no scan by itself while a finger is at a purge rocker
            }
            // Two hands were at the desk at once: who was at a purge rocker then draws the finger back 32 mm before it counts there again.
            if(at==None || at==Scan) spoilt[i]=false;
            if(k==None || k==Scan || !allowPurge || spoilt[i]) continue;    // of the keys every index finger has its own, below
            purgeContact=true;
            if(found<0){found=i;continue;}
            if(f.on && fingers[found].on) clash|=k!=slot(found,fingers[found].over);
            else if(f.on) found=i;
        }
        // Without a timed hold, the first finger to reach the panel would
        // fire the neighbour even when two digits straddle different caps.
        // Disambiguate before publishing, including an unarmed other digit.
        if(found>=0 && fingers[found].fired){
            const int other=found^2;
            const Slot nearOther=slot(other,fingers[other].close);
            clash|=nearOther>=LeftArm && nearOther!=slot(found,fingers[found].over);
            // A straight index crossing the start tabs on the left deck
            // brings the side of the thumb across the front rocker. Reserve
            // that approach for the index, even before it hits the tab.
            if(found>=2 && slot(found,fingers[found].over)==RightShoulder){
                if(auto point=Ignition::point(poses[other],other)){
                    constexpr float approach=.045f;
                    for(int tab=Ignition::TabLeft;tab<=Ignition::TabRight;++tab){
                        const Vec d=minus(*point,Ignition::buttons[tab]);
                        clash|=dot(d,d)<approach*approach;
                        // At 190 cm a fast reach grazes the shoulder rocker
                        // with the thumb when the index is still 56 mm away.
                        // Only extend the guard for an extended index aimed
                        // at the tab (20 degree cone). No delay on a press.
                        const float ahead=-dot(d,poses[other].basis.forward);
                        const float r2=dot(d,d);
                        if(poses[other].index<=.20f && r2<.060f*.060f && ahead>0 && ahead*ahead>.94f*.94f*r2)
                            clash=true;
                    }
                }
            }
        }
        // Two hands at once, one of them at a purge rocker: neither counts. Two at the keys have nothing to do with each other.
        clash|=touched[0] && touched[1] && purgeContact;
        if(clash){
            for(int i=0;i<digits;++i){good[i]=false;spoilt[i]=true;}
            down[0]=down[1]=0;
            fall[0].asked=fall[1].asked=false;
        }else for(int i=0;i<2;++i) key(i,dtSeconds);
        // Tracking that comes back inside a control, or a push that began before a pause, works nothing.
        if(clash || found<0 || (fingers[found].on && !good[found])){
            end();
            return;
        }
        const Slot k=slot(found,fingers[found].over);
        if(found!=owner || k!=active){
            end();
            owner=found;
            active=k;
        }
        const auto& f=fingers[found];
        hover[k]=true;
        travel[k]=part(f,.0025f);
        // Same depth threshold as the other panel keys. A touch, a held
        // button or tracking recovered behind the face is not a new press.
        if(f.fired && !fired){
            pulse=active;
            fired=true;
        }
        progress=fired?1.f:0.f;
    }
#ifdef AC6VR_SIMULATED_XR
    void preview(Slot k,float amount){
        travel[k]=amount;
        if(k==Scan) press[1]={DeskAccess,amount};
        else active=k;
    }
#endif
private:
    Slot active=None;
    bool purgeContact{};
    struct Press {int key=-1; float part=0;};
    Press press[2]{};           // the key each index finger is at
    int accessHand=-1;
    static float part(const PushFinger& f,float again){return !f.on?0.f:!f.held?f.part():f.depth>=again?1.f:std::clamp(f.depth/.005f,0.f,.49f);}
    // The way of an index finger down to REPAIR KIT: from where it was last 18 mm above the deck, more down than along.
    // And it has to end there. A hand that goes down past the stick with a finger out goes through the cap without slowing down; one that
    // means it stops on it, or turns back. So the cap follows the finger down, and clicks when that has slowed to `rests` of the speed
    // that it came with, or is on its way up. Who has slid off it by then has not pushed it (PushFinger::slip). To the left there is the
    // lap: a hand that goes down there ends deep under ACCESS. That way a finger may be the less beside it the deeper it is.
    struct Fall {
        Vec high{},was{},goes{};        // metres a second, over the last 20 ms
        float speed{},since{},lowest{};
        bool from{},steep{},seen{},way{},asked{},done{};
    } fall[2];
    static constexpr float rests=.5f,turns=.0025f;
    static bool leftIt(Vec tip){
        const float left=DeskKeys::at[DeskKeys::Repair]-.0122f-tip.x,down=DeskKeys::y-tip.y;
        return left>std::clamp(PushFinger::slip-(down-.015f),.005f,PushFinger::slip);
    }
    void falls(int i,const std::optional<Vec>& tip,float dt,const CabinSway& sway={}){
        auto& f=fall[i];
        if(!tip || !finite(*tip)){f=Fall{};return;}
        const Vec gap=minus(minus(*tip,f.was),sway.at(*tip));      // its own way: the desk that comes at a finger is not one that falls on it
        if(f.seen && dot(gap,gap)>=PushFinger::jump*PushFinger::jump) f=Fall{};     // it has not come here by itself
        if(f.seen){
            const Vec now=scale(gap,1/dt);
            f.goes=f.way?plus(f.goes,scale(minus(now,f.goes),1-std::exp(-dt/.02f))):now;
            f.speed=std::sqrt(std::max(dot(now,now),dot(f.goes,f.goes)));   // slow is who is so in this picture, too
            f.way=true;
        }
        f.was=*tip;f.seen=true;
        f.high=plus(f.high,sway.at(*tip));      // as steep as it comes down by itself
        f.since+=dt;
        if(tip->y>=DeskKeys::y+above){f.high=*tip;f.from=true;f.since=0;}
        const Vec d=minus(f.high,*tip);
        f.steep=f.from && d.x*d.x+d.z*d.z<=d.y*d.y;
    }
    // Once per stereo pair, `clicks` in the one in which it would click if it were another key. True: now it does.
    bool ends(int i,bool clicks,bool held_){
        auto& f=fall[i];
        if(clicks){
            const Vec d=minus(f.high,f.was);
            came[i]=std::sqrt(dot(d,d))/std::max(f.since,.001f);
            f.lowest=f.was.y;f.asked=true;f.done=false;
        }
        if(!f.asked) return false;
        f.lowest=std::min(f.lowest,f.was.y);
        if(leftIt(f.was)){f.asked=false;return false;}
        if(f.was.y>f.lowest+turns || (held_ && f.speed<rests*came[i])){f.asked=false;f.done=true;return true;}
        if(!held_) f.asked=false;       // through it and on
        return false;
    }
    void mends(int i){
        stay[i].see(0,true,0);stayed[i]=Repair;
        const auto& g=fingers[1-i];     // as below
        if(g.held && good[1-i] && g.over==Repair && fall[1-i].done) return;
        repairHand=i;mend=tap;
    }
    // One index finger at the keys. Each is pushed again as soon as the finger has let go, however near it stays.
    void key(int i,float dt){
        const auto& f=fingers[i];
        const bool kit=ends(i,f.fired && f.over==Repair && good[i],f.held && f.over==Repair);
        if(kit) mends(i);
        if(f.over<0 || f.over>=Keys || (f.on && !good[i])) return;
        const int k=f.over;
        const bool opens=k==DeskAccess;
        // ACCESS that has gone off under it goes on again where a key clicks, not already where it has gone off.
        const float in_=part(f,opens && !f.fired && down[i]<=0?fingerfeel::now().fires:.0025f);
        press[i]={k,k==Repair && f.held && !fall[i].done?std::min(in_,.49f):in_};
        if(k<=Tag){hover[Scan]=true;travel[Scan]=std::max(travel[Scan],in_);}
        // Down at the bottom, up again at half the travel: a hand held out is never quite still.
        if(opens && (in_>=1 || (down[i]>0 && in_>=.5f))) down[i]=tap;
        if(!f.fired || k==Repair) return;
        stay[i].see(0,true,dt);stayed[i]=k;
        // The other hand is on the same one already: that push goes on, and this is no second.
        const auto& g=fingers[1-i];
        if(g.held && good[1-i] && g.over>=0 && g.over<Keys && k==g.over && (!g.fired || i>0)) return;
        switch(k){
        case Detach: detachHand=i;break;
        case Tag: tagHand=i;break;
        case Auto: autoHand=i;break;
        default: pulse=Scan;accessHand=i;
        }
    }
    int owner=-1;
    static constexpr int digits=4;
    PushFinger fingers[digits];
    CapStay stay[2];            // of the keys; the purge indicators last for the sortie
    int stayed[2]{};            // which of them
    bool good[digits]{};        // its push began by itself, with nobody else there
    bool spoilt[digits]{};
    bool fired{};
    float down[2]{},mend{};     // ACCESS under each hand, REPAIR KIT
    static Slot slot(int digit,int at){
        if(at<0) return None;
        if(digit<2 && at<Keys) return Scan;
        return Slot(LeftArm+(digit<2?at-Keys:at));
    }
    // Nobody has a rocker any more.
    void end(){
        if(active!=None){hover[active]=false;travel[active]=0;}
        owner=-1;
        active=None;
        fired=false;
        progress=0;
    }
};
} // namespace ac6
