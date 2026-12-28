// The lever of the volume of everything (master_lever.hpp, master_volume.hpp) and what the left panel keeps (panel_memory.hpp).
//   master_volume [cockpit.ac6mesh] [scratch folder]
#include "master_lever.hpp"
#include "master_volume.hpp"
#include "option_pad.hpp"
#include "option_words.hpp"
#include "panel_buttons.hpp"
#include "panel_memory.hpp"
#include "switch_magnet.hpp"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <set>

using namespace ac6;
namespace mv=mastervolume;
#define CHECK(x) do{if(!(x)){std::cout<<"FAILED line "<<__LINE__<<": " #x<<std::endl;std::exit(1);}}while(false)

namespace {
constexpr float frame=1/90.f;
const Vec up=VoicePanel::up,out=VoicePanel::out;
struct Hands {
    GlovePose pose[2];
    static GlovePose open(){
        HandInput h;
        h.tracked=h.oriented=h.force=true;h.pressure=.04f;
        GlovePose g;
        g.update(h,{{0,0,0,1},{0,0,-2}});
        return g;
    }
    Hands(){for(int i=0;i<2;++i){pose[i]=open();away(i);}}
    void away(int i){pose[i].visible=true;pose[i].basis.position={i?.30f:-.10f,1.3f,-.3f};}
    // digit: 0..1 index, 2..3 thumb
    void at(int digit,Vec p){
        auto& g=pose[digit%2];
        if(digit>=2) g.index=.9f;      // the thumb works it only where no index finger points
        const Vec tip=digit<2?Ignition::fingertip(g,digit%2):AuxSwitches::thumbtip(g,digit%2);
        g.basis.position=plus(g.basis.position,minus(p,tip));
    }
};
struct Bench {
    MasterLever lever;
    VoicePanel voice;
    Hands hands;
    Vec held{};         // so far the hands come from the real ones, for the index finger (HandStop)
    int moves=0,felt[2]{};
    void step(bool live=true){
        const int was=lever.place;
        Hands seen=hands;
        for(int i=0;i<2;++i){voice.held[i]=lever.held[i]=held;seen.pose[i].basis.position=plus(seen.pose[i].basis.position,held);}
        voice.update(seen.pose,frame,live);
        lever.update(seen.pose,frame,live && voice.digit()<0);
        lever.swing(frame);
        CHECK(std::abs(lever.place-was)<=1 && lever.place>=-1 && lever.place<=1);
        CHECK((lever.by>=0)==(lever.place!=was));
        moves+=lever.place!=was;
        if(lever.by>=0) ++felt[lever.by];
    }
    void go(int digit,Vec from,Vec to,int n=12){for(int k=0;k<=n;++k){hands.at(digit,plus(from,scale(minus(to,from),float(k)/float(n))));step();}}
    // In from the front, along the panel, and out again.
    void push(int digit,float way,float x=0){
        const Vec tip=plus(lever.tip(),{x,0,0}),end=plus(tip,scale(up,way));
        go(digit,plus(tip,scale(out,.07f)),tip);
        go(digit,tip,end);
        go(digit,end,plus(end,scale(out,.07f)));
        hands.away(digit%2);step();
    }
};

// A thumb is where the real one is, however far its index finger is held off.
void heldOff(){
    for(int digit=2;digit<4;++digit) for(Vec off:{Vec{0,.03f,0},Vec{.02f,0,.02f},Vec{-.03f,.01f,0}}){
        Bench b;
        b.held=off;
        b.push(digit,.016f);
        CHECK(b.lever.place==1 && b.moves==1);
        const auto tip=b.voice.tip();
        b.go(digit,plus(tip,scale(out,.07f)),tip);
        b.go(digit,tip,plus(tip,scale(up,.016f)));
        CHECK(b.voice.enabled && b.moves==1);
    }
}

void lever(){
    for(int digit=0;digit<4;++digit){
        Bench b;
        CHECK(b.lever.place==0 && !b.lever.moved);
        b.push(digit,.016f);
        CHECK(b.lever.place==1 && b.moves==1 && b.felt[digit%2]==1 && b.lever.moved && !b.lever.busy());
        b.push(digit,.016f);                            // against its end
        CHECK(b.lever.place==1 && b.moves==1);
        for(int k=0;k<200;++k) b.step();                // nobody there: it stays, no spring
        CHECK(b.lever.place==1 && b.lever.shown==1);
        // One long push down the whole way stops upright.
        b.push(digit,-.060f);
        CHECK(b.lever.place==0 && b.moves==2);
        b.push(digit,-.060f);
        CHECK(b.lever.place==-1 && b.moves==3);
        b.push(digit,-.060f);
        CHECK(b.lever.place==-1 && b.moves==3);
        b.push(digit,.060f);
        CHECK(b.lever.place==0 && b.moves==4);
        b.push(digit,.006f);                            // too short
        CHECK(b.lever.place==0 && b.moves==4);
        b.push(digit,-.016f);
        CHECK(b.lever.place==-1 && b.moves==5 && b.felt[digit%2]==5);
        CHECK(!b.voice.enabled && b.voice.volume==.65f);
    }
    // A hand with a finger in a start-up switch goes by, the other one does not.
    for(int digit=0;digit<4;++digit){
        Bench b;
        b.lever.taken[digit%2]=true;
        b.push(digit,.025f);
        b.push(digit,-.025f);
        CHECK(b.moves==0 && b.lever.place==0);
        b.push(digit^1,.025f);
        CHECK(b.moves==1 && b.lever.place==1);
        b.lever.taken[digit%2]=false;
        b.push(digit,-.025f);
        CHECK(b.moves==2 && b.lever.place==0);
    }
    // Up and down without letting go: against its end nothing, and back past where the finger has taken it, one place.
    {
        Bench b;
        b.lever.put(1);
        CHECK(b.lever.shown==1 && !b.lever.moved);
        const Vec t=b.lever.tip();
        b.go(0,plus(t,scale(out,.07f)),t);b.go(0,t,plus(t,scale(up,.020f)));
        CHECK(b.lever.place==1);
        b.go(0,plus(t,scale(up,.020f)),plus(t,scale(up,-.006f)));
        CHECK(b.lever.place==1);
        b.go(0,plus(t,scale(up,-.006f)),plus(t,scale(up,-.050f)),30);
        CHECK(b.lever.place==0 && b.moves==1);
    }
    // Hands that appear on it, come through the panel, are lost, are closed, or a cabin that does not listen: nothing.
    {
        Bench b;
        const Vec t=b.lever.tip();
        b.hands.at(0,t);b.step();b.go(0,t,plus(t,scale(up,.02f)));
        CHECK(!b.moves);
        b.hands.away(0);b.step();
        b.go(0,plus(t,scale(out,-.08f)),t);b.go(0,t,plus(t,scale(up,.02f)));
        CHECK(!b.moves);
        b.hands.away(0);b.step();
        b.go(0,plus(t,scale(out,.07f)),t);
        CHECK(b.lever.busy());
        b.hands.pose[0].visible=false;b.step();
        CHECK(!b.lever.busy());
        b.hands.pose[0].visible=true;b.go(0,t,plus(t,scale(up,.02f)));
        CHECK(!b.moves);
        b.hands.away(0);b.step();
        b.go(0,plus(t,scale(out,.07f)),t);b.hands.pose[0].index=.8f;b.hands.pose[0].grip=2;b.go(0,t,plus(t,scale(up,.02f)));
        CHECK(!b.moves);
        b.hands.pose[0]=Hands::open();b.hands.away(0);b.step();
        for(int k=0;k<=12;++k){b.hands.at(0,plus(t,scale(out,.07f*float(12-k)/12)));b.step(false);}
        for(int k=0;k<=12;++k){b.hands.at(0,plus(t,scale(up,.02f*float(k)/12)));b.step(false);}
        CHECK(!b.moves);
    }
    // The neighbours. COM both ways and VOL from end to end leave it alone, in each of its places.
    for(int place:{-1,0,1}) for(int digit=0;digit<4;++digit){
        Bench b;
        b.lever.put(place);
        for(int k=0;k<4;++k){
            const Vec t=b.voice.tip(),end=plus(t,scale(up,b.voice.enabled?-.016f:.016f));
            const bool was=b.voice.enabled;
            b.go(digit,plus(t,scale(out,.07f)),t);b.go(digit,t,end);b.go(digit,end,plus(end,scale(out,.07f)));
            CHECK(b.voice.enabled!=was);
            b.hands.away(digit%2);b.step();
        }
        const Vec k=VoicePanel::knob;
        const auto round=[&](float a){return plus(k,plus(Vec{-.012f*std::sin(a),0,0},scale(up,.012f*std::cos(a))));};
        b.go(digit,plus(round(0),scale(out,.07f)),round(0));
        for(float a=0;a<3;a+=.05f){b.hands.at(digit,round(a));b.step();}
        CHECK(b.voice.volume<.65f && b.voice.digit()==digit);
        b.go(digit,round(3),plus(round(3),{-.06f,0,0}),20);
        CHECK(!b.moves && b.lever.place==place);
        // Every other button of the desk, straight in and out.
        b.hands.away(digit%2);b.step();
        for(Vec p:Ignition::buttons){b.go(digit,plus(p,scale(out,.08f)),p);b.go(digit,p,plus(p,scale(out,.08f)));}
        for(int n=0;n<PanelButtons::Count;++n){const Vec p=PanelButtons::face(n);b.go(digit,plus(p,scale(out,.08f)),p);b.go(digit,p,plus(p,scale(out,.08f)));}
        CHECK(!b.moves && b.lever.place==place);
    }
    // The glove settles on the nearer of the two.
    {
        MasterLever m;VoicePanel v;
        CHECK(m.tip().x-v.tip().x>.030f);
        for(bool near_:{false,true}){
            GlovePose g[2]{Hands::open(),Hands::open()};
            g[1].visible=false;
            const Vec goal=plus(near_?m.tip():v.tip(),{0,.006f,0});
            g[0].basis.position=plus(g[0].basis.position,minus(goal,Ignition::fingertip(g[0],0)));
            const auto first=g[0];
            SwitchMagnet magnet;
            const Vec none[2]{};
            for(int k=0;k<40;++k){g[0]=first;magnet.update(g,frame,none,&v,&m);}
            const Vec now=Ignition::fingertip(g[0],0),before=minus(goal,near_?m.tip():v.tip()),left=minus(now,near_?m.tip():v.tip());
            CHECK(dot(left,left)<dot(before,before)*.5f);
        }
    }
    // To the eye: to either side by the same, 8 to 12 mm at its end, over in less than a tenth of a second.
    {
        MasterLever m;
        const Vec mid=m.tip();
        m.place=1;const Vec high=m.tip();m.place=-1;const Vec low=m.tip();
        const float a=std::sqrt(dot(minus(high,mid),minus(high,mid))),b=std::sqrt(dot(minus(low,mid),minus(low,mid)));
        CHECK(std::abs(a-b)<1e-5f && a>.008f && a<.012f && dot(minus(high,mid),up)>0 && dot(minus(low,mid),up)<0);
        CHECK(m.shown==0);
        int n=0;
        while(m.shown!=-1 && n<100){m.swing(frame);++n;}
        CHECK(n>=3 && n<=9 && m.angle()==-MasterLever::lean);
        m.swing(0);m.swing(-1);m.swing(NAN);
        CHECK(m.shown==-1);
    }
}

void mesh(const char* path){
    std::ifstream in(path,std::ios::binary);
    char tag[8]{};
    unsigned count=0;
    CHECK(in.read(tag,8) && in.read(reinterpret_cast<char*>(&count),4) && count==PurgeMount::stockVertices);
    std::vector<PurgeMount::Vertex> all(count);
    CHECK(in.read(reinterpret_cast<char*>(all.data()),std::streamsize(sizeof(all[0])*count)));
    auto shown=all;
    CHECK(OptionPad::map(shown) && PanelButtons::map(shown) && MasterLever::map(shown));
    unsigned n=0;
    float high=0;
    for(size_t i=0;i<shown.size();++i) if(shown[i].part==float(MasterLever::part)){
        ++n;
        CHECK(all[i].part==0);
        high=std::max(high,dot(minus(all[i].pos,MasterLever::socket),out));
    }
    CHECK(n==3*108 && std::abs(high-MasterLever::length)<.0002f);
    auto again=shown;
    CHECK(!MasterLever::map(again));                    // not twice, and not on another mesh
    auto other=all;
    other[3*32200].pos.x+=.01f;
    CHECK(!MasterLever::map(other));
    other.resize(100);
    CHECK(!MasterLever::map(other));
}

struct Engine {
    static inline float value=1;
    static inline int calls=0,answer=1;
    static inline bool up_=true;
    static int set(uint64_t output,float v){CHECK(output==0);++calls;if(answer!=1 && v!=1) return answer;value=v;return 1;}   // answer 2: it takes nothing but the usual volume any more
    static bool ready(){return up_;}
};
void gain(){
    CHECK(mv::factor(0)==1 && mv::factor(1)==1+mv::kPercent/100.f && mv::factor(-1)==1-mv::kPercent/100.f && mv::factor(7)==mv::factor(1) && mv::factor(-7)==mv::factor(-1));
    CHECK(mv::kFactor[2]*mv::kLoudest<1);
    // The words: the number as it is, three squares, the middle one for upright.
    const auto number=std::to_wstring(mv::kPercent)+L" %";
    for(bool ja:{false,true}){
        CHECK(mv::told(1,ja).value==L"+"+number && mv::told(-1,ja).value==L"-"+number);
        std::set<std::wstring> texts;
        for(int place:{-1,0,1}){
            const auto t=mv::told(place,ja);
            CHECK(t && t.count==3 && t.at==place+1 && t.what==(ja?L"全体の音量":L"Master volume"));
            texts.insert(std::wstring(t.value));
            float say[2]{};
            std::wstring w(t.code);
            w.append(1,L'\n').append(t.what).append(1,L'\n').append(t.value).append(1,L'\n').append(1,L'3').append(1,wchar_t(L'0'+t.at));
            const auto drawn=OptionWords::draw(w,say);
            CHECK(!drawn.empty() && say[0]==3 && say[1]==place+1);
            // All three lines are there.
            for(auto [top,rows]:{std::pair{0,OptionWords::code},std::pair{OptionWords::code,OptionWords::line},std::pair{OptionWords::code+OptionWords::line,OptionWords::line}})
                CHECK(std::any_of(drawn.begin()+top*OptionWords::w,drawn.begin()+(top+rows)*OptionWords::w,[](unsigned char c){return c>200;}));
        }
        CHECK(texts.size()==3);
    }
    for(const wchar_t c:std::wstring(L"+-5%")){const int id=OptionWords::Letters::find(c);CHECK(id>=0 && !OptionWords::letters().of[size_t(id)].empty());}

    // When it counts.
    {
        mv::Sortie s;
        using In=mv::Sortie::In;
        uint64_t t=1000;
        const auto run=[&](In in,int n=30){bool on=false;for(int k=0;k<n;++k){on=s.step(in,t+=11);in.begins=false;}return on;};
        CHECK(!run({}) && !run({true,false,false,false,0}) && !run({true,false,false,false,9001}));
        CHECK(!run({true,false,true,false,1010}));                 // the load of the departure: not yet
        CHECK(run({true,true,false,false,1010},1) && run({true,false,false,false,1010}));
        CHECK(run({true,false,true,false,1010}));                  // another area is loaded: on
        CHECK(run({true,false,false,false,1010}));
        CHECK(run({false,false,false,false,0},80) && !run({false,false,false,false,0},20) && run({true,false,false,false,1010}));   // not readable for 0.9 s; longer
        CHECK(!run({true,false,false,true,1010}) && !run({true,false,false,false,1010}) && !run({true,false,true,false,1010}));    // the result, and after it
        CHECK(run({true,true,false,false,1010}));                  // once more
        CHECK(!run({true,false,false,false,9001},1) && !run({true,false,false,false,9001}));      // out of it by the menu
        CHECK(run({true,true,false,false,9100}) && !run({true,false,false,false,0},1));           // AC TEST; the title
    }
    // What the engine gets.
    {
        Engine::value=1;Engine::calls=0;
        mv::Output o(&Engine::set,&Engine::ready);
        uint64_t t=5000;
        CHECK(o.usable() && o.gain()==1);
        for(int k=0;k<50;++k) CHECK(!o.frame(1,t+=11));
        CHECK(!Engine::calls);
        for(int place:{1,0,-1,0,1,-1,0}){
            const float want=mv::factor(place);
            int n=0,arrived=0;
            float before=Engine::value;
            while(n<200){
                arrived+=o.frame(want,t+=11);++n;
                CHECK(o.gain()==Engine::value && std::abs(Engine::value-before)<=.0111f && Engine::value<=mv::kFactor[2] && Engine::value>=mv::kFactor[0]);
                before=Engine::value;
            }
            CHECK(Engine::value==want && arrived==1);
        }
        CHECK(Engine::value==1 && o.gain()==1);
        // A long stop of the pictures is no jump.
        o.frame(mv::factor(1),t+=5000);
        CHECK(Engine::value<=1.1001f);
        for(int k=0;k<60;++k) o.frame(mv::factor(1),t+=11);
        CHECK(Engine::value==mv::factor(1));
        o.back();
        CHECK(Engine::value==1 && o.gain()==1);
        const int had=Engine::calls;
        o.back();
        CHECK(Engine::calls==had);
        // Before the engine is there; without it; when it says no: nothing at all, neither for the voices.
        Engine::up_=false;
        for(int k=0;k<60;++k) o.frame(mv::factor(1),t+=11);
        CHECK(Engine::calls==had && o.gain()==1);
        Engine::up_=true;
        mv::Output none(nullptr,&Engine::ready);
        CHECK(!none.usable() && !none.frame(mv::factor(1),t+=11) && !none.frame(mv::factor(1),t+=11) && none.gain()==1);
        Engine::answer=2;
        for(int k=0;k<60;++k) o.frame(mv::factor(1),t+=11);
        CHECK(!o.usable() && o.gain()==1 && Engine::value==1);
        Engine::answer=1;
        // It says no on the way: not half of it, back to the usual volume, and the voices at the same moment.
        mv::Output half(&Engine::set,&Engine::ready);
        for(int k=0;k<8;++k) half.frame(mv::factor(1),t+=11);
        CHECK(half.gain()>1 && half.gain()<mv::factor(1) && Engine::value==half.gain());
        Engine::answer=2;
        CHECK(!half.frame(mv::factor(1),t+=11));
        CHECK(!half.usable() && half.gain()==1 && Engine::value==1);
        Engine::answer=1;
    }
    // Both together: whatever ends the sortie, the garage hears the usual volume.
    for(int end=0;end<4;++end){
        Engine::value=1;
        mv::Output o(&Engine::set,&Engine::ready);
        mv::Sortie s;
        uint64_t t=9000;
        const auto run=[&](mv::Sortie::In in,int n){for(int k=0;k<n;++k){o.frame(mv::factor(s.step(in,t+=11)?-1:0),t);in.begins=false;}};
        run({true,true,false,false,1010},60);
        CHECK(Engine::value==mv::factor(-1));
        if(end==0) run({true,false,false,true,1010},60);
        else if(end==1){run({true,false,true,false,1010},60);CHECK(Engine::value==mv::factor(-1));run({true,false,false,false,9001},60);}
        else if(end==2) run({true,false,false,false,0},60);
        else run({false,false,false,false,0},160);
        CHECK(Engine::value==1 && o.gain()==1);
    }
}

void memory(const std::filesystem::path& folder){
    using namespace panelmemory;
    std::filesystem::create_directories(folder);
    const auto file=folder/L"AC6VR.cockpit.ini";
    std::error_code e;
    std::filesystem::remove(file,e);
    const auto all=[&]{std::ifstream in(file,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
    const auto put=[&](const std::string& t){std::ofstream(file,std::ios::binary)<<t;};
    const auto now=[](std::string_view){return true;};
    const auto keep=[&](int row,int value){CHECK(options::name(row) && value>=0 && value<=options::most(options::name(row)));CHECK(options::keep(file,options::name(row),value,now));};
    const Panel first{0,false,steps(.65f)};
    CHECK(first.volume==64 && read(file,first)==first && read({},first)==first);
    // Everything that the panel can be, over a start of the game.
    for(int lever:{-1,0,1}) for(bool mute:{false,true}) for(int v:{0,1,9,10,64,65,90,99}){
        Memory m;
        const auto before=read(file,first);
        m.begin(before);
        const Panel is{lever,mute,v};
        int writes=0;
        m.step(is,true,[&](int row,int value){CHECK(row!=options::PanelTens && row!=options::PanelOnes);keep(row,value);});     // VOL is still turned
        m.step(is,false,[&](int row,int value){++writes;keep(row,value);});
        CHECK(writes==(before.volume==v?0:2));
        m.step(is,false,[&](int,int){CHECK(false);});
        CHECK(read(file,first)==is);
    }
    for(int k=0;k<=100;++k){const int s=steps(float(k)/100);CHECK(s>=0 && s<=99 && std::abs(panelmemory::volume(s)-float(k)/100)<=.0051f && steps(panelmemory::volume(s))==s);}
    // Other lines stay, also those of a later version; the eight of the nine buttons beside it.
    put("BODY=1\r\nSTICK_PITCH=1\r\nSTEADY=2\r\nLATER_ONE=7\r\n");
    keep(options::PanelLever,2);
    CHECK(all().find("BODY=1\r\n")!=std::string::npos && all().find("LATER_ONE=7\r\n")!=std::string::npos && all().find("STICK_PITCH=1\r\n")!=std::string::npos);
    CHECK(all().find("MASTER_VOL=2\r\n")!=std::string::npos && all().find("VOICE_")==std::string::npos);
    CHECK((read(file,first)==Panel{1,false,first.volume}));
    // The pad's eight, all at another value than the first one, and RST's work on them: the panel's own stay.
    for(const int row:options::kPad) keep(row,options::first(row)?0:1);
    keep(options::PanelMute,1);keep(options::PanelTens,3);keep(options::PanelOnes,2);
    for(const int row:options::kPad) keep(row,options::first(row));
    CHECK((read(file,first)==Panel{1,true,32}));
    // Nonsense counts as nothing.
    for(const char* bad:{"MASTER_VOL=3\r\n","MASTER_VOL=\r\n","MASTER_VOL=12\r\n","XMASTER_VOL=2\r\n","VOICE_VOL=5\r\n","VOICE_VOL_LOW=5\r\n","VOICE_MUTE=2\r\n","\0\0\0","="}){
        put(bad);
        CHECK(read(file,first)==first);
    }
    put(std::string(1100,'A'));
    CHECK(read(file,first)==first);
    // What is off at every sortie has no name in the file at all. ALLY TAG (220) is kept from one to the next: that name alone, and once.
    CHECK(std::ranges::count(options::kNames,std::string_view("ALLY_TAG"),[](const char* n){return std::string_view(n);})==1);
    for(const char* n:options::kNames) if(std::string_view(n)!="ALLY_TAG") for(const char* never:{"TRACE","SCAN","IFF","ALLY","PURGE"}) CHECK(std::string_view(n).find(never)==std::string_view::npos);
    std::filesystem::remove(file,e);
}
}

int main(int argc,char** argv){
    heldOff();
    lever();
    gain();
    if(argc>1) mesh(argv[1]);
    memory(argc>2?std::filesystem::path(argv[2]):std::filesystem::temp_directory_path()/L"ac6vr-master-volume");
    std::cout<<"master_volume: all right"<<(argc>1?"":" (without the cabin's mesh)")<<std::endl;
}
