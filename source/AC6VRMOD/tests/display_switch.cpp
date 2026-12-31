// The button DISPLAY below the centre display (display_switch.hpp): what pushes it, what does not, its mesh, and how the outside comes and goes behind the display.
//   display_switch [cockpit.ac6mesh]
#include "display_switch.hpp"
#include "deck_pick.hpp"
#include "finger_point.hpp"
#include "master_lever.hpp"
#include "option_pad.hpp"
#include "panel_buttons.hpp"
#include "pause_settings.hpp"
#include "view_choice.hpp"
#include "voice_panel.hpp"
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace ac6;
#define CHECK(x) do{if(!(x)){std::cout<<"FAILED line "<<__LINE__<<": " #x<<std::endl;std::exit(1);}}while(false)

namespace {
constexpr float frame=1/90.f;
struct Bench {
    DisplaySwitch button;
    GlovePose pose[2];
    bool setting{},live=true;
    int pushes{},felt[2]{};
    static GlovePose open(){
        HandInput h;
        h.tracked=h.oriented=h.force=true;h.pressure=.04f;
        GlovePose g;
        g.update(h,{{0,0,0,1},{0,0,-2}});
        return g;
    }
    Bench(){for(int i=0;i<2;++i){pose[i]=open();away(i);}}
    void away(int i){pose[i].visible=true;pose[i].basis.position={i?.30f:-.10f,1.3f,-.3f};}
    // digit: 0..1 index, 2..3 thumb. The thumb works it only where no index finger points.
    void at(int digit,Vec p){
        auto& g=pose[digit%2];
        if(digit>=2) g.index=.9f;
        const Vec tip=digit<2?Ignition::fingertip(g,digit%2):AuxSwitches::thumbtip(g,digit%2);
        g.basis.position=plus(g.basis.position,minus(p,tip));
    }
    void step(){
        const bool was=button.through;
        button.update(pose,frame,live,setting);
        button.swing(frame);
        const float in=button.in();
        CHECK(in>=-1e-6f && in<=DisplaySwitch::high-DisplaySwitch::stop+1e-6f);
        // The setting follows a picture later, as the add-on does it.
        const int to=button.take();
        CHECK((to>=0)==(button.by>=0) && (to<0 || to==int(button.through)));
        if(to>=0){CHECK((to==1)!=was);setting=to==1;++pushes;++felt[button.by];}
        else CHECK(button.through==setting);
    }
    void go(int digit,Vec from,Vec to,int n=12){for(int k=0;k<=n;++k){at(digit,plus(from,scale(minus(to,from),float(k)/float(n))));step();}}
    void leave(int digit){away(digit%2);if(digit>=2) pose[digit%2].index=open().index;step();}
    void push(int digit,Vec way={0,0,1},float deep=.012f){
        const Vec t=button.tip();
        go(digit,minus(t,scale(way,.08f)),plus(t,scale(way,deep)),50);
        go(digit,plus(t,scale(way,deep)),minus(t,scale(way,.08f)),50);
        leave(digit);
    }
};

void hands(){
    for(int digit=0;digit<4;++digit){
        // One change for each push, in and out again. In between nothing springs: in it stays in, out it stays out.
        Bench b;
        for(int n=1;n<=6;++n){
            b.push(digit);
            CHECK(b.pushes==n && b.setting==(n%2==1) && b.felt[digit%2]==n && !b.felt[1-digit%2]);
            for(int k=0;k<90;++k) b.step();
            CHECK(b.pushes==n && !b.button.busy(digit%2) && std::abs(b.button.in()-(n%2?DisplaySwitch::high-DisplaySwitch::low:0))<1e-6f);
        }
        // Fast and slow, just deep enough and far through the plate, to either side of its middle, and slanted. As it stands out and pushed in.
        for(const bool was:{false,true}){
            const auto with=[&](auto&& work){Bench c;c.setting=was;for(int k=0;k<30;++k) c.step();work(c);CHECK(c.pushes==1 && c.setting!=was);};
            for(const float deep:{.005f,.012f,.030f,.055f}) with([&](Bench& c){c.push(digit,{0,0,1},deep);});
            for(const Vec way:{Vec{.33f,0,.944f},Vec{-.33f,0,.944f},Vec{0,.33f,.944f},Vec{0,-.33f,.944f}}) with([&](Bench& c){c.push(digit,way);});
            for(const Vec off:{Vec{.009f,0,0},Vec{-.009f,0,0},Vec{0,.009f,0},Vec{0,-.009f,0}}) with([&](Bench& c){
                const Vec at_=plus(c.button.tip(),off);
                c.go(digit,plus(at_,{0,0,-.08f}),plus(at_,{0,0,.012f}),40);c.go(digit,plus(at_,{0,0,.012f}),plus(at_,{0,0,-.08f}),40);
            });
            for(const int n:{2,6,300}) with([&](Bench& c){
                const Vec at_=c.button.tip();
                c.go(digit,plus(at_,{0,0,-.08f}),plus(at_,{0,0,.020f}),n);c.go(digit,plus(at_,{0,0,.020f}),plus(at_,{0,0,-.08f}),n);
            });
            // Back and forth behind its face without coming out: once. Out in front of it and in again: twice.
            with([&](Bench& c){
                const Vec at_=c.button.tip();
                c.go(digit,plus(at_,{0,0,-.05f}),plus(at_,{0,0,.020f}));
                for(int n=0;n<8;++n) c.go(digit,plus(at_,{0,0,n%2?.001f:.020f}),plus(at_,{0,0,n%2?.020f:.001f}),10);
                CHECK(c.pushes==1);
                c.leave(digit);
            });
            Bench c;c.setting=was;
            for(int k=0;k<30;++k) c.step();
            c.push(digit);c.push(digit);
            CHECK(c.pushes==2 && c.setting==was);
        }
        // Under the finger it is seen going in, down to its stop, and it does not come out through the finger that goes back.
        for(const bool was:{false,true}){
            Bench c;c.setting=was;
            for(int k=0;k<30;++k) c.step();
            const Vec at_=c.button.tip(),free_=DisplaySwitch::face(DisplaySwitch::high);
            c.go(digit,plus(at_,{0,0,-.05f}),plus(at_,{0,0,.001f}),40);
            CHECK(!c.pushes);
            const float rest_=was?DisplaySwitch::high-DisplaySwitch::low:0.f;
            CHECK(c.button.in()>rest_ && c.button.in()<rest_+.004f);
            c.go(digit,plus(at_,{0,0,.001f}),plus(at_,{0,0,.020f}),40);
            CHECK(c.pushes==1 && std::abs(c.button.in()-(DisplaySwitch::high-DisplaySwitch::stop))<1e-6f);
            for(int k=0;k<=80;++k){
                const Vec p=plus(at_,{0,0,.020f-.0006f*float(k)});
                c.at(digit,p);c.step();
                if(p.z>free_.z) CHECK(c.button.in()>=std::min(p.z-free_.z,DisplaySwitch::high-DisplaySwitch::stop)-1e-5f);
            }
            for(int k=0;k<30;++k) c.step();
            CHECK(c.pushes==1 && std::abs(c.button.in()-(was?0:DisplaySwitch::high-DisplaySwitch::low))<1e-6f);
        }
        // By over the plate 35 mm in front of it, beside it, and along the plate against its side: nothing. It is pushed in, not over.
        {
            Bench c;
            const Vec s=DisplaySwitch::socket;
            c.go(digit,plus(s,{-.08f,.02f,-.036f}),plus(s,{.08f,-.02f,-.036f}),30);
            c.go(digit,plus(s,{.08f,0,-.036f}),plus(s,{.028f,.04f,-.036f}));
            c.go(digit,plus(s,{.028f,.04f,-.012f}),plus(s,{.028f,-.04f,-.012f}),30);
            CHECK(!c.pushes);
            c.leave(digit);
            c.go(digit,plus(s,{0,.05f,-.08f}),plus(s,{0,.05f,-.010f}),20);
            for(int n=0;n<6;++n) c.go(digit,plus(s,{0,n%2?-.05f:.05f,-.010f}),plus(s,{0,n%2?.05f:-.05f,-.010f}),n<4?40:8);
            CHECK(!c.pushes);
        }
        // A hand that has something else goes by, and does not push it the moment it is free again.
        {
            Bench c;
            c.button.taken[digit%2]=true;
            c.push(digit);
            CHECK(!c.pushes);
            const Vec t=c.button.tip();
            c.go(digit,plus(t,{0,0,-.05f}),plus(t,{0,0,.010f}));
            c.button.taken[digit%2]=false;
            c.go(digit,plus(t,{0,0,.010f}),plus(t,{0,-.02f,.012f}));
            CHECK(!c.pushes);
            c.leave(digit);c.push(digit);
            CHECK(c.pushes==1);
        }
        // At the lever below it only the thumb is off.
        {
            Bench c;
            c.button.grips[digit%2]=true;
            c.push(digit);
            CHECK(c.pushes==(digit<2));
        }
        // Not while the cabin takes nothing, not by a hand that comes out of nowhere on it, not by a lost one.
        {
            Bench c;
            c.live=false;c.push(digit);CHECK(!c.pushes);
            c.live=true;
            const Vec t=c.button.tip();
            c.at(digit,plus(t,{0,0,.003f}));c.step();c.step();
            c.go(digit,plus(t,{0,0,.003f}),plus(t,{0,0,.012f}));
            CHECK(!c.pushes);
            c.leave(digit);
            c.pose[digit%2].visible=false;
            for(int k=0;k<20;++k){c.at(digit,plus(t,{0,0,-.02f+.002f*float(k)}));c.step();}
            CHECK(!c.pushes);
        }
    }
    // Two fingers at once are one push, and the second one that comes while the first still holds it is none.
    {
        Bench c;
        const Vec t=c.button.tip();
        for(int k=0;k<=60;++k){for(const int d:{0,1}) c.at(d,plus(t,{0,0,-.05f+.001f*float(k)}));c.step();}
        CHECK(c.pushes==1);
        c.leave(1);
        c.go(1,plus(t,{0,0,-.05f}),plus(t,{0,0,.012f}),40);
        CHECK(c.pushes==1);
    }
    // Another place that changes the setting (the menu) moves the button, and nothing is told back.
    Bench b;
    b.setting=true;b.step();
    CHECK(b.button.through && !b.pushes && b.button.take()==-1);
    for(int k=0;k<30;++k) b.step();
    CHECK(std::abs(b.button.in()-(DisplaySwitch::high-DisplaySwitch::low))<1e-6f);
    b.setting=false;
    float was=b.button.in();
    int n=0;
    for(;b.button.in()>1e-6f;++n){b.step();CHECK(b.button.in()<=was);was=b.button.in();CHECK(n<20);}
    CHECK(n>2 && n<8);
}

// The controls around it leave it alone, and it leaves them alone.
void neighbours(){
    const Vec here=DisplaySwitch::socket;
    const auto gap=[&](Vec p){const Vec d=minus(p,here);return std::sqrt(dot(d,d));};
    CHECK(gap(VoicePanel::socket)>.09f && gap(VoicePanel::knob)>.09f && gap(MasterLever::socket)>.09f);
    for(int k=0;k<9;++k) CHECK(gap(OptionPad::face(k))>.09f);
    for(int k=0;k<PanelButtons::Count;++k) CHECK(gap(PanelButtons::face(k))>.09f);
    DeckPick deck;
    CHECK(gap(deck.tip())>.09f);
    // A finger that goes out at it would push it (FingerPoint), from every side, however it stands. One on its way beside it would not.
    for(const float out_:{DisplaySwitch::high,DisplaySwitch::low}) for(const Vec from:{Vec{0,0,-.09f},Vec{.03f,.03f,-.07f},Vec{-.03f,-.03f,-.07f}}){
        const Vec e=DisplaySwitch::face(out_);
        const Vec way[]{plus(e,from),plus(e,{0,0,.002f})},beside[]{plus(plus(e,from),{.07f,0,0}),plus(e,{.07f,0,.002f})};
        CHECK(FingerPoint::meets(way,0) && !FingerPoint::meets(beside,0));
    }
}

void glass(){
    DisplayGlass g;
    for(int k=0;k<200;++k) g.step(false,frame);
    CHECK(g.amount==0);
    int n=0;
    for(;g.amount<1;++n){const float was=g.amount;g.step(true,frame);CHECK(g.amount>was && n<60);}
    CHECK(n>=15 && n<=25);
    g.step(true,0);g.step(true,NAN);CHECK(g.amount==1);
    for(n=0;g.amount>0;++n){g.step(false,frame);CHECK(n<60);}
    // Where it is in the picture: a square 1 m in front of an eye that sees 45 degrees to every side.
    const float lens[4]{-1,1,1,-1};
    const Vec eye{},r{1,0,0},u{0,1,0},f{0,0,1};
    const auto box=[&](std::initializer_list<Vec> c){return DisplayGlass::place(std::span<const Vec>(c.begin(),c.size()),eye,r,u,f,lens,1000,1000);};
    CHECK((box({{-.1f,-.1f,1},{.1f,-.1f,1},{.1f,.1f,1},{-.1f,.1f,1}})==std::array<long,4>{448,448,552,552}));
    CHECK((box({{-3,-.1f,1},{-2,-.1f,1},{-2,.1f,1}})[2]==0));                // left of the picture: nothing to copy
    CHECK((box({{-3,-3,1},{3,3,1}})==std::array<long,4>{0,0,1000,1000}));    // more than the picture
    CHECK((box({{-.1f,-.1f,1},{.1f,.1f,-.1f}})==std::array<long,4>{0,0,1000,1000}));     // a corner behind the eye: all of it
    CHECK((box({})==std::array<long,4>{0,0,1000,1000}) && (box({{NAN,0,1}})==std::array<long,4>{0,0,1000,1000}));
}

// The same value in the cabin, in VR MENU and in the launcher, normal first.
void setting(){
    const auto& one=viewchoice::all()[viewchoice::SeeThrough];
    CHECK(std::string(one.name)=="SEE_THROUGH" && std::wstring(one.env)==L"AC6VR_SEE_THROUGH" && one.first==0 && one.most==1);
    CHECK(options::choiceOf(options::SeeThrough)==viewchoice::SeeThrough);
    for(const bool ja:{false,true}){
        const auto w=options::words(options::SeeThrough,ja);
        CHECK(!w.name.empty() && !w.at[0].empty() && !w.at[1].empty() && w.at[0]!=w.at[1] && w.at[2].empty() && !w.help.empty());
        const auto normal=options::told(options::SeeThrough,0,ja),through=options::told(options::SeeThrough,1,ja);
        CHECK(normal && through && normal.count==2 && through.count==2 && normal.at==0 && through.at==1 && normal.value!=through.value && normal.code==L"DISPLAY");
    }
}

// The plate that is longer: its three faces are whole, look the way they did, and have the paint of the stock plate where that stood: the shade round the two
// heads is round the two heads, and nothing of it is beside them.
void plate(const std::vector<PurgeMount::Vertex>& all,const std::vector<PurgeMount::Vertex>& shown,unsigned count,unsigned shell){
    std::vector<size_t> tris(std::begin(DisplaySwitch::plate),std::end(DisplaySwitch::plate));
    for(unsigned i=count;i<shell;i+=3) tris.push_back(i/3);
    const auto cross_=[](const PurgeMount::Vertex* v){return cross(minus(v[1].pos,v[0].pos),minus(v[2].pos,v[0].pos));};
    double area=0,was=0;
    for(const unsigned p:DisplaySwitch::plate){
        PurgeMount::Vertex v[3]{all[3*p],all[3*p+1],all[3*p+2]};
        for(auto& q:v) if(DisplaySwitch::atSlot(q)) q.pos.x+=DisplaySwitch::shorter;
        const Vec c=cross_(v);was+=std::sqrt(dot(c,c));
    }
    for(const size_t p:tris){
        const auto* v=&shown[3*p];
        const Vec c=cross_(v);
        area+=std::sqrt(dot(c,c));
        CHECK(dot(c,cross_(&all[3*size_t(DisplaySwitch::plate[0])]))>=0);     // none is turned over
        for(int k=0;k<3;++k){
            const float x=v[k].pos.x,stock=DisplaySwitch::across(x);
            CHECK(v[k].part==5 && x>=-.3198f && x<=-.1614f+DisplaySwitch::shorter && v[k].v>.5820f && v[k].v<.5985f && std::abs(v[k].u-DisplaySwitch::paint(stock))<1e-6f);
            CHECK(v[k].normal.z<-.68f);
        }
        // Within one piece the paint goes evenly: it lies in one of the three parts.
        const float low=std::min({v[0].pos.x,v[1].pos.x,v[2].pos.x}),high=std::max({v[0].pos.x,v[1].pos.x,v[2].pos.x}),mid=.5f*(low+high);
        CHECK(std::abs(DisplaySwitch::across(mid)-.5f*(DisplaySwitch::across(low)+DisplaySwitch::across(high)))<1e-5f);
    }
    CHECK(std::abs(area/was-1)<1e-4);
    // The paint of the stock plate goes by the same line, and both heads with their shade (12.7 mm round) are where it is untouched.
    for(const unsigned p:DisplaySwitch::plate) for(int k=0;k<3;++k) CHECK(std::abs(all[3*p+k].u-DisplaySwitch::paint(all[3*p+k].pos.x))<2.5e-4f);
    for(float x=-.319f;x<DisplaySwitch::socket.x+.0129f;x+=.001f) CHECK(DisplaySwitch::across(x)==x);
    for(float x=DisplaySwitch::plain;x<-.1618f+DisplaySwitch::shorter;x+=.001f) CHECK(DisplaySwitch::across(x)>=DisplaySwitch::plain && DisplaySwitch::across(x)<=-.1617f);
}

void mesh(const char* path){
    std::ifstream in(path,std::ios::binary);
    char tag[8]{};
    unsigned count=0;
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&count),4) && count==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> all(count);
    CHECK(in.read(reinterpret_cast<char*>(all.data()),std::streamsize(sizeof(all[0])*count)));
    auto shown=all;
    // Something stands behind the cabin already (DeckMesh, LeverLock): it stays behind what is added.
    const PurgeMount::Vertex other_{{7,7,7},{},0,0,1};
    shown.insert(shown.end(),3,other_);
    unsigned shell=count;
    CHECK(DisplaySwitch::map(shown,shell) && shell>count && shell<=count+DisplaySwitch::room && (shell-count)%3==0 && shown.size()==size_t(shell)+3 && shown[shell].pos.x==7);
    plate(all,shown,count,shell);
    const auto isPlate=[](size_t i){return std::ranges::count(DisplaySwitch::plate,unsigned(i/3))>0;};
    unsigned heads=0,moved=0;
    float front=0,left=1;
    for(size_t i=0;i<all.size();++i){
        const auto& v=shown[i];
        if(isPlate(i)){moved+=DisplaySwitch::atSlot(all[i]);continue;}
        if(v.part==float(DisplaySwitch::part)){
            ++heads;
            CHECK(all[i].part==5 && v.pos.x==all[i].pos.x && v.pos.y==all[i].pos.y);
            CHECK(std::abs(v.pos.z-DisplaySwitch::face(DisplaySwitch::high).z)<1e-6f || std::abs(v.pos.z-DisplaySwitch::socket.z-.0015f)<1e-6f);
            front=std::max(front,DisplaySwitch::socket.z-v.pos.z);
        }else if(v.pos.x!=all[i].pos.x){
            ++moved;
            CHECK(v.part==5 && std::abs(v.pos.x-all[i].pos.x-DisplaySwitch::shorter)<1e-6f && v.pos.y==all[i].pos.y && v.pos.z==all[i].pos.z);
            left=std::min(left,v.pos.x);
        }else CHECK(v.part==all[i].part && v.pos.y==all[i].pos.y && v.pos.z==all[i].pos.z);
    }
    CHECK(heads==3*34 && moved==DisplaySwitch::slotEnds && std::abs(front-DisplaySwitch::high)<1e-6f);
    // SEE-THROUGH ends before it (glassWord in display_glass.hpp: 10 letters of 132 and the hyphen of 92 by 4.6 mm for 112, from x = -171 mm on).
    const float words=-.171f+(10*132+92-20)*4.6e-3f/112;
    CHECK(left-words>.003f && left-words<.006f);
    // No corner of a triangle of the slot's end is left behind: nothing between is torn.
    const auto near_=[](Vec a,Vec b){const Vec d=minus(a,b);return dot(d,d)<1e-10f;};
    std::vector<size_t> ends;
    for(size_t i=0;i<all.size();++i) if(DisplaySwitch::atSlot(all[i]) && i>=DisplaySwitch::slotFirst && i<DisplaySwitch::slotLast) ends.push_back(i);
    for(size_t i=0;i<all.size();++i) if(all[i].part==5 && !isPlate(i) && shown[i].pos.x==all[i].pos.x) for(size_t k:ends) CHECK(!near_(all[i].pos,all[k].pos));
    auto again=shown;
    unsigned end=shell;
    CHECK(!DisplaySwitch::map(again,end) && end==shell && again.size()==shown.size());             // not twice
    end=count;
    auto other=all;
    other[DisplaySwitch::first+5].pos.x+=.03f;
    CHECK(!DisplaySwitch::map(other,end) && other[DisplaySwitch::first].part==5);
    other.resize(100);
    CHECK(!DisplaySwitch::map(other,end));
}
}

int main(int argc,char** argv){
    hands();neighbours();glass();setting();
    if(argc>1) mesh(argv[1]);
    std::cout<<"passed\n";
    return 0;
}
