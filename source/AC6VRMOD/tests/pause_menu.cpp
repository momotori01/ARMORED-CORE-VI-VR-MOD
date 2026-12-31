// The pages of this MOD over the pause menu (pause_menu.hpp), the bug report's line and what is kept: how they are worked, the
// launcher's file, and their picture on WARP.
//   pause_menu_test                              the checks
//   pause_menu_test <folder> <pictures of the guide>   and the panel's pixels, for a look
//   pause_menu_test bench <pictures of the guide>      the time on this PC's own graphics card
#include "pause_menu_layer.hpp"
#include "lever_feel.hpp"
#include "body_choice.hpp"
#include "menu_keys.hpp"
#include "pause_page.hpp"
#if __has_include("master_volume.hpp")
#include "master_volume.hpp"
#endif
#include "pad_pilot.hpp"
#include "log.h"
#if __has_include("radio_down.hpp")
#include "radio_down.hpp"
#endif
#include <dxgi1_4.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <map>
#include <set>
#include <string>
using namespace ac6;
using namespace ac6::report;
using Microsoft::WRL::ComPtr;
namespace pm=pausemenu;
#ifndef AC6VR_GUIDE
#define AC6VR_GUIDE "next/tools/guide"
#endif
#define CHECK(x) do{if(!(x)){std::cerr<<"FAIL "<<__LINE__<<" "<<#x<<"\n";std::exit(2);}}while(false)
#define HR(x) CHECK(SUCCEEDED(x))
namespace {
void keep(){
    const auto frames=[](Take& t,uint64_t& now,int ms,bool paused){
        int n=0;
        for(const auto end=now+ms;now<end;now+=11) n+=t.step(now,paused);
        return n*11;
    };
    const auto about=[](int a,int b){return a>b-40 && a<b+40;};
    uint64_t now=1000;
    Take t;
    CHECK(!t.busy() && !frames(t,now,500,false));
    t.start(now);
    CHECK(about(frames(t,now,20000,true),3000) && t.busy() && !t.resumed() && t.left()==30);
    CHECK(about(frames(t,now,10000,false),10000) && t.resumed() && (t.left()==20 || t.left()==21));
    CHECK(!frames(t,now,5000,true) && t.busy() && (t.left()==20 || t.left()==21));  // paused again: the clock stands
    CHECK(about(frames(t,now,40000,false),20000) && !t.busy());
    t.start(now);                                  // back in the fight at once
    CHECK(about(frames(t,now,1000,true),1000) && about(frames(t,now,50000,false),30000) && !t.busy());
    t.start(now);(void)frames(t,now,500,false);
    now+=20000;(void)t.step(now,false);            // a loading that stood still is no play
    CHECK(t.left()>=28);
    t.start(now);                                  // never resumed
    CHECK(about(frames(t,now,700000,true),3000) && !t.busy());
}
struct Fake final:mem::Memory {
    std::map<uintptr_t,uint64_t> cell;
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        const auto it=cell.find(a);
        if(it==cell.end() || n>8) return false;
        std::memcpy(out,&it->second,n);
        return true;
    }
    bool write(uintptr_t,const void*,size_t) const noexcept override {return false;}
    uintptr_t base() const noexcept override {return 0x140000000ull;}
};
void page(){
    Fake m;
    const uintptr_t menu=0x7ff4f0000000ull;
    CHECK(!firstPage(m));
    m.cell[m.base()+scene::rva::Menu]=menu;
    CHECK(!firstPage(m));
    m.cell[menu]=m.base()+scene::rva::MenuVtable;
    CHECK(!firstPage(m));
    for(const auto [value,first]:{std::pair{0u,false},{1u,false},{7u,true},{3u,false}}){
        m.cell[menu+scene::off::Menu_Pause]=value;
        CHECK(firstPage(m)==first);
    }
    m.cell[menu]=1;
    CHECK(!firstPage(m));
}

