// The side decks that go apart and together (deck_slide.hpp, deck_mesh.hpp, BACKLOG 141): the lever that unlocks them, how a deck goes
// with the hand on its stick, what of a hand's place is the deck's, the file, and the cut through CAB03 (its path is the argument).
#include "deck_mesh.hpp"
#include "deck_pick.hpp"
#include "deck_slide.hpp"
#include "core_cover.hpp"
#include "ignition.hpp"
#include "pitch_lever.hpp"
#include "seat_home.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <random>
using namespace ac6;
#define CHECK(c) do{if(!(c)){std::printf("deck_slide line %d: %s\n",__LINE__,#c);std::exit(1);}}while(0)
namespace {
constexpr float over=DeckLever::over;
struct Rig {
    DeckLever lever;
    int clicks=0,changes=0;
    void step(int holder,Vec at,float dt,bool live=true){
        const bool was=lever.on;
        const float before=lever.angle();
        lever.update(holder,at,dt,live);
        clicks+=lever.by>=0;
        changes+=was!=lever.on;
        CHECK(lever.angle()>=0 && lever.angle()<=over);
        CHECK(std::abs(lever.angle()-before)<=over*dt/.10f+DeckLever::over*.06f);       // no jump to be seen
        CHECK(was==lever.on || lever.by>=0);                                            // never without a click
    }
};
// A hand on the lever, `off` from its grip, that goes from angle a to b in `seconds`.
void swing(Rig& r,int hand,Vec off,float a,float b,float seconds,float hz){
    const int n=std::max(1,int(seconds*hz));
    for(int k=0;k<=n;++k) r.step(hand,plus(off,DeckLever::turned(DeckLever::knob,a+(b-a)*float(k)/float(n))),1/hz);
}
void lever(){
    for(const float hz:{45.f,72.f,90.f,144.f}) for(int hand=0;hand<2;++hand) for(const float s:{.12f,.4f,1.5f}){
        Rig r;
        const Vec off{.02f,-.01f,-.03f};
        swing(r,hand,off,0,over,s,hz);
        for(int k=0;k<20;++k) r.step(hand,plus(off,DeckLever::turned(DeckLever::knob,over)),1/hz);
        CHECK(r.lever.on && r.clicks==1 && r.changes==1 && r.lever.angle()==over && r.lever.lamp()==1);
        for(int k=0;k<30;++k) r.step(-1,{},1/hz);
        CHECK(r.lever.on && r.clicks==1);
        // Far past the end, and back: it comes along at once.
        swing(r,hand,off,over,over+.8f,s,hz);
        swing(r,hand,off,over+.8f,over+.8f-over,s,hz);
        for(int k=0;k<20;++k) r.step(-1,{},1/hz);
        CHECK(!r.lever.on && r.clicks==2 && r.lever.angle()==0 && r.lever.lamp()==0);
        // Let go on the way, or out of sight: on to the nearer end. Only the other one is a change.
        for(const float to:{.2f,.4f,.6f,.8f}) for(const bool lost:{false,true}){
            Rig h;
            swing(h,hand,off,0,over*to,s,hz);
            for(int k=0;k<60;++k) h.step(lost?hand:-1,{},1/hz,!lost);
            CHECK(h.lever.on==(to>.5f) && h.changes==(to>.5f?1:0) && h.clicks==1 && h.lever.angle()==(to>.5f?over:0));
        }
    }
    // Nobody holds it: hands may go where they like. A pause in the pictures lets go.
    Rig r;
    for(int k=0;k<400;++k) r.step(-1,plus(DeckLever::knob,{.05f*std::sin(k*.3f),.05f*std::sin(k*.21f),.07f*std::sin(k*.11f)}),1/90.f);
    CHECK(!r.lever.on && !r.clicks && r.lever.angle()==0);
    swing(r,0,{},0,.7f*over,.3f,90);
    r.step(0,DeckLever::turned(DeckLever::knob,over),.5f);
    r.step(0,DeckLever::knob,1/90.f);
    for(int k=0;k<60;++k) r.step(-1,{},1/90.f);
    CHECK(r.lever.on && r.clicks==1);
    r.lever.reset();
    CHECK(!r.lever.on && r.lever.angle()==0);
    std::puts("PASS lever");
}
void slide(){
    const bool both[2]{true,true},none[2]{},left[2]{true,false};
    for(int side=0;side<2;++side){
        DeckSlide d;
        const bool one[2]{side==0,side==1};
        float x[2]{-.36f,.36f};
        // Locked: a hand on the stick moves nothing.
        for(int k=0;k<50;++k){x[side]+=.002f;d.update(one,x,false);}
        CHECK(d.off[0]==0 && d.off[1]==0 && !d.moved());
        // Unlocked it goes with the hand, that side alone, from where it stands: no jump as the lever comes over.
        d.update(one,x,true);
        CHECK(d.off[side]==0);
        const float inwards=side?-1.f:1.f;
        for(int k=0;k<20;++k){x[side]+=inwards*.001f;d.update(one,x,true);}
        CHECK(std::abs(d.off[side]-inwards*.020f)<1e-5f && d.off[1-side]==0 && !d.moved());
        // To the end and far past it; back it comes along at once.
        for(int k=0;k<100;++k){x[side]+=inwards*.004f;d.update(one,x,true);}
        CHECK(std::abs(d.off[side]-inwards*DeckSlide::in)<1e-6f);
        for(int k=0;k<10;++k){x[side]-=inwards*.001f;d.update(one,x,true);}
        CHECK(std::abs(d.off[side]-inwards*(DeckSlide::in-.010f))<1e-5f);
        for(int k=0;k<100;++k){x[side]-=inwards*.004f;d.update(one,x,true);}
        CHECK(std::abs(d.off[side]+inwards*DeckSlide::out)<1e-6f);
        // Let go: once to be saved. A hand that takes hold somewhere else moves it from where it is.
        d.update(none,x,true);
        CHECK(d.moved() && !d.moved());
        const float was=d.off[side];
        x[side]+=.03f;
        d.update(none,x,true);          // here it closes
        d.update(one,x,true);
        CHECK(d.off[side]==was);
        d.update(none,x,true);
        CHECK(!d.moved());
        // The lever back with the hand still on the stick: it stays, and is saved.
        d.update(one,x,true);
        x[side]+=inwards*.005f;d.update(one,x,true);
        x[side]+=inwards*.005f;d.update(one,x,false);
        CHECK(std::abs(d.off[side]-was-inwards*.005f)<1e-5f && d.moved());
        // The tracking jumps.
        d.update(one,x,true);
        const float kept=d.off[side];
        x[side]+=inwards*.5f;d.update(one,x,true);
        CHECK(d.off[side]==kept);
        // Out of sight for a while, and back somewhere else: from there on, and not one picture is lost.
        const float there=x[side];
        for(int k=0;k<3;++k){x[side]=std::nanf("");d.update(one,x,true);}
        CHECK(d.off[side]==kept);
        x[side]=there-inwards*.02f;d.update(one,x,true);
        CHECK(d.off[side]==kept);
        x[side]+=inwards*.004f;d.update(one,x,true);
        CHECK(std::abs(d.off[side]-kept-inwards*.004f)<1e-5f);
        // From the very first picture after the hand has closed.
        d.update(none,x,true);
        const float then=d.off[side];
        x[side]+=inwards*.003f;d.update(one,x,true);
        CHECK(std::abs(d.off[side]-then-inwards*.003f)<1e-5f);
    }
    // Both hands at once, each its own.
    DeckSlide d;
    float x[2]{-.36f,.36f};
    d.update(both,x,true);
    for(int k=0;k<30;++k){x[0]+=.001f;x[1]+=.0002f;d.update(both,x,true);}
    CHECK(std::abs(d.off[0]-.030f)<1e-5f && std::abs(d.off[1]-.006f)<1e-5f);
    d.update(left,x,true);
    CHECK(d.moved());
    std::puts("PASS slide");
}
void place(){
    for(const float l:{-DeckSlide::out,.02f,DeckSlide::in}) for(const float r:{-DeckSlide::in,-.02f,DeckSlide::out}){
        DeckSlide d;
        d.place({l,r});
        CHECK(d.off[0]==l && d.off[1]==r);
        // `v` of the stock cabin, where it is now.
        const auto all=[&](Vec v,int side){return std::abs(d.at(plus(v,{d.off[side],0,0}))-d.off[side])<1e-6f;};
        // The sticks, the purge rockers and MAIN POWER with the fingers over them: the whole of it.
        for(int i=0;i<2;++i) for(const float up:{0.f,.03f,.08f}){CHECK(all(plus(grips[i],{0,up,0}),i));CHECK(all(plus(leverPivot(i),{0,up+.02f,0}),i));}
        for(const auto s:{AuxSwitches::LeftArm,AuxSwitches::RightArm,AuxSwitches::LeftShoulder,AuxSwitches::RightShoulder})
            for(const float up:{0.f,.03f,.08f}) CHECK(all(plus(AuxSwitches::buttons[s],{0,up,0}),0));
        for(int k=5;k<8;++k) for(const float back:{0.f,.03f}) CHECK(all(plus(Ignition::buttons[k],{0,back,-back}),1));
        // With a finger that is beside them, too, and the three keys before the right stick.
        for(const float beside:{-.025f,.025f}){
            for(int k=5;k<8;++k) CHECK(all(plus(Ignition::buttons[k],{beside,.01f,0}),1));
            for(const auto s:{AuxSwitches::LeftArm,AuxSwitches::RightArm,AuxSwitches::LeftShoulder,AuxSwitches::RightShoulder}) CHECK(all(plus(AuxSwitches::buttons[s],{beside,.01f,0}),0));
            for(const float x:{.3325f,.3650f,.3975f}) for(const float z:{.2092f,.2492f}) CHECK(all({x+(beside<0?-.020f:.020f),.5131f,z},1));
        }
        // Who asks for the shift at the stock place of these, as Cockpit::atSwitch does, has it as well.
        for(int k=5;k<8;++k) CHECK(d.at(Ignition::buttons[k])==d.off[1]);
        for(const float x:{.3325f,.3650f,.3975f}) CHECK(d.at({x,.5131f,.2492f})==d.off[1]);
        // What stays: nothing of it, also for a finger that is just before it.
        for(int k=0;k<5;++k) for(const float before:{0.f,.010f}) CHECK(std::abs(d.at(minus(Ignition::buttons[k],scale(Ignition::push[k],before))))<.002f);
        CHECK(d.at(Ignition::buttons[Ignition::Starter])==0 && d.at(DeckLever::knob)==0 && d.at(PitchLever::hinge)==0);
        for(const float t:{0.f,.5f,1.f}) CHECK(d.at(plus(scale(SeatHome::rear,1-t),scale(SeatHome::front,t)))==0);
        // A palm over the slab that is near enough to the lever of the seat to take it is known to be over the slab; one below, or beside
        // it where nothing is over the lever, is not. In the stock place nothing is covered.
        for(int side=0;side<2;++side){
            const float s=side?1.f:-1.f,edge=.3024f-d.inwards(side);
            for(float y=.34f;y<.62f;y+=.005f) for(float z=-.10f;z<.36f;z+=.01f) for(float x=.18f;x<.42f;x+=.005f){
                const Vec p{s*x,y,z},gap=minus(p,SeatHome::nearest(p));
                const bool above=d.inwards(side)>0 && x>edge+1e-4f && y>.471f && z>-.02f && z<.354f;
                if(above) CHECK(d.covers(p));
                if(d.inwards(side)<=0 || x<edge-1e-4f || y<.469f) CHECK(!d.covers(p));
                if(side && !d.covers(p) && dot(gap,gap)<SeatHome::capture*SeatHome::capture) CHECK(d.inwards(side)<=0 || y<.4701f || x<=edge+1e-4f || z<=-.022f+1e-4f);
            }
        }
        // Nowhere does a hand that goes to the side go back in the metres of the stock cabin, or stand still, or go more than twice as fast.
        for(float z=-.2f;z<.5f;z+=.02f) for(float y=.35f;y<.9f;y+=.05f){
            float before=-9;
            for(float x=-.8f;x<.8f;x+=.002f){const float now=x-d.at({x,y,z});CHECK(before<-8 || now-before>.0004f && now-before<.0040f);before=now;}
        }
    }
    DeckSlide d;
    d.place({1,std::nanf("")});
    CHECK(d.off[0]==DeckSlide::in && d.off[1]==0 && d.at({std::nanf(""),0,0})==0);
    std::puts("PASS place");
}
// The legs of the whole body: the decks wait before them, and what the player has set is kept.
void room(){
    DeckSlide d;
    const float x[2]{-.36f,.36f};
    const bool both[2]{true,true},none[2]{};
    CHECK(!d.room(DeckSlide::in) && !d.room(.08f));                 // in their stock place they are in nobody's way
    d.place({.095f,-.030f});
    CHECK(d.off[0]==.08f && d.off[1]==-.030f && d.want[0]==.095f && d.want[1]==-.030f);
    d.update(none,x,true);
    CHECK(!d.moved());                                              // that alone is nothing to save
    CHECK(d.room(DeckSlide::in) && d.off[0]==.095f && !d.room(DeckSlide::in));
    CHECK(d.room(.08f) && d.off[0]==.08f && d.off[1]==-.030f && !d.room(.08f));
    // A hand that pushes on against the end changes nothing; one that draws it back does, from where it is seen.
    float at[2]{x[0],x[1]};
    d.update(both,at,true);
    for(int k=0;k<20;++k){at[0]+=.002f;at[1]-=.004f;d.update(both,at,true);}
    CHECK(d.off[0]==.08f && d.want[0]==.095f && d.off[1]==-.08f && d.want[1]==-.08f);
    at[0]-=.010f;d.update(both,at,true);
    CHECK(std::abs(d.off[0]-.07f)<1e-6f && d.want[0]==d.off[0]);
    d.update(none,at,true);
    CHECK(d.moved());
    CHECK(!d.room(DeckSlide::in) && std::abs(d.off[0]-.07f)<1e-6f && d.off[1]==-.08f);
    // Both ways out, and numbers that are none.
    d.place({-1,1});
    CHECK(d.room(0)==false && d.off[0]==-DeckSlide::out && d.off[1]==DeckSlide::out);
    d.place({1,-1});
    CHECK(d.off[0]==0 && d.off[1]==0 && d.room(std::nanf("")) && d.off[0]==DeckSlide::in && d.off[1]==-DeckSlide::in);
    CHECK(DeckFile::text(d.want)=="[Decks]\nLeftInwards=100.0\nRightInwards=100.0\n");
    std::puts("PASS room");
}
// Hands as people have them: they shake, come from anywhere, are turned as the arm lies, and miss by some centimetres.
struct Person {
    std::mt19937 dice{11};
    HandInput raw[2]{};
    DeckPick pick;
    DeckSlide decks;
    XrPosef panel{{0,0,0,1},{0,0,-2}};
    float t{};
    float some(float a,float b){return std::uniform_real_distribution<float>(a,b)(dice);}
    static Rot turn(float yaw,float pitch,float roll){
        const auto times=[](Rot a,Rot b){
            const Vec u{a.x,a.y,a.z},v{b.x,b.y,b.z},w=plus(cross(u,v),plus(scale(v,a.w),scale(u,b.w)));
            return Rot{w.x,w.y,w.z,a.w*b.w-dot(u,v)};
        };
        const auto one=[](int axis,float a){Rot q{0,0,0,std::cos(a/2)};(axis==0?q.x:axis==1?q.y:q.z)=std::sin(a/2);return q;};
        return times(one(1,yaw),times(one(0,pitch),one(2,roll)));
    }
    // `p`: its palm in seat metres.
    void put(int i,Vec p,Rot q,float pressure){
        t+=1/90.f;
        auto& h=raw[i];
        h.tracked=h.oriented=true;h.hold=handhold::of({},i);h.rotation=q;h.pressure=pressure;
        const float shake=.0015f*std::sin(62.8f*t);
        const Vec d=minus(plus(p,{shake,.7f*shake,-shake}),eyePoint);
        h.position=plus(panel.position,{d.x,d.y,2-d.z});
        const bool busy[2]{};
        pick.live=true;
        pick.update(raw,panel,panel,busy,decks);
    }
    // From the palm to where this hand takes hold, and to its fingertip.
    std::pair<Vec,Vec> reach(int i,Rot q,bool pointing){
        HandInput h{};
        h.tracked=h.oriented=true;h.hold=handhold::of({},i);h.rotation=q;h.pressure=0;
        GlovePose g;
        constexpr XrPosef seat{{0,0,0,1},{0,0,0}};
        g.update(h,seat);
        if(pointing) g.index=std::min(g.index,.35f);
        const Vec at=h.inSeat(seat);
        return {minus(PitchGrip::between(g,i),at),minus(Ignition::fingertip(g,i),at)};
    }
};
void hands(){
    // [0] within 25 mm of the lever, [1] further off, up to 43 mm.
    unsigned took[2]{},tries[2]{};
    for(int n=0;n<480;++n){
        // The left hand from its stick to the lever, some way beside it, turned as it comes. It closes there.
        Person p;
        p.dice.seed(unsigned(n));
        p.decks.place({p.some(-DeckSlide::out,DeckSlide::in),0});
        const int i=n%8==7;                                     // now and then the right one
        const Rot q=Person::turn(p.some(-.35f,.35f),p.some(-.5f,.6f),p.some(-.5f,.5f));
        const Vec miss{p.some(-.025f,.025f),p.some(-.025f,.025f),p.some(-.025f,.025f)};
        const float off=std::sqrt(dot(miss,miss));
        const Vec aim=plus(minus(DeckLever::knob,p.reach(i,q,false).first),miss);
        const Vec from=plus(grips[i],{p.decks.off[i],0,0});
        for(int k=0;k<=40;++k){const float f=k/40.f,u=f*f*(3-2*f);p.put(i,plus(scale(from,1-u),scale(aim,u)),q,0);CHECK(p.pick.hand<0);}
        p.put(i,aim,q,1);
        const int far_=off>.025f;
        took[far_]+=p.pick.hand==i;++tries[far_];
        if(p.pick.hand!=i){         // what was nearer to it
            const auto& h=p.raw[i];
            const Vec at=h.inSeat(p.panel),stick=minus(at,plus(grips[i],{p.decks.off[i],0,0})),seat=minus(at,SeatHome::nearest(at));
            std::printf("  hand %d, %2.0f mm beside it: lever %.0f, stick %.0f, seat %.0f, switch %.0f mm\n",i,off*1000,p.pick.away(h,i,p.panel)*1000,
                        std::sqrt(dot(stick,stick))*1000,std::sqrt(dot(seat,seat))*1000,GripPick::atSwitch(h,i,p.panel,GripPick::first,p.decks)*1000);
        }
    }
    std::printf("a hand that closes within 25 mm of the lever has it: %u of %u, from there to 43 mm: %u of %u\n",took[0],tries[0],took[1],tries[1]);
    CHECK(took[0]>=tries[0]*97/100 && took[1]>=tries[1]*90/100);
    // On the stick, at any place of its deck, it is the stick that is taken.
    for(int n=0;n<240;++n){
        Person p;
        p.dice.seed(unsigned(n)+1000);
        const int i=n&1;
        p.decks.place({p.some(-DeckSlide::out,DeckSlide::in),p.some(-DeckSlide::in,DeckSlide::out)});
        const Rot q=Person::turn(p.some(-.35f,.35f),p.some(-.5f,.6f),p.some(-.5f,.5f));
        const Vec at=plus(plus(grips[i],{p.decks.off[i],0,0}),{p.some(-.04f,.04f),p.some(-.03f,.05f),p.some(-.04f,.04f)});
        p.put(i,at,q,0);p.put(i,at,q,1);
        CHECK(p.pick.hand<0);
    }
    // A controller that only knows open and shut: who points has it shut, at the start-up switches, the radio and the purge rockers, and
    // passes the lever on the way between them. Closed before it comes, or as it arrives.
    unsigned wrong=0;
    std::vector<Vec> goals(std::begin(Ignition::buttons),std::begin(Ignition::buttons)+5);
    for(const Vec v:{VoicePanel::socket,VoicePanel::knob,PanelButtons::face(0),PanelButtons::face(1),PanelButtons::face(2),AllyButton::face,AuxSwitches::buttons[AuxSwitches::LeftArm],AuxSwitches::buttons[AuxSwitches::RightShoulder]}) goals.push_back(v);
    for(int n=0;n<600;++n){
        Person p;
        p.dice.seed(unsigned(n)+5000);
        const Rot q=Person::turn(p.some(-.3f,.3f),p.some(-.6f,.3f),p.some(-.4f,.4f));
        const Vec tip=p.reach(0,q,true).second;
        const Vec a=minus(goals[size_t(n)%goals.size()],tip),b=minus(goals[size_t(n/7+3)%goals.size()],tip);
        const int shuts=int(p.some(0,40));
        for(int k=0;k<=40;++k){const float f=k/40.f;p.put(0,plus(plus(scale(a,1-f),scale(b,f)),{0,0,-.05f*std::sin(3.14f*f)}),q,k<(n&1?0:shuts)?0.f:k==0?0.f:1.f);if(p.pick.hand>=0){++wrong;break;}}
    }
    std::printf("a pointing hand that shuts on its way has the lever: %u of 600\n",wrong);
    CHECK(wrong<=12);
    std::puts("PASS hands");
}
void file(){
    const float off[2]{.0314f,-.0425f};
    const auto back=DeckFile::parse(DeckFile::text(off));
    CHECK(back && std::abs((*back)[0]-off[0])<.0001f && std::abs((*back)[1]-off[1])<.0001f);
    for(const char* bad:{"","[Decks]\n","[Decks]\nLeftInwards=10\n","[Decks]\nLeftInwards=x\nRightInwards=3\n","LeftInwards=1\nRightInwards=1\n","[Decks]\nLeftInwards=10\nRightInwards=nan\n"})
        CHECK(!DeckFile::parse(bad));
    // What 42n has written, at its innermost, and what this one does.
    const auto old=DeckFile::parse("[Decks]\nLeftInwards=50.0\nRightInwards=-10.0\n"),most=DeckFile::parse("[Decks]\nLeftInwards=100.0\nRightInwards=100.0\n");
    CHECK(old && std::abs((*old)[0]-.050f)<1e-6f && std::abs((*old)[1]-.010f)<1e-6f && most && std::abs((*most)[0]-.1f)<1e-6f && std::abs((*most)[1]+.1f)<1e-6f);
    const auto far_=DeckFile::parse("[Decks]\r\nLeftInwards=900\r\nRightInwards=-900\r\n");
    CHECK(far_ && (*far_)[0]==DeckSlide::in && (*far_)[1]==DeckSlide::out);
    std::puts("PASS file");
}
void mesh(const char* path){
    std::ifstream in(path,std::ios::binary);
    char tag[8]{};
    unsigned count{};
    CHECK(in.read(tag,8) && !std::memcmp(tag,"AC6CAB03",8) && in.read(reinterpret_cast<char*>(&count),4) && count==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> stock(count);
    CHECK(in.read(reinterpret_cast<char*>(stock.data()),std::streamsize(count*sizeof(stock[0]))));
    for(const auto& v:stock) CHECK(v.u>=0 && v.u<=1);          // the mark is none of its own
    auto m=stock;
    m.resize(count+6);                                          // something behind it: the covers of the core
    for(int k=0;k<6;++k) m[count+k].part=70;
    CHECK(DeckLever::map(m) && PitchLever::map(m));
    unsigned shell=count;
    CHECK(DeckMesh::split(m,shell));
    const unsigned more=shell-count;
    CHECK(more>0 && more<=DeckMesh::room && more%3==0 && m.size()==size_t(count+6+more));
    for(int k=0;k<6;++k) CHECK(m[shell+k].part==70);
    unsigned goes=0;
    double area[2]{},was=0;
    const auto size=[](const PurgeMount::Vertex* v){const Vec n=cross(minus(v[1].pos,v[0].pos),minus(v[2].pos,v[0].pos));return .5*std::sqrt(double(dot(n,n)));};
    for(unsigned t=0;t<shell/3;++t){
        const auto* v=&m[size_t(t)*3];
        const bool on=v[0].u>4;
        for(int k=0;k<3;++k){
            CHECK((v[k].u>4)==on && finite(v[k].pos) && std::abs(dot(v[k].normal,v[k].normal)-1)<.05f);
            CHECK(!on || std::abs(v[k].pos.x)>.299f && std::abs(v[k].pos.x)<.4991f && v[k].pos.y>DeckMesh::cut-.0006f && v[k].pos.z>-.0221f && v[k].pos.z<.3558f);
        }
        goes+=on;
        if(t<count/3) for(int k=0;k<3;++k) if(!on) break;
        area[on]+=size(v);
    }
    for(unsigned t=0;t<count/3;++t) was+=size(&stock[size_t(t)*3]);
    CHECK(goes>DeckMesh::moved);
    // Nothing of the cabin is lost in the cut: with the pieces that close it left out there is as much of it as before.
    double closing=0;
    unsigned first=shell;                                       // the closing pieces come last: 2*(9 faces and 34 bars)
    {
        constexpr unsigned faces=2*(4+4+2+2+2+2+2+2),bars=2*34*10;
        first=shell-3*(faces+bars);
        for(unsigned t=first/3;t<shell/3;++t) closing+=size(&m[size_t(t)*3]);
    }
    CHECK(std::abs(area[0]+area[1]-closing-was)<1e-3*was);
    // And what closes it stays inside the body as it is seen from above, whose corner in front is cut off: nothing stands out of it.
    for(unsigned i=first;i<shell;++i){
        const Vec p=m[i].pos;
        const float edge=p.z<.3134f?.3024f:p.z<.3533f?.3024f+.634f*(p.z-.3134f):.3277f+.9f*(p.z-.3533f);
        if(std::abs(p.x)<edge-.0002f || std::abs(p.x)>.4985f || p.y>.5097f || p.y<DeckMesh::cut-.0001f || p.z<-.0217f || p.z>.3554f){
            std::printf("a closing piece stands out at %.4f %.4f %.4f\n",p.x,p.y,p.z);
            CHECK(false);
        }
    }
    // Left and right are each other's mirror: as many that go.
    int sides[2]{};
    for(unsigned t=0;t<shell/3;++t) if(m[size_t(t)*3].u>4) ++sides[m[size_t(t)*3].pos.x>0];
    std::printf("on the slabs: %d at the left, %d at the right, %u triangles more\n",sides[0],sides[1],more/3);
    CHECK(sides[0]>4000 && sides[1]>4000);
    // A look straight down into the bay of a deck at its innermost place meets something: no hole beside it.
    for(const float s:{-1.f,1.f}) for(float x=.300f;x<.4975f;x+=.004f) for(float z=-.020f;z<.353f;z+=.006f){
        bool floor=false;
        const float px=s*x;
        for(unsigned t=0;t<shell/3 && !floor;++t){
            const auto* v=&m[size_t(t)*3];
            const float go=v[0].u>4?-s*DeckSlide::in:0;
            const auto side=[&](int a,int b){return (v[b].pos.x+go-v[a].pos.x-go)*(z-v[a].pos.z)-(v[b].pos.z-v[a].pos.z)*(px-v[a].pos.x-go);};
            if(std::max({v[0].pos.y,v[1].pos.y,v[2].pos.y})<DeckMesh::cut-.001f) continue;
            const float a=side(0,1),b=side(1,2),c=side(2,0);
            floor=a>=0 && b>=0 && c>=0 && a+b+c>1e-9f || a<=0 && b<=0 && c<=0 && a+b+c<-1e-9f;
        }
        if(!floor){std::printf("a hole at x %.3f z %.3f\n",px,z);CHECK(floor);}
    }
    // With the covers of the core behind it, as Cockpit::open has it: their u says other things, and none of them is a mark.
    {
        auto whole=stock;
        unsigned end=count;
        if(CoreCover::append(whole)){
            for(size_t k=count;k<whole.size();++k) CHECK(!(whole[k].u>7 && whole[k].u<10 && (whole[k].part<8 || whole[k].part>18) && whole[k].part<96));
            const size_t covers=whole.size()-count;
            CHECK(DeckMesh::split(whole,end) && end==shell && whole.size()==shell+covers);
        }else std::puts("no covers");
    }
    // Another cabin stays as it is: a corner that has left the deck, once of its body and once of what stands on it.
    for(const unsigned t:{19414u,42363u}){
        auto other=stock;
        other[size_t(t)*3].pos.y+=1;
        const auto kept=other;
        unsigned end=count;
        CHECK(!DeckMesh::split(other,end) && end==count && other.size()==kept.size() && !std::memcmp(other.data(),kept.data(),kept.size()*sizeof(kept[0])));
    }
    auto other=stock;
    other[3*32000].pos.y+=1;
    CHECK(!DeckLever::map(other));
    std::puts("PASS mesh");
}
}
int main(int argc,char** argv){
    lever();
    slide();
    place();
    room();
    hands();
    file();
    if(argc>1) mesh(argv[1]);
    std::puts("deck_slide: ok");
}