std::wstring kGuides;                              // where the pictures of the guide are
// One player at 90 Hz.
struct Player {
    pm::Menu menu;
    pm::Menu::In in;
    std::vector<std::pair<int,bool>> turned;
    int records{},lobbies{};
    Player(){in.now=9000;in.pause=true;in.japanese=true;in.set.there.fill(true);in.set.on[options::Light]=1;in.set.on[options::Volume]=65;}
    void run(int ms,unsigned held){
        in.held=held;
        for(const auto end=in.now+uint64_t(ms);in.now<end;in.now+=11){
            const auto o=menu.step(in);
            records+=o.record;
            lobbies+=o.coop;
            if(o.row<0) continue;
            turned.push_back({o.row,o.up});
            auto& v=in.set.on[size_t(o.row)];
            v=uint8_t(options::following(o.row,v,o.up));
        }
    }
    void press(unsigned key){run(60,key);run(60,0);}
    const pm::Face& f() const {return menu.shown();}
};
void worked(){
    using namespace menuinput;
    using namespace options;
    Player p;
    p.run(300,Accept|Down);
    CHECK(!p.menu.open() && !p.menu.takes() && p.turned.empty());
    p.menu.open(pm::Screen::menu);
    p.run(900,Accept|Down);                        // still held from the game's own list
    CHECK(p.menu.takes() && p.f().screen==pm::Screen::menu && p.f().item==Handling && !p.f().deep);
    p.run(60,0);
    // The groups one after the other, and every row of each once around: together they are all rows, in the order of the launcher.
    std::vector<int> rows;
    for(int g=0;g<Groups;++g){
        CHECK(p.f().item==g);
        p.press(Accept);CHECK(p.f().deep);
        const int from=p.f().row;
        do{CHECK(group(p.f().row)==g);rows.push_back(p.f().row);p.press(Down);}while(p.f().row!=from && rows.size()<100);
        p.press(Up);CHECK(p.f().row==rows.back());
        p.press(Back);CHECK(p.menu.open() && !p.f().deep);
        p.press(Down);
    }
    CHECK(std::equal(rows.begin(),rows.end(),kOrder.begin(),kOrder.end()) && p.turned.empty() && p.f().item==pm::Report);
    p.press(Down);CHECK(p.f().item==Handling);
    p.press(Up);CHECK(p.f().item==pm::Report);
    const auto to=[&](int row){
        if(p.f().deep) p.press(Back);
        for(int k=0;k<20 && p.f().item!=group(row);++k) p.press(Down);
        p.press(Accept);
        for(int k=0;k<20 && p.f().row!=row;++k) p.press(Down);
        CHECK(p.f().deep && p.f().row==row);
    };
    // The pitch lock: on, off, and nothing but that.
    to(options::PitchLock);
    p.turned.clear();
    p.in.set.on[options::PitchLock]=1;p.press(Accept);CHECK(!p.in.set.on[options::PitchLock]);p.press(Left);CHECK(p.in.set.on[options::PitchLock]==1 && p.turned.size()==2);
    // Off, low, medium, high, one after the other and around, whichever way: 3 is low, between 0 and 1 (143).
    to(Steady);
    for(const int value:{3,1,2,0}){p.press(Accept);CHECK(p.in.set.on[Steady]==value);}
    for(const int value:{2,1,3,0}){p.press(Left);CHECK(p.in.set.on[Steady]==value);}
    to(HeadBob);
    p.in.set.on[HeadBob]=0;
    for(const int value:{1,2,3,0}){p.press(Accept);CHECK(p.in.set.on[HeadBob]==value);}
    for(const int value:{3,2,1,0}){p.press(Left);CHECK(p.in.set.on[HeadBob]==value);}
    to(Cutscenes);
    p.turned.clear();
    p.press(Right);CHECK(p.turned.size()==1 && p.in.set.on[Cutscenes]==1);
    p.press(Left);p.press(Accept);p.press(Accept);CHECK(p.turned.size()==4 && !p.in.set.on[Cutscenes]);
    p.press(Down);CHECK(p.f().row==options::Light);
    for(const int level:{2,1,2}){p.press(Right);CHECK(p.in.set.on[options::Light]==level);}      // never to the 0 of the measurements
    // The volume: held, it goes on by itself. A does nothing there.
    to(Volume);
    p.turned.clear();
    p.press(Accept);CHECK(p.turned.empty());
    p.press(Right);CHECK(p.in.set.on[Volume]==70);
    p.run(1500,Right);CHECK(p.in.set.on[Volume]==100);
    p.run(60,0);p.press(Left);CHECK(p.in.set.on[Volume]==95);
    p.run(4000,Left);p.run(60,0);CHECK(p.in.set.on[Volume]==0);
    // Grey: seen, not changed. Not there: passed over.
    p.in.set.grey[Volume]=true;p.turned.clear();
    p.press(Right);CHECK(p.turned.empty() && p.f().row==Volume);
    p.in.set.there[Volume]=p.in.set.there[Mute]=false;p.run(30,0);CHECK(p.f().row==Voice);
    p.press(Up);CHECK(p.f().deep && p.f().row==Voice);
    // The mute of the others (88): beside the own voice, each for itself.
    p.in.set.there[Mute]=true;p.in.set.on[Voice]=1;p.in.set.on[Mute]=0;p.run(30,0);p.press(Down);CHECK(p.f().row==Mute && group(Mute)==Talk && !name(Mute));
    p.press(Accept);CHECK(p.in.set.on[Mute]==1 && p.in.set.on[Voice]==1);
    p.press(Right);CHECK(p.in.set.on[Mute]==0);
    p.press(Up);p.press(Accept);CHECK(p.f().row==Voice && !p.in.set.on[Voice] && !p.in.set.on[Mute]);
    p.in.set.there[Mute]=false;p.run(30,0);
    // The whole group is gone under the player: back to the list, on what is still there.
    p.in.set.there[Voice]=false;p.run(30,0);CHECK(p.menu.open() && !p.f().deep && p.f().item==pm::Report);
    p.press(Up);CHECK(p.f().item==Picture);
    to(Filter);
    // The picture stood still in between: what was held does not count.
    p.turned.clear();
    p.in.now+=900;p.run(500,Right);CHECK(p.turned.empty());
    p.run(60,0);p.press(Right);CHECK(p.turned.size()==1);
    // Back, step by step; the game sees nothing before the key is up.
    p.press(Back);CHECK(p.menu.open() && !p.f().deep);
    p.run(200,Back);CHECK(!p.menu.open() && p.menu.takes());
    p.run(30,0);CHECK(!p.menu.takes());
    // The normal view: only the groups that have a row there. Nothing to set at all: the report alone.
    p.in.set.there.fill(false);p.in.set.there[View]=p.in.set.there[Voice]=true;p.menu.open(pm::Screen::menu);p.run(30,0);
    CHECK(p.f().item==Picture);
    p.press(Down);CHECK(p.f().item==Talk);p.press(Down);CHECK(p.f().item==pm::Report);p.press(Down);CHECK(p.f().item==Picture);
    p.in.set.there.fill(false);p.menu.open(pm::Screen::menu);p.run(30,0);p.press(Down);
    CHECK(p.f().item==pm::Report && !p.f().deep);
    // The report: once in a pause, not while the one before is made.
    p.in.busy=true;p.press(Accept);p.press(Accept);CHECK(p.f().deep && !p.records);
    p.in.busy=false;p.press(Accept);CHECK(p.records==1 && p.f().kept);
    p.press(Accept);CHECK(p.records==1);
    p.press(Back);p.press(Back);CHECK(!p.menu.takes());
    p.menu.open(pm::Screen::menu);p.run(30,0);p.press(Down);p.press(Accept);p.press(Accept);CHECK(p.records==1 && p.f().kept);
    p.in.pause=false;p.run(30,0);CHECK(!p.menu.takes());           // the pause ended below it
    p.menu.resumed();p.in.pause=true;
    p.menu.open(pm::Screen::menu);p.run(30,0);p.press(Down);p.press(Accept);p.press(Accept);CHECK(p.records==2);
    p.press(Back);p.press(Back);
    // The lobby (docs/coop_first.md), only where there is one: the last of the list. Chosen, it closes this menu and says so once, and the
    // game sees nothing of the key. Its own page is worked in tests/coop_first.cpp.
    p.menu.open(pm::Screen::menu,pm::Coop);p.run(30,0);CHECK(p.f().item!=pm::Coop);p.press(Back);
    p.in.coop=true;p.menu.open(pm::Screen::menu,pm::Coop);p.run(30,0);CHECK(p.f().item==pm::Coop && !p.f().deep);
    p.press(Up);CHECK(p.f().item==pm::Report);p.press(Down);CHECK(p.f().item==pm::Coop);
    p.run(60,Accept);CHECK(p.lobbies==1 && !p.menu.open());p.run(60,0);CHECK(p.lobbies==1 && !p.menu.takes());
    p.in.coop=false;
    // The guide: left and right turn the page, up and down choose. The normal view starts with its own page.
    for(const bool normal:{false,true}){
        p.in.normal=normal;
        p.menu.open(pm::Screen::guide);p.run(30,0);
        std::set<const guide::Page*> pages;
        for(int k=0;k<guide::pages(normal);++k){
            const auto& page=guide::page(normal,p.f().page);
            pages.insert(&page);
            CHECK(!p.f().pick);
            for(int i=0;i<page.count;++i){CHECK(p.f().pick==i);p.press(Down);}
            CHECK(!p.f().pick);
            p.press(Up);CHECK(p.f().pick==page.count-1);
            p.press(Right);
        }
        CHECK(pages.size()==guide::kPages.size() && !p.f().page);
        CHECK((&guide::page(normal,0)==&guide::kPages.back())==normal);
        p.press(Left);CHECK(p.f().page==guide::pages(normal)-1);
        p.press(Accept);CHECK(p.f().page==guide::pages(normal)-1);
        p.press(Back);CHECK(!p.menu.takes());
        // Without VR hands it begins with the gamepad, in the cockpit; the page that was turned to stays, whatever is seen meanwhile.
        p.in.hands=false;
        p.menu.open(pm::Screen::guide);p.run(30,0);
        CHECK(guide::page(normal,p.f().page).name[0]==(normal?guide::kPages.back().name[0]:std::wstring_view(L"Gamepad")) && guide::entries(normal,p.f().page)>2 && !p.f().pick);
        p.press(Down);p.in.hands=true;p.run(30,0);CHECK(p.f().pick==1 && p.f().page==guide::start(normal,false));
        p.press(Back);
        p.menu.open(pm::Screen::guide);p.run(30,0);CHECK(!p.f().page);
        p.press(Back);CHECK(!p.menu.takes());
    }
}
void keys(){
    using namespace menuinput;
    const auto stick=[](int x,int y){XINPUT_GAMEPAD p{};p.sThumbLX=SHORT(x);p.sThumbLY=SHORT(y);return of(p);};
    CHECK(!stick(0,0) && !stick(9000,-9000) && stick(0,32767)==Up && stick(0,-32768)==Down && stick(-32768,0)==Left && stick(32767,0)==Right);
    CHECK(stick(20000,30000)==Up && stick(-30000,20000)==Left);
    XINPUT_GAMEPAD p{};
    p.wButtons=XINPUT_GAMEPAD_A|XINPUT_GAMEPAD_DPAD_DOWN;p.bLeftTrigger=255;
    CHECK(of(p)==(Accept|Down));
    // Untaken it goes on as it is, taken it is at rest. Either way the page knows what is held.
    auto now=p;
    CHECK(!pad(now) && now.wButtons==p.wButtons && held(GetTickCount64())==(Accept|Down));
    take(true);CHECK(pad(now) && !now.wButtons && !now.bLeftTrigger && held(GetTickCount64())==(Accept|Down));
    take(false);CHECK(!held(GetTickCount64()+1000));
    BYTE k[256]{};
    k[DIK_W]=k[DIK_ESCAPE]=0x80;CHECK(of(k)==(Up|Back));
    std::memset(k,0,256);k[DIK_RETURN]=k[DIK_RIGHT]=0x80;CHECK(of(k)==(Accept|Right));
    // The keyboard, on a device of this process.
    CHECK(MH_Initialize()==MH_OK && !hook());      // no DirectInput here yet
    CHECK(LoadLibraryW(L"dinput8.dll"));
    CHECK(hook() && !hook());
    CHECK(MH_Uninitialize()==MH_OK);
}
void file(){
    using namespace options;
    // The bottom line: the last one that was used, and nothing held changes nothing.
    using pm::By;
    CHECK(pm::by(menuinput::Down,0,false,By::keys)==By::pad && pm::by(menuinput::Accept,0,true,By::pad)==By::wand && pm::by(0,menuinput::Up,true,By::pad)==By::keys);
    for(const By b:{By::pad,By::wand,By::keys}) CHECK(pm::by(0,0,true,b)==b && !pm::buttons(b,true).accept.empty() && !pm::buttons(b,false).back.empty());
    {
        Player p;
        p.in.by=By::wand;
        p.menu.open(pm::Screen::menu);p.run(60,0);
        CHECK(p.f().by==By::wand);
    }
    for(const bool ja:{false,true}) for(int row=0;row<Count;++row) for(const bool grey:{false,true}){
        const auto w=words(row,ja,grey);
        CHECK(!w.name.empty() && !w.help.empty() && (row==Volume || !w.at[row==Steady || row==HeadBob || row==SenseLeft || row==SenseRight?3:row==options::Light?2:1].empty()));
    }
    for(const bool ja:{false,true}) for(int i=0;i<pm::Items;++i) CHECK(!pm::texts(ja).item[size_t(i)].empty() && !pm::texts(ja).help[size_t(i)].empty());
    // The nine buttons at the right: what they say fits the two lines of the panel (12 and 10 wide letters; one more in the first makes it a little smaller, option_words.hpp), and each value says its own.
    const auto wide=[](std::wstring_view t){size_t n=0;for(const wchar_t c:t) n+=c<0x80?1:2;return n;};
    for(const bool ja:{false,true}){
        std::set<std::wstring_view> what;
        for(const int row:kPad){
            std::set<std::wstring_view> values;
            int v=first(row);
            for(int k=0;k<(row==Steady || row==HeadBob?4:2);++k,v=following(row,v)){
                const auto t=told(row,v,ja);
                CHECK(t && !t.value.empty() && wide(t.what)<=26 && wide(t.value)<=20);
                what.insert(t.what);values.insert(t.value);
            }
            CHECK(v==first(row) && values.size()==size_t(row==Steady || row==HeadBob?4:2) && group(row)<=OwnAc);
        }
        CHECK(what.size()==kPad.size() && toldReset(ja) && wide(toldReset(ja).what)<=24 && !told(View,0,ja));
    }
    // The Stabilizer: the words of a number are those of VR MENU, and its square stands where the order has it. No number beyond.
    for(size_t k=0;k<kSteadyOrder.size();++k){
        const std::wstring_view ja[]={L"オフ",L"小",L"中",L"大"},en[]={L"Off",L"Low",L"Medium",L"High"};
        const int v=kSteadyOrder[k];
        CHECK(told(Steady,v,true).value==ja[k] && told(Steady,v,false).value==en[k] && words(Steady,true).at[size_t(v)]==ja[k] && words(Steady,false).at[size_t(v)]==en[k]);
        CHECK(told(Steady,v,true).at==int(k) && told(Steady,v,true).count==4 && following(Steady,following(Steady,v),false)==v && viewchoice::parse(viewchoice::Steady,std::to_wstring(v).c_str(),1)==v);
    }
    CHECK(!told(Steady,4,true) && !told(Steady,-1,true) && words(Steady,true).name==L"スタビライザー" && words(Steady,false).name==L"Stabilizer");
    // The row of the cutscenes may be left out of a version; its setting never is.
    CHECK(madeRow(options::Cutscenes)==options::kCutscenesRow && madeRow(options::Body) && madeRow(options::View) && name(options::Cutscenes)==std::string_view("CUTSCENES"));
    CHECK(first(options::Body)==1 && first(options::Cutscenes)==1 && !first(options::View) && !first(options::Head) && !first(options::Toggle));     // 166
    CHECK(first(Steady)==1 && first(HeadBob)==3 && first(Filter)==1 && first(options::Light)==light::Standard && !first(NearArms) && !first(StickPitch));
    // The size of the body: every step of its table in the order of the table, both ways round, and it is on the page of the own AC.
    CHECK(first(BodySize)==bodysize::kFirst && group(BodySize)==OwnAc && name(BodySize)==std::string("BODY_SIZE") && std::ranges::find(kPad,BodySize)==kPad.end());
    for(const bool ja:{false,true}) for(int k=0;k<kSizes;++k) CHECK(words(BodySize,ja).at[size_t(k)]==std::to_wstring(bodysize::kCm[size_t(k)])+L" cm" && following(BodySize,following(BodySize,k),false)==k);
    CHECK(following(BodySize,kSizes-1)==0 && following(BodySize,0,false)==kSizes-1 && following(BodySize,1)==2);
    CHECK(viewchoice::parse(viewchoice::BodySize,L"0",1)==0 && viewchoice::parse(viewchoice::BodySize,std::to_wstring(kSizes).c_str(),1)==bodysize::kFirst);
    viewchoice::choose(viewchoice::BodySize,1);
    bodysize::follow();
    CHECK(viewchoice::get(viewchoice::BodySize)==1 && bodysize::step.load()==1 && bodysize::scale()==bodysize::of(1) && bodysize::of(1)<bodysize::of(bodysize::kFirst));      // the body follows with the next frame
    viewchoice::choose(viewchoice::BodySize,bodysize::kFirst);bodysize::follow();
    {
        const auto no=[](std::string_view){return false;};
        const std::string file="BODY=1\r\nLIGHT=2\r\n",last=std::to_string(kSizes-1);
        CHECK(edited(file,"BODY_SIZE",0,no)==file+"BODY_SIZE=0\r\n" && edited(file+"BODY_SIZE="+last+"\r\n","BODY",0,no)=="BODY=0\r\nLIGHT=2\r\nBODY_SIZE="+last+"\r\n" && !edited(file+"BODY_SIZE="+std::to_string(kSizes)+"\r\n","BODY",0,no));
    }
    // view_choice.hpp: what is not made yet has no name, no value and no row; what is made has all of them.
    for(const int row:{int(Steady),int(HeadBob),int(Arms),int(Legs),int(NearArms),int(options::PitchLock),int(options::AllyTag),int(options::SeeThrough),int(options::StickDetach),int(SenseLeft),int(SenseRight)}){
        const auto w=*choiceOf(row);
        const auto& one=viewchoice::kAll[size_t(w)];
        CHECK(madeRow(row)==(one.env!=nullptr) && madeRow(row)==(name(row)!=nullptr));
        CHECK(viewchoice::parse(w,L"0",1)==0 && viewchoice::parse(w,L"9",1)==one.first && viewchoice::parse(w,L"",0)==one.first && viewchoice::parse(w,L"11",2)==one.first);
        if(name(row)) CHECK(std::ranges::find(kNames,std::string_view(name(row)))!=kNames.end() && most(name(row))==one.most && chosenOnly(name(row)));
        Set s;
        fill(s);
        CHECK(!madeRow(row) || s.on[size_t(row)]==first(row));
        CHECK(!changed(s,row));
        viewchoice::choose(w,one.most);viewchoice::choose(w,one.most+1);viewchoice::choose(w,-1);
        fill(s);
        CHECK(viewchoice::get(w)==(madeRow(row)?one.most:0) && changed(s,row)==(madeRow(row) && one.most!=one.first));
        viewchoice::choose(w,0);
        fill(s);
        CHECK(viewchoice::get(w)==0 && changed(s,row)==(madeRow(row) && one.first!=0));
        viewchoice::choose(w,one.first);
    }
    const auto on=[](std::string_view n){return n=="GAUGES" || n=="SPLIT";};
    const auto fresh=edited({}, "BODY", true, on);
    CHECK(fresh=="BODY=1\r\nSTARTUP=0\r\nFILTER=0\r\nGAUGES=1\r\nTOGGLE=0\r\nSHARPEN=0\r\nAIM_FOLLOW=0\r\nSPLIT=1\r\nHITS=0\r\n");
    const std::string old="BODY=0\r\nSTARTUP=1\r\nFILTER=1\r\nGAUGES=1\r\nTOGGLE=0\r\nSHARPEN=1\r\nAIM_FOLLOW=0\r\n";
    CHECK(edited(old,"TOGGLE",true,on)=="BODY=0\r\nSTARTUP=1\r\nFILTER=1\r\nGAUGES=1\r\nTOGGLE=1\r\nSHARPEN=1\r\nAIM_FOLLOW=0\r\n");
    CHECK(edited(old,"HITS",false,on)==old+"HITS=0\r\n");
    // The lightness: its own three values, and no line before it was chosen.
    CHECK(edited(old,"LIGHT",2,on)==old+"LIGHT=2\r\n" && edited(old+"LIGHT=2\r\n","LIGHT",1,on)==old+"LIGHT=1\r\n");
    CHECK(edited(old+"LIGHT=2\r\n","HITS",true,on)==old+"HITS=1\r\nLIGHT=2\r\n");
    CHECK(edited({},"LIGHT",1,on)=="BODY=0"+fresh->substr(6)+"LIGHT=1\r\n");
    CHECK(edited(old+"LIGHT=2\r\n","BOOT_SOUND",5,on)==old+"LIGHT=2\r\nBOOT_SOUND=5\r\n" && edited(old+"BOOT_SOUND=5\r\n","BOOT_SOUND",0,on)==old+"BOOT_SOUND=0\r\n");
    for(const char* bad:{"LIGHT=3\n","BOOT_SOUND=6\n","BOOT_SOUND=1\nBOOT_SOUND=1\n","LIGHT=\n","LIGHT=1\nLIGHT=1\n","BODY=1\nBODY=0\n","BODY=2\n","WHO=12\n","who=1\n","NEW=1\nNEW=2\n","BODY\n","hello"}) CHECK(!edited(std::string(bad),"BODY",true,on));
    // The cutscenes: a line only once chosen, for a launcher that does not know it yet.
    CHECK(edited(old,"CUTSCENES",1,on)==old+"CUTSCENES=1\r\n" && edited(old+"CUTSCENES=1\r\n","CUTSCENES",0,on)==old+"CUTSCENES=0\r\n");
    CHECK(edited(old+"CUTSCENES=1\r\nLIGHT=2\r\n","HITS",true,on)==old+"HITS=1\r\nCUTSCENES=1\r\nLIGHT=2\r\n" && !edited(old+"CUTSCENES=2\r\n","HITS",true,on));
    const auto dir=std::filesystem::temp_directory_path()/("ac6vr-settings-"+std::to_string(GetCurrentProcessId()));
    std::filesystem::create_directories(dir);
    const auto file=dir/"AC6VR.cockpit.ini";
    const auto text=[&]{std::ifstream in(file,std::ios::binary);return std::string(std::istreambuf_iterator<char>(in),{});};
    CHECK(!options::keep({},"BODY",true,on) && options::keep(file,"BODY",true,on) && text()==*fresh);
    CHECK(options::keep(file,"SPLIT",false,on) && text().ends_with("SPLIT=0\r\nHITS=0\r\n") && !std::filesystem::exists(file.string()+".new"));
    std::ofstream(file,std::ios::binary)<<"damaged";
    CHECK(!options::keep(file,"BODY",true,on) && text()=="damaged");
    std::filesystem::remove_all(dir);
    // The right stick: written only once chosen, no more than two values, and nothing chosen is the fighter's way.
    CHECK(edited(old,"STICK_PITCH",1,on)==old+"STICK_PITCH=1\r\n" && edited(old+"STICK_PITCH=1\r\n","STICK_TURN",1,on)==old+"STICK_PITCH=1\r\nSTICK_TURN=1\r\n");
    CHECK(!edited(old+"STICK_TURN=2\r\n","HITS",true,on) && !options::Set{}.on[StickPitch] && options::name(StickPitch)==std::string("STICK_PITCH") && options::name(StickTurn)==std::string("STICK_TURN"));
    // The own head: the same.
    CHECK(edited(old,"HIDE_HEAD",1,on)==old+"HIDE_HEAD=1\r\n" && !edited(old+"HIDE_HEAD=2\r\n","HITS",true,on) && options::name(Head)==std::string("HIDE_HEAD") && options::words(Head,true).at[0]==L"表示");
    // Those of 12-24: three values or two, and a line only once chosen.
    CHECK(edited(old,"STEADY",2,on)==old+"STEADY=2\r\n" && edited(old+"STEADY=2\r\n","HEAD_BOB",0,on)==old+"STEADY=2\r\nHEAD_BOB=0\r\n" && !edited(old+"STEADY=4\r\n","HITS",true,on) && edited(old,"STEADY",3,on)==old+"STEADY=3\r\n" && edited(old+"STEADY=3\r\n","HEAD_BOB",0,on)==old+"STEADY=3\r\nHEAD_BOB=0\r\n");
    CHECK(edited(old+"HIDE_WEAPONS=1\r\nHIDE_ARMS=1\r\n","HIDE_LEGS",1,on)==old+"HIDE_ARMS=1\r\nHIDE_LEGS=1\r\nHIDE_WEAPONS=1\r\n" && !edited(old+"HIDE_ARMS=2\r\n","HITS",true,on));
    // The weapons have no setting any more: a line of an earlier version stays where it is and does nothing. In its place the arms in a blow.
    CHECK(std::ranges::none_of(kOrder,[](Row r){return name(r)==std::string_view("HIDE_WEAPONS").data() || (name(r) && std::string_view(name(r))=="HIDE_WEAPONS");}));
    CHECK(edited(old+"HIDE_WEAPONS=1\r\n","NEAR_ARMS",0,on)==old+"HIDE_WEAPONS=1\r\nNEAR_ARMS=0\r\n" && edited(old+"NEAR_ARMS=0\r\n","NEAR_ARMS",1,on)==old+"NEAR_ARMS=1\r\n" && !edited(old+"NEAR_ARMS=2\r\n","HITS",true,on));
    CHECK(int(NearArms)==16 && kPad[7]==NearArms && name(NearArms)==std::string("NEAR_ARMS") && !viewchoice::kAll[size_t(viewchoice::NearArms)].first && options::words(NearArms,true).at[1]!=options::words(NearArms,true).at[0]);
    // The launcher's row for the window on the monitor: 0 left, 1 right, 2 from between them. A file that has it stays one that the game can change.
    CHECK(most("MIRROR")==2 && chosenOnly("MIRROR") && std::ranges::none_of(kOrder,[](Row r){return name(r) && std::string_view(name(r))=="MIRROR";}));
    CHECK(edited(old+"MIRROR=2\r\n","HITS",true,on)==old+"HITS=1\r\nMIRROR=2\r\n" && edited(old+"MIRROR=1\r\n","HITS",true,on)==old+"HITS=1\r\nMIRROR=1\r\n" && !edited(old+"MIRROR=3\r\n","HITS",true,on));
    // The pitch lock: on without a line, kept like the others, no button, not touched by RST; one row.
    CHECK(int(options::PitchLock)<int(options::Count) && first(options::PitchLock)==1 && name(options::PitchLock)==std::string("PITCH_LOCK") && chosenOnly("PITCH_LOCK") && most("PITCH_LOCK")==1);
    CHECK(std::ranges::count(kOrder,options::PitchLock)==1 && group(options::PitchLock)==Handling && std::ranges::find(kPad,options::PitchLock)==kPad.end());
    CHECK(following(options::PitchLock,1)==0 && following(options::PitchLock,0,false)==1 && words(options::PitchLock,true).at[1]==told(options::PitchLock,1,true).value &&
          words(options::PitchLock,true).name==told(options::PitchLock,0,true).what && words(options::PitchLock,false).at[0]==told(options::PitchLock,0,false).value);
    // How each stick answers (234, 246): four stages, the same as the levers SENS before the sticks; the left one at 4 and the right one at 3 without a line, which is what
    // they always were. The numbers in the file are older than the first stage: 0, 1 and 2 were low, medium and max, and are still those. Two rows under what the right stick
    // does, no button of the nine and not touched by RST.
    CHECK(first(SenseLeft)==2 && first(SenseRight)==1 && name(SenseLeft)==std::string("SENSE_LEFT") && name(SenseRight)==std::string("SENSE_RIGHT"));
    CHECK(viewchoice::stageOf(first(SenseLeft))==leverfeel::first(0) && viewchoice::stageOf(first(SenseRight))==leverfeel::first(1));
    CHECK(*(std::ranges::find(kOrder,SenseLeft)-1)==StickTurn && *(std::ranges::find(kOrder,SenseLeft)+1)==SenseRight && std::ranges::count(kOrder,SenseLeft)==1 && std::ranges::count(kOrder,SenseRight)==1);
    for(const int row:{int(SenseLeft),int(SenseRight)}){
        const std::string line=name(row);
        CHECK(group(row)==Handling && std::ranges::find(kPad,row)==kPad.end() && most(line)==3 && chosenOnly(line) && !told(row,4,true) && !told(row,-1,true));
        for(const int v:{0,1,2,3}){
            const int stage=viewchoice::stageOf(v);
            CHECK(viewchoice::valueOf(stage)==v && stage==(v==3?0:v+1) && viewchoice::stageOf(following(row,v))==(stage+1)%4 && following(row,following(row,v),false)==v);
            for(const bool ja:{false,true}){
                const auto t=told(row,v,ja);
                CHECK(t.code==L"SENS" && t.count==4 && t.at==stage && t.value==words(row,ja).at[size_t(v)] && t.value[0]==L'1'+stage && wide(t.what)<=24 && wide(t.value)<=20);
            }
            CHECK(edited(old,line,v,on)==old+line+"="+std::to_string(v)+"\r\n" && edited(old+line+"=1\r\n",line,v,on)==old+line+"="+std::to_string(v)+"\r\n");
            CHECK(edited(old+line+"="+std::to_string(v)+"\r\n","STICK_PITCH",0,on)->find(line+"="+std::to_string(v)+"\r\n")!=std::string::npos);       // what RST writes leaves it
        }
        CHECK(!edited(old+line+"=4\r\n","HITS",true,on));
        CHECK(words(row,true).at[3]==L"1（低）" && words(row,true).at[2]==L"4（高）" && words(row,false).at[3]==L"1 (low)" && words(row,false).at[2]==L"4 (high)");
    }
    CHECK(words(SenseLeft,true).name==L"左の操縦桿の感度" && words(SenseRight,true).name==L"右の操縦桿の感度" && words(SenseLeft,false).name!=words(SenseRight,false).name);
    // The page with the most rows ends above its explanation: rows() and foot() of pause_menu_layer.hpp.
    for(int g=0;g<Groups;++g) CHECK(150+68*(std::ranges::count_if(kOrder,[&](Row r){return group(r)==g;})-1)+35<984-18);
    // The key ALLY TAG on the right panel: off without a line, kept like the others, not one of the nine and not touched by RST; one row, under the view. LEVER SWAP, there before it, is a name that is gone.
    CHECK(int(options::AllyTag)<int(options::Count) && !first(options::AllyTag) && name(options::AllyTag)==std::string("ALLY_TAG") && chosenOnly("ALLY_TAG") && most("ALLY_TAG")==1);
    CHECK(std::ranges::count(kOrder,options::AllyTag)==1 && *(std::ranges::find(kOrder,options::AllyTag)-1)==View && group(options::AllyTag)==Picture);
    CHECK(std::ranges::find(kPad,options::AllyTag)==kPad.end() && kPadTag>=int(kPad.size()) && kPadTag!=kPadReset);
    CHECK(following(options::AllyTag,0)==1 && following(options::AllyTag,1)==0);
    CHECK(edited(old,"ALLY_TAG",1,on)==old+"ALLY_TAG=1\r\n" && edited(old+"ALLY_TAG=1\r\n","ALLY_TAG",0,on)==old+"ALLY_TAG=0\r\n" && !edited(old+"ALLY_TAG=2\r\n","HITS",true,on));
    CHECK(edited(old+"ALLY_TAG=1\r\n","STICK_PITCH",0,on)->find("ALLY_TAG=1\r\n")!=std::string::npos);      // what RST writes leaves it
    CHECK(edited(old+"STICK_SWAP=1\r\n","ALLY_TAG",1,on)->find("ALLY_TAG=1\r\n")!=std::string::npos && std::ranges::none_of(kOrder,[](Row r){return name(r) && std::string_view(name(r))=="STICK_SWAP";}));
    CHECK(told(options::AllyTag,1,true).code==L"ALLY TAG" && told(options::AllyTag,1,true).what==L"僚機の名前" && told(options::AllyTag,1,true).value==L"オン" && told(options::AllyTag,0,true).value==L"オフ" &&
          told(options::AllyTag,1,false).what==L"Ally tag" && told(options::AllyTag,0,false).value==L"Off" && told(options::AllyTag,1,false).value==L"On" && !told(options::AllyTag,2,true));
    // The button DISPLAY below the centre display: as ever without a line, kept once chosen, one row under ALLY TAG, none of the nine buttons, and RST leaves it.
    CHECK(int(options::SeeThrough)<int(options::Count) && !first(options::SeeThrough) && name(options::SeeThrough)==std::string("SEE_THROUGH") && chosenOnly("SEE_THROUGH") && most("SEE_THROUGH")==1);
    CHECK(std::ranges::count(kOrder,options::SeeThrough)==1 && *(std::ranges::find(kOrder,options::SeeThrough)-1)==options::AllyTag && group(options::SeeThrough)==Picture && std::ranges::find(kPad,options::SeeThrough)==kPad.end());
    CHECK(following(options::SeeThrough,0)==1 && following(options::SeeThrough,1)==0);
    CHECK(edited(old,"SEE_THROUGH",1,on)==old+"SEE_THROUGH=1\r\n" && edited(old+"SEE_THROUGH=1\r\n","SEE_THROUGH",0,on)==old+"SEE_THROUGH=0\r\n" && !edited(old+"SEE_THROUGH=2\r\n","HITS",true,on));
    CHECK(edited(old+"SEE_THROUGH=1\r\n","STICK_PITCH",0,on)->find("SEE_THROUGH=1\r\n")!=std::string::npos);
    CHECK(told(options::SeeThrough,1,true).code==L"DISPLAY" && told(options::SeeThrough,1,true).what==L"正面モニター" && told(options::SeeThrough,1,true).value==L"透過" && told(options::SeeThrough,0,true).value==L"通常" &&
          told(options::SeeThrough,1,false).what==L"Centre display" && told(options::SeeThrough,0,false).value==L"Normal" && told(options::SeeThrough,1,false).value==L"See-through" && !told(options::SeeThrough,2,true));
    {   // One value for the row and the lever: what the one puts, the other shows.
        Set s;
        for(const int v:{0,1}){viewchoice::choose(*choiceOf(options::PitchLock),v);fill(s);CHECK(s.on[options::PitchLock]==v && viewchoice::get(viewchoice::PitchLock)==v);}
    }
    {   // Who plays with the gamepad: by what was used last, not by what lies there.
        const auto with=[](WORD buttons,int lx=0,int right=0){XINPUT_GAMEPAD g{};g.wButtons=buttons;g.sThumbLX=SHORT(lx);g.bRightTrigger=BYTE(right);return g;};
        PadPilot pilot;
        ULONGLONG now=5000;
        const auto after=[&](bool connected,const XINPUT_GAMEPAD& g,bool hands){now+=11;pilot.step(connected,g,hands,now);return pilot.plays();};
        const auto pull=[&]{for(int i=0;i<200;++i) (void)after(false,XINPUT_GAMEPAD{},false);return !pilot.plays();};
        const auto idle=with(0),a=with(XINPUT_GAMEPAD_A);
        CHECK(!pilot.plays() && !after(true,idle,false) && after(true,a,false) && after(true,idle,false));           // it only lies there; used; let go
        CHECK(!after(true,a,true) && !after(true,a,false) && !after(true,idle,false) && after(true,a,false));        // the hands take the game; only a new press takes it back
        CHECK(after(false,idle,false) && after(false,idle,false) && after(true,idle,false));                         // away for a moment: still the same
        CHECK(pull() && !after(true,idle,false));                                                                    // pulled out
        // A stick off its middle and a trigger under a cushion, from the start and after the hands: nobody uses it. Then somebody does.
        const auto lies=with(XINPUT_GAMEPAD_LEFT_SHOULDER,14000,255);
        for(const bool hands:{false,true}){
            CHECK(pull());
            if(hands) CHECK(!after(true,lies,true));
            for(int i=0;i<200;++i) CHECK(!after(true,with(lies.wButtons,14000+(i%7)*300,255),false));
            CHECK(!after(true,with(0),false) && !after(true,with(0,7000),false) && after(true,with(0,-9000),false));  // it comes back by itself, trembles, is pushed
        }
        CHECK(pull());(void)after(true,lies,false);
        CHECK(after(true,with(lies.wButtons|XINPUT_GAMEPAD_B,14000,255),false));
        CHECK(pull());(void)after(true,idle,false);
        CHECK(after(true,with(0,0,200),false));
    }
    CHECK(edited(old,"PITCH_LOCK",0,on)==old+"PITCH_LOCK=0\r\n" && edited(old+"PITCH_LOCK=0\r\n","PITCH_LOCK",1,on)==old+"PITCH_LOCK=1\r\n" && !edited(old+"PITCH_LOCK=2\r\n","HITS",true,on));
    CHECK(told(options::PitchLock,1,true).what==L"ピッチロック" && told(options::PitchLock,1,true).value==L"入" && told(options::PitchLock,0,true).value==L"切" &&
          told(options::PitchLock,1,false).value==L"On" && told(options::PitchLock,0,false).what==L"Pitch lock" && !told(options::PitchLock,2,false));
    // Changed during play: written by another thread, each row with its last value, whoever asks how often.
    {
        const auto to=std::filesystem::temp_directory_path()/("ac6vr-later-"+std::to_string(GetCurrentProcessId())+".ini");
        std::filesystem::remove(to);
        static std::atomic<int> kept,lost;
        static std::atomic<DWORD> by;
        options::Later later{[](const options::Later::One& o,bool ok){(ok?kept:lost)+=1;by=GetCurrentThreadId();(void)o;},[](std::string_view){return false;}};
        for(int k=0;k<40;++k) later.add({to,StickPitch,k&1,true}),later.add({to,StickTurn,!(k&1),true});
        later.add({{},Head,1,true});               // no file: this session only
        for(const auto from=GetTickCount64();!later.idle();Sleep(1)) CHECK(GetTickCount64()-from<60000);
        std::ifstream in(to,std::ios::binary);
        const std::string got(std::istreambuf_iterator<char>(in),{});
        // Both as chosen last; a chosen 0 has its line as well.
        CHECK(got.ends_with("\nSTICK_PITCH=1\r\nSTICK_TURN=0\r\n"));
        CHECK(kept>=2);
        CHECK(lost==1);
        CHECK(by!=GetCurrentThreadId());
        in.close();
        std::filesystem::remove(to);
    }
    // The view, and lines of a later launcher.
    CHECK(edited(old,"VIEW",1,on)==old+"VIEW=1\r\n" && edited(old+"VIEW=1\r\n","HITS",true,on)==old+"HITS=1\r\nVIEW=1\r\n");
    CHECK(edited(old+"NEW=3\r\nVIEW=1\r\n","VIEW",0,on)==old+"VIEW=0\r\nNEW=3\r\n");
}
struct Gpu {
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ervr::Dx12Blitter blit;
    pausemenu::Layer layer;
    ComPtr<ID3D12DescriptorHeap> grey;
    unsigned w{},h{},row{};                     // `row`: bytes of one line of the copy that is read back
    DXGI_FORMAT shown;
    ComPtr<ID3D12Resource> source,panel,back;
    ComPtr<ID3D12CommandAllocator> allocator;
    ComPtr<ID3D12GraphicsCommandList> list;
    Gpu(unsigned width,unsigned height,DXGI_FORMAT panelFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,bool card=false):w(width),h(height),row((width*4+255)&~255u),shown(panelFormat){
        ComPtr<IDXGIFactory4> factory;ComPtr<IDXGIAdapter> warp;
        HR(CreateDXGIFactory1(IID_PPV_ARGS(&factory)));
        if(!card) HR(factory->EnumWarpAdapter(IID_PPV_ARGS(&warp)));     // else the first graphics card
        HR(D3D12CreateDevice(warp.Get(),D3D_FEATURE_LEVEL_11_0,IID_PPV_ARGS(&device)));
        D3D12_COMMAND_QUEUE_DESC q{};HR(device->CreateCommandQueue(&q,IID_PPV_ARGS(&queue)));
        const auto texture=[&](DXGI_FORMAT format,ComPtr<ID3D12Resource>& out){
            D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_DEFAULT};
            D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_TEXTURE2D;d.Width=w;d.Height=h;d.Format=format;
            d.DepthOrArraySize=d.MipLevels=1;d.SampleDesc.Count=1;d.Flags=D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
            HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_RENDER_TARGET,nullptr,IID_PPV_ARGS(&out)));
        };
        texture(DXGI_FORMAT_R16G16B16A16_FLOAT,source);texture(shown,panel);
        D3D12_HEAP_PROPERTIES heap{D3D12_HEAP_TYPE_READBACK};
        D3D12_RESOURCE_DESC d{};d.Dimension=D3D12_RESOURCE_DIMENSION_BUFFER;d.Width=UINT64(row)*h;d.Height=d.DepthOrArraySize=d.MipLevels=1;
        d.SampleDesc.Count=1;d.Layout=D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        HR(device->CreateCommittedResource(&heap,D3D12_HEAP_FLAG_NONE,&d,D3D12_RESOURCE_STATE_COPY_DEST,nullptr,IID_PPV_ARGS(&back)));
        HR(device->CreateCommandAllocator(q.Type,IID_PPV_ARGS(&allocator)));
        HR(device->CreateCommandList(0,q.Type,allocator.Get(),nullptr,IID_PPV_ARGS(&list)));
        ComPtr<ID3D12DescriptorHeap> rtvs;
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)));
        const auto rtv=rtvs->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(source.Get(),nullptr,rtv);
        const float clear[4]{};                    // an empty HUD: black and no alpha
        list->ClearRenderTargetView(rtv,clear,0,nullptr);
        run();
        CHECK(blit.Ensure(device.Get()));
        HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&grey)));
        device->CreateRenderTargetView(panel.Get(),nullptr,grey->GetCPUDescriptorHandleForHeapStart());
    }
    // What the game has drawn, all over: premultiplied.
    void drawn(float r,float g,float b,float a){
        ComPtr<ID3D12DescriptorHeap> rtvs;
        D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV,1};HR(device->CreateDescriptorHeap(&hd,IID_PPV_ARGS(&rtvs)));
        const auto rtv=rtvs->GetCPUDescriptorHandleForHeapStart();
        device->CreateRenderTargetView(source.Get(),nullptr,rtv);
        const float c[4]{r,g,b,a};
        list->ClearRenderTargetView(rtv,c,0,nullptr);
        run();
    }
    void run(){
        HR(list->Close());ID3D12CommandList* job[]{list.Get()};queue->ExecuteCommandLists(1,job);
        ComPtr<ID3D12Fence> fence;HR(device->CreateFence(0,D3D12_FENCE_FLAG_NONE,IID_PPV_ARGS(&fence)));
        HR(queue->Signal(fence.Get(),1));HR(fence->SetEventOnCompletion(1,nullptr));
        HR(allocator->Reset());HR(list->Reset(allocator.Get(),nullptr));
    }
    // `face` and the line, once everything that they need is made.
    std::vector<uint32_t> draw(const pm::Face& face,const Face& line={}){
        for(int k=0;;++k){
            auto out=once(face,line);
            if(layer.settled(face) && (line.line==Face::Line::none || layer.settled(line))) return out;
            CHECK(k<24000);
            Sleep(5);
        }
    }
    // Over the finished picture of a window without a panel: a dark grey one.
    std::vector<uint32_t> onWindow(const pm::Face& face){
        pm::Layer own;
        for(int k=0;;++k){
            const auto rtv=grey->GetCPUDescriptorHandleForHeapStart();
            const float colour[4]{.2f,.2f,.2f,1};
            list->ClearRenderTargetView(rtv,colour,0,nullptr);
            run();
            own.window(device.Get(),queue.Get(),panel.Get(),D3D12_RESOURCE_STATE_RENDER_TARGET,face,{});
            if(own.settled(face)) break;
            CHECK(k<24000);
            Sleep(5);
        }
        return pixels();
    }
    // The panel's copy with the page on it, `times` in a row: the CPU's part of one, and until the card is done with all of them.
    std::array<double,2> cost(const pm::Face& face,int times){
        const auto clock=[]{return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();};
        constexpr auto rt=D3D12_RESOURCE_STATE_RENDER_TARGET;
        run();
        double cpu=0;
        const double from=clock();
        for(int i=0;i<times;++i){
            ervr::BlitParams bp;
            bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
            bp.srcIsShaderResource=true;
            bp.alphaMode=ervr::BlitParams::Alpha::Max;
            const double a=clock();
            layer.bind(bp,device.Get(),w,h,face,{});
            cpu+=clock()-a;
            CHECK(blit.Copy(queue.Get(),source.Get(),rt,panel.Get(),rt,bp));
        }
        run();
        return {cpu/times,(clock()-from)/times};
    }
    std::vector<uint32_t> once(const pm::Face& face,const Face& line){
        ervr::BlitParams bp;
        bp.dstFormat=DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        bp.srcIsShaderResource=true;
        bp.alphaMode=ervr::BlitParams::Alpha::Max;
        int earlier=0;                             // whoever was there first still draws, once
        bp.context=&earlier;
        bp.overlay=[](void* n,ID3D12GraphicsCommandList*,D3D12_CPU_DESCRIPTOR_HANDLE,int){++*static_cast<int*>(n);};
        layer.bind(bp,device.Get(),w,h,face,line);
        constexpr auto rt=D3D12_RESOURCE_STATE_RENDER_TARGET;
        CHECK(blit.Copy(queue.Get(),source.Get(),rt,panel.Get(),rt,bp) && earlier==1);
        return pixels();
    }
    std::vector<uint32_t> pixels(){
        constexpr auto rt=D3D12_RESOURCE_STATE_RENDER_TARGET;
        D3D12_RESOURCE_BARRIER b{};
        b.Transition={panel.Get(),0,rt,D3D12_RESOURCE_STATE_COPY_SOURCE};
        list->ResourceBarrier(1,&b);
        D3D12_TEXTURE_COPY_LOCATION to{},of{};
        to.pResource=back.Get();to.Type=D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        to.PlacedFootprint.Footprint={shown,w,h,1,row};
        of.pResource=panel.Get();
        list->CopyTextureRegion(&to,0,0,0,&of,nullptr);
        std::swap(b.Transition.StateBefore,b.Transition.StateAfter);
        list->ResourceBarrier(1,&b);
        run();
        uint32_t* p=nullptr;
        HR(back->Map(0,nullptr,reinterpret_cast<void**>(&p)));
        std::vector<uint32_t> out;
        out.reserve(size_t(w)*h);
        for(unsigned y=0;y<h;++y) out.insert(out.end(),p+size_t(y)*(row/4),p+size_t(y)*(row/4)+w);
        const D3D12_RANGE none{};
        back->Unmap(0,&none);
        return out;
    }
};
pm::Face like(bool ja,pm::Screen s,bool normal=false){
    pm::Face f;
    f.screen=s;f.japanese=ja;f.normal=normal;
    f.set.there.fill(true);
    f.set.on[options::Volume]=65;
    for(const int r:{options::Body,options::Startup,options::Light}) f.set.on[size_t(r)]=1;
    if(normal){f.set.on[options::View]=1;for(const auto r:options::kOrder) f.set.there[size_t(r)]=r==options::View || r==options::Light || options::group(r)==options::Talk;f.item=options::Picture;}
    else f.set.there[options::Voice]=f.set.there[options::Mute]=f.set.there[options::Volume]=false;
    return f;
}
// The rows of the settings as rows() and foot() of pause_menu_layer.hpp place them: a name ends before the arrow at its value, a value fits between
// the two arrows, and the explanation ends inside the picture.
void columns(){
    const auto wide=[](std::wstring_view t,int size,bool bold,bool ja){
        std::vector<uint8_t> out;
        uint32_t w=0,h=0;
        if(t.empty()) return 0;
        CHECK(canvas::letters(t,{size,bold?FW_BOLD:FW_NORMAL,ja},1,out,w,h));
        return int(w);
    };
    constexpr int left=690+28,middle=1830-230;
    int name=0,value=0,help=0;
    for(const bool ja:{false,true}) for(int row=0;row<options::Count;++row) for(const bool grey:{false,true}){
        const auto t=options::words(row,ja,grey);
        name=std::max(name,wide(t.name,26,true,ja));
        help=std::max(help,wide(t.help,23,false,ja));
        for(const auto& at:t.at) value=std::max(value,wide(at,25,true,ja));
    }
    std::printf("the widest name %d of %d, value %d of %d, explanation %d of %d\n",name,middle-206-left,value,2*182,help,1920-690);
    CHECK(left+name<middle-206 && value<2*182 && 690+help<1920);
    CHECK(wide(L"Cockpit vibration damping, and then as much again of it to be sure",26,true,false)>middle-206-left);      // one too wide is found
}
void picture(unsigned w,unsigned h,const char* folder,const std::wstring& guides,bool some=false){
    unsigned asked=0;                              // `some`: every fourth of them, for the sizes after the first
    Gpu g(w,h);
    g.layer.from(guides);
    const auto empty=g.draw({});
    std::vector<std::vector<uint32_t>> all;
    const auto look=[&](const std::string& name,const pm::Face& f,const Face& line={},bool full=true){
        if(some && asked++%4) return;
        const auto now=g.draw(f,line);
        unsigned bright=0,solid=0;
        for(const auto v:now){bright+=(v&255)>170 && (v>>8&255)>170;solid+=(v>>24)>=240;}
        const float area=float(w)*h/(1920*1080);
        if(full) CHECK(solid>w*h*.98f);
        CHECK(bright>(full?3000:200)*area);
        for(const auto& other:all) CHECK(other!=now);
        CHECK(g.draw(f,line)==now);                // the same again: nothing flickers
        all.push_back(now);
        if(folder) CHECK(std::ofstream(std::string(folder)+"/"+(f.japanese || line.japanese?"ja_":"en_")+name+".rgba",std::ios::binary)
                             .write(reinterpret_cast<const char*>(now.data()),std::streamsize(now.size()*4)));
    };
    for(const bool ja:{true,false}){
        auto f=like(ja,pm::Screen::menu);
        look("1_menu",f);
        {
            pm::Face prompt;
            prompt.japanese=ja;
            prompt.update={garageupdate::Offer,903,true};
            look("update_no",prompt,{},false);
            prompt.update.yes=true;
            look("update_yes",prompt,{},false);
            prompt.update.state=garageupdate::Ready;
            prompt.update.yes=false;
            look("cancel_update_no",prompt,{},false);
        }
        const auto at=[&f](int row){f.deep=true;f.row=row;f.item=options::group(row);};
        at(options::Body);look("2_settings",f);
        f.by=pm::By::wand;look("2_settings_wand",f);f.by=pm::By::keys;look("2_settings_keys",f);f.by=pm::By::pad;
        at(options::BodySize);f.set.on[options::BodySize]=bodysize::kFirst;look("2_settings_size",f);f.set.on[options::BodySize]=0;look("2_settings_size_0",f);at(options::Arms);look("2_settings_arms",f);at(options::Legs);look("2_settings_legs",f);at(options::NearArms);look("2_settings_near_arms",f);
        for(const int v:{0,1,2}){f.set.on[options::Steady]=f.set.on[options::HeadBob]=uint8_t(v);at(options::Steady);look("2_settings_steady_"+std::to_string(v),f);at(options::HeadBob);look("2_settings_bob_"+std::to_string(v),f);}
        f.set.on[options::Steady]=3;at(options::Steady);look("2_settings_steady_3",f);
        f.set.on[options::HeadBob]=3;at(options::HeadBob);look("2_settings_bob_3",f);
        f.set.on[options::PitchLock]=1;at(options::PitchLock);look("2_settings_pitch_lock",f);
        at(options::Cutscenes);look("2_settings_cutscenes",f);
        f.set.on[options::SeeThrough]=1;at(options::SeeThrough);look("2_settings_see_through",f);
        at(options::StickTurn);f.set.on[options::StickPitch]=f.set.on[options::StickTurn]=1;look("2_settings_stick",f);
        f.set.on[options::SenseLeft]=2;f.set.on[options::SenseRight]=1;at(options::SenseLeft);look("2_settings_sense",f);
        f.set.on[options::SenseLeft]=0;f.set.on[options::SenseRight]=3;at(options::SenseRight);look("2_settings_sense_low",f);
        at(options::Startup);f.set.on[options::Startup]=0;look("2_settings_startup",f);
        at(options::Head);look("2_settings_head",f);f.set.on[options::Head]=1;look("2_settings_head_hidden",f);
        f=like(ja,pm::Screen::menu,true);
        look("3_menu_normal",f);
        const auto also=[&f](int row){f.deep=true;f.row=row;f.item=options::group(row);};
        also(options::View);look("3_settings_normal_view",f);
        also(options::Volume);look("3_settings_normal",f);
        also(options::Voice);look("3_settings_normal_voice",f);f.set.on[options::Mute]=1;also(options::Mute);look("3_settings_normal_mute",f);
        f.set.grey[options::Voice]=f.set.grey[options::Mute]=f.set.grey[options::Volume]=true;also(options::Voice);look("3_settings_normal_alone",f);
        {   // and its name stands out from the bar behind it
            const auto now=g.draw(f);
            const float k=w/1920.f;
            const auto at=[&](int x,int y){return now[size_t(y*k)*w+size_t(x*k)];};
            int apart=0;
            for(int y=138;y<162;++y) for(int x=718;x<810;++x) for(const int s:{0,8,16}) apart+=std::abs(int(at(x,y)>>s&255)-int(at(700,y)>>s&255))>45;
            if(w*9==h*16) CHECK(apart>400);
        }
        f=like(ja,pm::Screen::menu);
        f.item=pm::Report;f.deep=true;look("4_report",f);
        f.kept=true;look("4_report_ready",f);
        f.kept=false;f.busy=true;look("4_report_busy",f);
        // The lobby (coop_page.hpp): nobody there, three pilots, their volumes, the lobbies of friends, the count.
        {
            using coopnative::Row;
            namespace lb=ac6::lobby;
            auto m=like(ja,pm::Screen::menu);
            m.coop=true;m.item=pm::Coop;look("7_menu",m);
            f=like(ja,pm::Screen::coop);
            cooppage::Face c;
            c.japanese=ja;
            const auto show=[&](const char* name){f.lobby=std::make_shared<const cooppage::Face>(c);look(name,f);};
            show("7_lobby_none");
            auto& v=c.view;
            v.role=lb::Role::Host;v.mission=L"MISSION 1";v.canScale=v.canInvite=v.canReady=true;v.hushed=false;
            v.lines={{L"PILOT A",true,true,false,lb::Place::Own,{},{}},{L"PILOT B",false,true,false,lb::Place::Title,{},{}},{L"PILOT C",true,true,false,lb::Place::Menu,{},{}}};
            v.ready=true;c.at=Row::Ready;show("7_lobby_host");
            v.apart=true;v.ready=false;show("7_lobby_apart");v.apart=false;v.ready=true;
            c.asks=true;c.at=Row::Leave;show("7_lobby_ask_no");c.yes=true;show("7_lobby_ask_yes");c.asks=c.yes=false;
            v.page=coopnative::Page::Voices;c.at=Row::Second;show("7_lobby_voices");v.page=coopnative::Page::Main;
            for(auto& l:v.lines) l.ready=true;v.phase=lb::Phase::Count;v.left=27;c.at=Row::Ready;show("7_lobby_count");
            v={};v.page=coopnative::Page::Join;v.choices={{L"PILOT A",L"MISSION 1",2,false,true,false,lb::Mark::Ours},{L"PILOT D",{},3,true,false,false,lb::Mark::Ours},{L"PILOT E",{},1,false,false,false,lb::Mark::Other}};
            c.at=Row::First;show("7_lobby_join");
            pm::Face sign;
            sign.japanese=ja;sign.title=true;
            for(const auto o:{padnames::Opens::y,padnames::Opens::leftB,padnames::Opens::padUp,padnames::Opens::key}){
                sign.opens=o;look("0_title_"+std::to_string(int(o)),sign,{},false);
                // One more row of the game's list: in its middle, below QUIT GAME (926..940) and above the line of the rights (1010).
                // The menus of a window that is not 16:9 are smaller, in the middle of it (pause_canvas.hpp).
                const auto now=g.draw(sign);const float k=std::min(w/1920.f,h/1080.f),mid=w/2.f,top=(h-1080*k)/2;
                int x0=int(w),x1=0,y0=int(h),y1=0,left=0,right=0;
                for(int y=0;y<int(h);++y) for(int x=0;x<int(w);++x) if(now[size_t(y)*w+size_t(x)]>>24){
                    x0=std::min(x0,x);x1=std::max(x1,x);y0=std::min(y0,y);y1=std::max(y1,y);
                    if(x<mid+30*k) (x<mid?left:right)+=1;
                }
                CHECK(y0>top+944*k && y1<top+1006*k && x0>mid-40*k && x0<mid-15*k && x1<mid+330*k && left>60*k*k && right>60*k*k);
            }
        }
        f=like(ja,pm::Screen::guide);
        for(f.page=0;f.page<guide::pages(false);++f.page) for(f.pick=0;f.pick<guide::entries(false,f.page);++f.pick)
            if(!folder && f.pick>1) continue;
            else look("5_guide_"+std::to_string(f.page+1)+"_"+std::to_string(f.pick+1),f);
        Face line;
        line.japanese=ja;line.line=Face::Line::recording;line.left=27;look("6_line_recording",{},line,false);
        line.line=Face::Line::saved;line.name=ja?L"AC6VR_不具合の記録_20261223-1650.zip":L"AC6VR_bug_report_20261223-1650.zip";look("6_line_saved",{},line,false);
    }
    pm::Face row;                                  // the Japanese name over the game's own row
    row.japanese=true;row.name=5;look("0_row",row,{},false);
    CHECK(g.draw({})==empty);
    std::printf("%ux%u: %zu pictures, text %u KB\n",w,h,all.size(),g.layer.textBytes()/1024);
    HR(g.device->GetDeviceRemovedReason());
}
// The desktop without the cabin: the same page, on the window. Outside of the page's own row the picture stays.
void window(){
    Gpu g(1280,720,DXGI_FORMAT_R8G8B8A8_UNORM);
    const auto f=like(false,pm::Screen::menu,true);
    const auto there=g.onWindow(f);
    Gpu panel(1280,720);
    const auto wanted=panel.draw(f);
    double off=0;
    for(size_t i=0;i<there.size();++i) for(int k=0;k<24;k+=8) off+=std::abs(int(there[i]>>k&255)-int(wanted[i]>>k&255));
    off/=double(there.size())*3;
    std::printf("the page on a window: %.2f of 255 away from the panel's\n",off);
    CHECK(off<3);
    pm::Face row;
    row.japanese=true;row.name=5;
    size_t same=0;
    for(const auto v:g.onWindow(row)) same+=(v&0xffffff)==0x333333;
    CHECK(same>there.size()*.99 && same<there.size());
    HR(g.device->GetDeviceRemovedReason());
}
// 184: the name of the guide over the game's list and the line of the report are there also after every text of every page was made, as in the
// game: the pause menu opens, everything is made, then those are looked at. Both languages, from the seat and in the game's own view, up to a 4K panel.
void room(){
    {                                                                                 // without a headset: over the game's window, from a layer of its own
        Gpu desk(2560,1440,DXGI_FORMAT_R8G8B8A8_UNORM);
        auto list=like(true,pm::Screen::menu);
        list.screen=pm::Screen::closed;list.soon=true;list.name=5;
        const auto got=desk.onWindow(list);
        int n=0;
        for(int y=int((159+63*5-22)*4/3.);y<int((159+63*5+22)*4/3.);++y) for(int x=200;x<560;++x){const auto v=got[size_t(y)*2560+size_t(x)];n+=(v&255)>170 && (v>>8&255)>140;}
        std::printf("on the window: name %d\n",n*9/16);
        CHECK(n*9/16>500);
    }
    for(const auto [w,h]:{std::pair{2560u,1440u},std::pair{3840u,2160u}}){
        Gpu g(w,h);
        const float k=h/1080.f;
        const auto bright=[&](const std::vector<uint32_t>& p,float x0,float y0,float x1,float y1){
            int n=0;
            for(int y=int(y0*k);y<int(y1*k);++y) for(int x=int(x0*k);x<int(x1*k);++x){const auto v=p[size_t(y)*w+size_t(x)];n+=(v&255)>170 && (v>>8&255)>140;}
            return int(float(n)/(k*k));
        };
        for(const bool ja:{true,false}) for(const bool normal:{false,true}){
            auto list=like(ja,pm::Screen::menu,normal);                               // Face as addon.cpp makes it while the list of the game stands
            list.screen=pm::Screen::closed;list.soon=true;list.name=ja?5:-1;list.list=normal?0:6;
            (void)g.draw(list);
            Face line;                                                                // asked for last: when it is there, all the others are done
            line.japanese=ja;line.line=Face::Line::recording;line.left=normal?28:29;
            auto got=g.draw(list,line);
            const int report=bright(got,560,8,1360,44);
            std::printf("%ux%u %s %s: name %d, report's line %d, text %u of %u KB, %u without room\n",w,h,ja?"ja":"en",normal?"normal view":"cockpit",bright(got,150,159+63*5-22,420,159+63*5+22),report,
                        g.layer.textBytes()/1024,pm::Layer::textRoom()/1024,g.layer.textLost());
            if(ja) CHECK(bright(got,150,159+63*5-22,420,159+63*5+22)>500);
            CHECK(report>300);
            line.line=Face::Line::saved;
            line.name=ja?normal?L"AC6VR_不具合の記録_20261226-0801.zip":L"AC6VR_不具合の記録_20261226-0800.zip":normal?L"AC6VR_bug_report_20261226-0801.zip":L"AC6VR_bug_report_20261226-0800.zip";
            CHECK(bright(g.draw(list,line),460,8,1460,44)>500);
            for(const auto screen:{pm::Screen::menu,pm::Screen::guide}) CHECK(bright(g.draw(like(ja,screen,normal)),90,40,600,90)>300);       // and each page has its title
        }
        CHECK(!g.layer.textLost() && g.layer.textBytes()<pm::Layer::textRoom()/2);
        HR(g.device->GetDeviceRemovedReason());
    }
    std::puts("room ok");
}
// Made ahead: from the pause on, the first look at a page is complete after a moment, and the page before stands until then.
void ahead(){
    Gpu g(1920,1080);
    auto soon=like(true,pm::Screen::menu);
    soon.screen=pm::Screen::closed;soon.soon=true;
    const auto from=GetTickCount64();
    const auto f=like(true,pm::Screen::menu);
    (void)g.once(soon,{});
    while(!g.layer.settled(f)){(void)g.once(soon,{});Sleep(5);(void)g.once(f,{});CHECK(GetTickCount64()-from<120000);}
    std::printf("the page is there %llu ms after the pause (the pipeline and the texts, WARP)\n",GetTickCount64()-from);
}
// The files of the pictures are gone: every page is there, with its text at the left, and is finished (nothing is tried again for ever).
void alone(){
    CHECK(canvas::beside().ends_with(L"\\guide\\"));
    Gpu with(1920,1080),without(1920,1080);
    with.layer.from(kGuides);
    without.layer.from(L"Q:\\no such folder\\");
    const bool files=std::filesystem::exists(kGuides+L"GUIDE_LEFT.jpg");             // not in the published source
    for(const bool normal:{false,true}){
        auto f=like(true,pm::Screen::guide,normal);
        std::vector<std::vector<uint32_t>> all;
        for(f.page=0;f.page<guide::pages(normal);++f.page){
            const auto now=without.draw(f);
            CHECK(without.layer.settled(f) && without.draw(f)==now);
            CHECK((with.draw(f)==now)==(!files || !guide::page(normal,f.page).picture[0]));     // the page without a picture is the same either way
            for(const auto& other:all) CHECK(other!=now);
            all.push_back(now);
        }
    }
}
// On this PC's graphics card, at the size of a 1440p window. Each number is the middle one of nine.
#if __has_include("master_volume.hpp")
// What the guide says of the lever for the volume of everything (95): the per cent of src/master_volume.hpp. No page has more than its room.
void lever(){
    const auto n=std::to_wstring(ac6::mastervolume::kPercent);
    int found=0;
    for(const auto& page:ac6::guide::kPages){
        CHECK(page.count>=1 && page.count<=int(page.entry.size()));
        for(const auto& e:page.entry) if(e.name[0].starts_with(L"MASTER (VOL+, VOL-):")){
            std::wstring en,ja;
            for(const auto l:e.help[0]) en+=std::wstring(l)+L' ';
            for(const auto l:e.help[1]) ja+=l;
            CHECK(en.find(L"Up +"+n+L" %, middle normal, down -"+n+L" %.")!=en.npos && ja.find(L"上で +"+n+L" %、真ん中が標準、下で -"+n+L" %。")!=ja.npos);
            CHECK(e.box[0][2]>0 && ++found);
        }
    }
    CHECK(found==1);
}
#endif
void bench(const std::wstring& guides){
    Gpu g(2560,1440,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,true);
    g.layer.from(guides);
    const auto middle=[&](const pm::Face& f){
        std::array<std::vector<double>,2> all;
        (void)g.draw(f);
        for(int i=0;i<9;++i){
            const auto c=g.cost(f,60);
            for(int k=0;k<2;++k) all[size_t(k)].push_back(c[size_t(k)]);
        }
        for(auto& v:all) std::sort(v.begin(),v.end());
        return std::array{all[0][4],all[1][4]};
    };
    const auto none=middle({});
    const auto say=[&](const char* what,const pm::Face& f){
        const auto c=middle(f);
        std::printf("%-28s %3zu parts   CPU +%.4f ms   the whole copy %.4f ms, without the page %.4f\n",what,g.layer.count(),c[0]-none[0],c[1],none[1]);
    };
    auto f=like(true,pm::Screen::menu);
    f.deep=true;
    say("the settings",f);
    f.item=pm::Report;
    say("the report",f);
    say("the guide with its picture",like(true,pm::Screen::guide));
}
}
#if __has_include("radio_down.hpp")
// The guide says how long the radio of an AC that was shot down is out (94). Measured with what the voice and the lamps ask, to a tenth of a second.
void silence(){
    int tenths=0,times=0;
    for(int64_t t=0;t<600;++t){
        const bool out=ac6::RadioDown::cut(t*100'000'000);
        tenths+=out;times+=out && !ac6::RadioDown::cut((t-1)*100'000'000);
    }
    CHECK(times==1 && tenths>0 && tenths<600);
    const auto says=[](int seconds){
        int found=0;
        for(const auto& page:ac6::guide::kPages) for(const auto& e:page.entry) if(e.name[0].starts_with(L"COM:")){
            std::wstring en,ja;
            for(const auto l:e.help[0]) en+=std::wstring(l)+L' ';
            for(const auto l:e.help[1]) ja+=l;
            const auto n=std::to_wstring(seconds);
            found+=en.find(L"Shot down, the radio is out for about "+n+L" seconds and comes back by itself.")!=en.npos;
            found+=ja.find(L"撃墜されると通信が切れ、約 "+n+L" 秒後に自動で戻る。")!=ja.npos;
        }
        return found;
    };
    const int seconds=(tenths+5)/10;
    CHECK(says(seconds)==2 && !says(seconds+1) && !says(seconds-1));
}
#endif

// The game's own list gets a ground behind it, and nothing of it is seen through a page.
void ground(){
    Gpu g(1920,1080);
    pm::Face f;
    f.list=7;
    const auto at=[](const std::vector<uint32_t>& p,int x,int y){return p[size_t(y)*1920+size_t(x)];};
    const auto alpha=[&](const std::vector<uint32_t>& p,int x,int y){return int(at(p,x,y)>>24);};
    auto got=g.draw(f);
    CHECK(std::abs(alpha(got,300,300)-225)<=2 && std::abs(alpha(got,20,1000)-225)<=2 && (at(got,300,300)&255)<40);
    CHECK(alpha(got,770,300)>70 && alpha(got,770,300)<155 && alpha(got,1000,300)==0 && alpha(got,1900,1000)==0);
    // Behind: what the game has drawn there stays as it is. With letters that let half through, half of the ground is seen.
    g.drawn(1,1,1,1);
    got=g.draw(f);
    CHECK(at(got,300,300)==0xffffffffu && at(got,1000,300)==0xffffffffu);
    g.drawn(.1f,.1f,.1f,.5f);                                                     // brighter than a quarter counts as solid (Alpha::Max)
    got=g.draw(f);
    CHECK(alpha(got,300,300)>236 && alpha(got,300,300)<246 && std::abs(alpha(got,1000,300)-128)<=2);
    const auto letters=got;
    f.list=0;f.name=6;f.japanese=true;                                           // the name alone, as in the game's own view
    got=g.draw(f);CHECK(std::abs(alpha(got,300,300)-128)<=2);
    f.list=7;
    got=g.draw(f);CHECK(alpha(got,300,300)>236 && got!=letters);                 // both: the name over the ground
    // A page is the same over whatever the game has there.
    for(const auto screen:{pm::Screen::menu,pm::Screen::guide}){
        const auto page=like(true,screen);
        g.drawn(1,1,1,1);const auto over=g.draw(page);
        g.drawn(0,0,0,0);CHECK(g.draw(page)==over);
    }
    std::puts("ground ok");
}
int main(int argc,char** argv){
#if __has_include("radio_down.hpp")
    silence();
#endif
    const std::string way=argc>1?argv[1]:"";
    auto& guides=kGuides;
    for(const char c:std::string(argc>2?argv[2]:AC6VR_GUIDE)) guides+=wchar_t(static_cast<unsigned char>(c));
    guides+=L'/';
#if __has_include("master_volume.hpp")
    lever();
#endif
    if(way=="bench"){bench(guides);return 0;}
    if(way=="ground"){ground();return 0;}
    if(way=="room"){room();return 0;}
    if(way=="narrow"){picture(1440,1080,nullptr,guides,true);return 0;}
    keep();page();worked();keys();file();columns();
    picture(1920,1080,way.empty()?nullptr:way.c_str(),guides);
    if(way.empty()){
        ahead();
        window();
        alone();
        ground();
        room();
        picture(2560,1440,nullptr,guides,true);
        picture(1440,1080,nullptr,guides,true);         // not 16:9: in the middle, dark around it
    }
    std::puts("pause menu ok");
}
