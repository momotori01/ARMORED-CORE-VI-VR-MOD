// Evenings of the story with friends (BACKLOG 59), by seed: two to four PCs, each with a save of its own, play five to fifteen
// missions in a row. Some begin at the first mission together, one is ahead, behind, or took the other way at a fork, one is on
// his second playthrough. The host changes, pilots come late, leave in the middle, programs are killed and started again, the
// host's line breaks before, at and after the decision, the host gives up, missions are lost and tried again, and the five forks
// (coopstory::kForks) get other answers at another speed. Every evening is made of its seed alone.
//
// Each PC: the real squad and lobby on the stand-in for Steam (coop_squad_steam.cpp) over a line with delay, jitter, loss, doubles
// and another order; the real Trip and Marks, progress::Watch, MissionNews, Story, MissionFinish, coophome::Watch and Errand on a
// fake game (struct Game), joined in the order of addon.cpp: shareMission with followHost, Trip::watch, the lobby's tick.
//
// The fake game keeps to what was read from the game's scripts: the marks of the missions (0x1410D4820, 0x1410D4D40), what the
// garage opens (t001000000), when a turn of the story, the clear and the way home come after the end, and that one mission goes on
// into another one without the garage. From flag 5051 to COMPLETED (5424) it takes 2 to 14 s, as measured in the running game
// (2.2 s in AC TEST, 11.6 s in mission 7970), and nothing stops it any more. The way to RESULT (5403) begins somewhere in between,
// before the turn of the story and the clear; eleven of these missions end with a film and never say COMPLETED, 4030 says it in a
// replay only, and no mission says 5406 (the scripts and the maps' lists of events). A destroyed machine: over (5402) at once, lost
// (5414) 9.7 s later, MISSION FAILED 5.2 s after that (mission 3430). Assumed, not read: the save goes to the disk with the clear and in the garage; the second
// one of that sortie is open from the moment the first one is done; the garage opens what comes next before its menu can be used.
//
// What has to come out is said by a second, small set of rules (struct Save, Evening::verdict), made from the wish and not from our
// code: a mission that is the next one in a save is cleared there, once, as if flown alone, with the host's turn of the story; a save
// for which it is done or further on does not change at all; whoever loses the host before the end is decided is home after about
// 15 s with nothing kept. Around the moment of the decision both ways are right, but only whole.
//
// Left out: the enemies and catching up (coop_catch_up.hpp). So the events of the scripts come by the plan, at another moment on
// every PC, and who starts again takes the others with him by the plan, too.
//
// Counted and not judged, because the wish does not say: the flag that mission 5050 writes on the way and that stays although the
// mission is not kept (the game does the same to a pilot alone), and the second half of a double mission without its host.
//
//   coop_story_evening_test.exe               the seeds from 1 on that fit into 15 s, stops at the first failure
//   coop_story_evening_test.exe FROM TO       these seeds; with a third argument, seconds: goes on after a failure for so long at
//                                             most, and counts the failures by check
#include "coop_home.hpp"
#include "coop_mission_news.hpp"
#include "coop_sortie_native.hpp"
#include "coop_squad_steam.hpp"
#include "coop_story.hpp"
#include "mission_progress.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>
#undef CHECK
#define main steam_main
#define nameOf(id) twoNames(id)
namespace steamside {
// The lobby takes no mission without a name (Desk::mission), and the stand-in's own list has two: here all of them have one.
std::wstring (nameOf)(int32_t id){return id>0?L"MISSION "+std::to_wstring(id):std::wstring{};}
#include "coop_squad_steam.cpp"
}
#undef nameOf
#undef main
#undef CHECK

namespace {
using ac6::steamsquad::SteamSquad;
using Id=ac6::steamsquad::Id;
using Outcome=ac6::progress::Outcome;
namespace progress=ac6::progress;
namespace sortie=ac6::coopsortie;
namespace home=ac6::coophome;
constexpr int kGarage=progress::garage;
constexpr uint64_t kStep=22,kNever=~0ull/4;                    // ms of one frame
constexpr uint64_t kReach=3500;                                // ms until everybody on a good line knows of a win: news twice a second, up to a fifth of them lost
constexpr uint64_t kToldAgain=6600;                            // ms: Watch::kGone + kTell, and a word of the host that is still under way
constexpr uint64_t kGiveUp=18500;                              // ms after the host is gone nobody is still in the mission
uint64_t ticks=0;
std::deque<std::string> happened;
void say(const char* form,...){
    char text[220];va_list a;va_start(a,form);std::vsnprintf(text,sizeof text,form,a);va_end(a);
    char line[260];std::snprintf(line,sizeof line,"%9.2f s  %s",double(ticks)/1000,text);
    happened.emplace_back(line);if(happened.size()>60) happened.pop_front();
}
struct Failed {int line;};
struct Evening;
Evening* running=nullptr;
bool goOn=false;
void tell(const char* what,int line);
[[noreturn]] void fail(int line,const char* what){
    tell(what,line);
    if(goOn) throw Failed{line};
    running=nullptr;std::exit(1);
}
#define CHECK(x) do{if(!(x)) fail(__LINE__,#x);}while(0)

struct Rng {
    uint64_t s;
    uint64_t next(){s+=0x9E3779B97F4A7C15ull;auto z=s;z=(z^(z>>30))*0xBF58476D1CE4E5B9ull;z=(z^(z>>27))*0x94D049BB133111EBull;return z^(z>>31);}
    uint64_t in(uint64_t a,uint64_t b){return a+next()%(b-a+1);}
    bool chance(unsigned percent){return next()%100<percent;}
};
struct Tallied {unsigned sorties{},legs{},own{},none{},either{},eitherKept{},replays{},forks{},turnsOther{},sent{},quits{},kills{},lines{},dropped{},defeats{},again{},
    fromCheckpoint{},forAll{},joins{},hosts{},left{},halves{},halvesKept{},over{},pairs{},late{},same{},stays{},apart{};} tallied;

// ---------------------------------------------------------------- the missions, as far as the story needs them
struct Item {int16_t mission,script;uint8_t chapter,group;bool last;};   // group: done one, the others of it are shut. last: its chapter ends with it
constexpr Item kRoll[]{
    {7970,1160,1},{7920,1040,1},{7900,1000,1},{7980,1170,1},{2020,150,1},{2025,150,1},{2080,140,1,10},{2030,250,1},{2100,350,1},{2140,280,1},{2060,360,1},{2050,260,1,0,true},
    {2120,370,2},{7960,1060,2,20},{2230,390,2,20},{2180,850,2,0,true},
    {3011,890,3},{3030,400,3},{3420,230,3,30},{7910,1020,3,30},{2170,460,3},{5100,470,3},{2220,840,3},{3430,320,3,32},{7990,1230,3,32},{3043,420,3},{3320,720,3},{3500,660,3,31},
    {7950,1100,3,33},{2240,180,3,33},{3230,680,3,0,true},
    {4000,610,4},{4010,620,4},{4015,620,4},{4020,70,4},{7930,1090,4,40},{4110,900,4,40},{4021,630,4},{4026,630,4},{4030,640,4,0,true},
    {4200,860,5},{5010,480,5},{5020,530,5,50},{5050,880,5,50},{5040,130,5},{5030,490,5},{6000,750,5,0,true},{6010,760,5,0,true}};
constexpr size_t kMissions=std::size(kRoll);
constexpr int kDouble=4030,kSecond=4200;                       // the sortie with two missions
constexpr uint32_t kFlags[]{6000,6001,8020,8021,8101,8102,8103,8104};
constexpr size_t ix(int mission){for(size_t i=0;i<kMissions;++i) if(kRoll[i].mission==mission) return i;return kMissions;}
constexpr bool asks(int mission){return mission==2020 || mission==2025 || mission==2170;}
constexpr bool films(int mission,bool way){   // way: five of them only by the way they went
    for(const int m:{5040,2050,3230,3011,6000,6010}) if(m==mission) return true;
    for(const int m:{4020,4021,4026,3043,5010}) if(m==mission) return way;
    return false;
}
constexpr bool forks(int mission){return asks(mission) || mission==2100 || mission==5050;}
constexpr uint8_t turnFlags(int mission){return mission==5050?1<<2:mission==2100?1<<3:mission==2170?3<<6:asks(mission)?3<<4:0;}   // of kFlags
constexpr uint8_t kOpen=1,kDone=2,kShut=4;

// ---------------------------------------------------------------- what the story of a save has to be, by the wish
struct Save {
    std::array<uint8_t,kMissions> bits{},clears{};             // open, done, shut; how often the clear was written
    uint8_t flags{},run{1};                                    // of kFlags; the playthrough
    bool operator==(const Save&) const=default;
    bool done(int m) const {return bits[ix(m)]&kDone;}
    bool offered(int m) const {return (bits[ix(m)]&(kOpen|kDone|kShut))==kOpen;}
    bool flag(uint32_t f) const {for(size_t i=0;i<std::size(kFlags);++i) if(kFlags[i]==f) return flags>>i&1;return false;}
    void raise(uint32_t f){for(size_t i=0;i<std::size(kFlags);++i) if(kFlags[i]==f) flags|=uint8_t(1u<<i);}
    int chapters() const {int c=0;for(size_t i=0;i<kMissions;++i) if(kRoll[i].last && bits[i]&kDone) c=std::max(c,int(kRoll[i].chapter));return c;}
    std::vector<int> list() const {std::vector<int> v;for(const auto& r:kRoll) if(offered(r.mission)) v.push_back(r.mission);return v;}
    bool over() const {return done(6000) || done(6010);}
    // turn: 1 = the first way of the fork (8101, 8103, 8020, 8021), 0 = the other.
    void clear(int m,int turn){
        bits[ix(m)]|=kDone;++clears[ix(m)];
        const auto& now=kRoll[ix(m)];
        for(size_t i=0;i<kMissions;++i) if(offered(kRoll[i].mission) && ((now.last && kRoll[i].chapter==now.chapter) || (now.group && kRoll[i].group==now.group))) bits[i]|=kShut;
        if(m==2020 || m==2025) raise(turn?8101:8102);
        if(m==2170) raise(turn?8103:8104);
        if(m==2100 && turn) raise(8021);
        if(m==5050 && turn) raise(8020);
        if(m==6000 || m==6010) raise(m==6000?6000:6001);
        if(m==kDouble && !done(kSecond)) bits[ix(kSecond)]|=kOpen;
    }
    void open();
};
struct Opens {int mission,after;bool (*when)(const Save&);};   // after: so many chapters are over
#define WHEN(x) [](const Save& s)->bool{(void)s;return x;}
#define D(m) s.done(m)
const Opens kOpens[]{
    {7970,0,WHEN(true)},{7920,0,WHEN(true)},{7900,0,WHEN(D(7970) && D(7920))},{7980,0,WHEN(D(7970) && D(7920))},
    {2020,0,WHEN(s.run==1 && D(7900) && D(7980))},{2025,0,WHEN(s.run>1 && D(7900) && D(7980))},{2080,0,WHEN(D(7900) && D(7980))},
    {2030,0,WHEN((D(2020) || D(2025)) && D(2080))},{2140,0,WHEN(D(2030) && s.flag(8101))},{2100,0,WHEN(D(2030) && !s.flag(8101))},{2060,0,WHEN(D(2030) && D(2080))},
    {2050,0,WHEN((D(2100) || D(2140)) && D(2060))},
    {2120,1,WHEN(true)},{2230,1,WHEN(D(2120) && s.flag(8101))},{7960,1,WHEN(D(2120) && !s.flag(8101))},{2180,1,WHEN(D(2230) || D(7960))},
    {3011,2,WHEN(true)},{3030,2,WHEN(D(3011))},{3420,2,WHEN(D(3011))},{2170,2,WHEN(D(3011))},{7910,2,WHEN(D(3011) && s.run>1)},
    {5100,2,WHEN(D(3030) && D(2170) && (D(3420) || D(7910)))},{2220,2,WHEN(D(3030) && D(2170) && (D(3420) || D(7910)))},
    {3430,2,WHEN(D(3030) && D(2170) && (D(3420) || D(7910)))},{7990,2,WHEN(D(3030) && D(2170) && (D(3420) || D(7910)))},
    {3043,2,WHEN(D(5100) && D(2220) && (D(3430) || D(7990)))},{3320,2,WHEN(D(3043))},{3500,2,WHEN(D(3043))},{7950,2,WHEN(D(3043) && !D(7910))},{2240,2,WHEN(D(3043) && D(7910))},
    {3230,2,WHEN(D(3320) && D(3500) && (D(7950) || D(2240)))},
    {4000,3,WHEN(true)},{4015,3,WHEN(D(4000) && (s.flag(8101) || D(2230)))},{4010,3,WHEN(D(4000) && !s.flag(8101) && !D(2230))},{4020,3,WHEN(D(4010) || D(4015))},
    {7930,3,WHEN(D(4020))},{4110,3,WHEN(D(4020))},{4026,3,WHEN(s.run>1 && (D(4110) || (D(7930) && D(7910))))},
    {4021,3,WHEN((D(7930) || D(4110)) && !(s.run>1 && (D(4110) || D(7910))))},{4030,3,WHEN(D(4021) || D(4026))},
    {5010,4,WHEN(D(4200))},{5020,4,WHEN(D(5010))},{5050,4,WHEN(D(5010))},{5040,4,WHEN(D(5020))},{6000,4,WHEN(D(5040))},{5030,4,WHEN(D(5050))},{6010,4,WHEN(D(5030))}};
#undef D
#undef WHEN
void Save::open(){const int c=chapters();for(const auto& o:kOpens) if(o.after==c && !(bits[ix(o.mission)]&(kOpen|kDone)) && o.when(*this)) bits[ix(o.mission)]|=kOpen;}
// A pilot who has played `n` missions alone. `way`: what he did, for one who is behind him.
struct Past {int mission,turn;};
Save alone(uint8_t run,const std::vector<Past>& way,size_t n){
    Save s;s.run=run;if(run>1) s.raise(6000);
    s.open();for(size_t i=0;i<n && i<way.size();++i){s.clear(way[i].mission,way[i].turn);s.open();}
    return s;
}
void further(Save& s,std::vector<Past>& way,size_t n,Rng& r){
    while(n-- && !s.over()){const auto v=s.list();const Past p{v[size_t(r.in(0,v.size()-1))],int(r.in(0,1))};way.push_back(p);s.clear(p.mission,p.turn);s.open();}
}

// ---------------------------------------------------------------- the memory of a game
struct Ram final:ac6::mem::Memory {
    static constexpr uintptr_t image=0x140000000ull,arena=0x20000000,manager=arena,head=arena+0x100,nodes=arena+0x200,flagData=arena+0x4000,man=arena+0x9000,menus=arena+0xA000,
        windows=arena+0xA100,shared=arena+0xA300,data=arena+0xA500,screen=arena+0xA600,work=arena+0xA700,state=arena+0xA800,player=arena+0xA900,marks=arena+0xAA00,rows=arena+0xAA40,world=arena+0xB000;
    static constexpr size_t size=0x16000;
    static constexpr uint32_t kGroups[]{5,6,8};
    mutable std::vector<uint8_t> cells=std::vector<uint8_t>(size);
    struct Slot {uintptr_t at;mutable uint64_t value;};
    std::vector<Slot> slots;
    std::vector<uint32_t> keys;
    bool read(uintptr_t a,void* o,size_t n) const noexcept override{
        if(a>=arena && a-arena+n<=size){std::memcpy(o,cells.data()+(a-arena),n);return true;}
        for(const auto& s:slots) if(a>=s.at && a+n<=s.at+8){std::memcpy(o,reinterpret_cast<const uint8_t*>(&s.value)+(a-s.at),n);return true;}
        return false;
    }
    bool write(uintptr_t a,const void* i,size_t n) const noexcept override{
        if(a>=arena && a-arena+n<=size){std::memcpy(cells.data()+(a-arena),i,n);return true;}
        for(const auto& s:slots) if(a>=s.at && a+n<=s.at+8){std::memcpy(reinterpret_cast<uint8_t*>(&s.value)+(a-s.at),i,n);return true;}
        return false;
    }
    uintptr_t base() const noexcept override{return image;}
    template<class T> void poke(uintptr_t a,T v) const {CHECK(write(a,&v,sizeof v));}
    template<class T> T peek(uintptr_t a) const {T v{};CHECK(read(a,&v,sizeof v));return v;}
    Ram(){
        using Q=ac6::coopstory::Question;
        for(const auto& [at,to]:std::initializer_list<std::pair<uint32_t,uintptr_t>>{{progress::rva::EventFlagMan,manager},{progress::rva::GameMan,man},{Q::kMenus,menus},{Q::kOpenKind,0},{home::Way::kGameData,data},
            {home::Way::kScreen,screen},{progress::rva::Running,work},{progress::rva::EventState,state},{ac6::mem::rva::WorldChrMan,world},{sortie::Marks::kTable,marks}}) slots.push_back({image+at,to});
        for(const auto g:kGroups) keys.push_back(g);
        for(const auto& r:kRoll) for(const int n:{2000,5000}) keys.push_back(progress::flagOf(r.script,n)/1000);
        std::sort(keys.begin(),keys.end());keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
        CHECK(nodes+0x40*keys.size()<=flagData && flagData+125*keys.size()<=man && rows+8*kMissions<=world);
        poke(manager+progress::off::FlagsPer,1000u);poke(manager+progress::off::GroupSize,125u);poke(manager+progress::off::GroupCount,uint32_t(keys.size()));
        poke(manager+progress::off::GroupData,uint64_t(flagData));poke(manager+progress::off::GroupTree,uint64_t(head));
        poke(head+0x19,uint8_t(1));poke(head+8,uint64_t(tree(0,keys.size())));
        poke(data+home::Way::kBase,int32_t(kGarage));poke(menus+0x18,uint64_t(windows));poke(windows+8,uint64_t(shared));
        poke(player,uint64_t(image+ac6::mem::rva::PlayerInsVtable));poke(marks,uint64_t(rows));poke(marks+8,uint32_t(kMissions));
        for(size_t i=0;i<kMissions;++i) poke(rows+8*i+4,int32_t(kRoll[i].mission));
        poke(man+sortie::off::Game_Request,int32_t(-1));poke(man+sortie::off::Game_Mission,int32_t(-1));poke(work+progress::off::Script,~0u);
    }
    uintptr_t tree(size_t a,size_t b){                         // the groups a to b-1, and where their node is
        if(a==b) return head;
        const size_t k=(a+b)/2;const auto n=nodes+0x40*k;
        poke(n,uint64_t(tree(a,k)));poke(n+0x10,uint64_t(tree(k+1,b)));poke(n+0x20,keys[k]);poke(n+0x28,1u);poke(n+0x30,uint32_t(k));
        return n;
    }
    size_t group(uint32_t key) const {return size_t(std::lower_bound(keys.begin(),keys.end(),key)-keys.begin());}
    bool flag(uint32_t id) const {return cells[flagData-arena+125*group(id/1000)+id%1000/8]>>(7-(id&7))&1;}
    void set(uint32_t id,bool on) const {auto& b=cells[flagData-arena+125*group(id/1000)+id%1000/8];const auto m=uint8_t(0x80>>(id%1000&7));b=uint8_t(on?b|m:b&~m);}
};
static_assert(1000%8==0);                                      // so id&7 is the place in the group as well

// ---------------------------------------------------------------- the game
struct Pilot {                                                 // what the pilot of this round does, and how quick his PC is
    uint64_t load=3000,wayIn=1500,askAfter=5000,presses=800,talks=300;      // talks: at home, until he is at the menu
    std::array<int,4> answers{1,1,1,1};                        // by the try
    int64_t lag=0,wayLag=0;bool sees=true,way=false;           // way: the event on the way of 2100 and 5050 happens here
    uint64_t failAt=0,checkpoint=0,withAt=0;bool past=false,withFrom=false;   // past: the checkpoint comes after the question. with: starts again with a friend
    enum class Next:uint8_t {Again,Checkpoint,Home} next{};
    uint64_t winAt=kNever,wayAt=kNever;
    uint64_t tail=2200,ownTail=2200;bool late=false;           // from the end to COMPLETED, by flag 5051 and by itself; late: the turn of the story is taken at the end of it
    uint64_t radio=100;bool film=false;                        // from the end to the way to RESULT; film: the five of films() end with it
};
struct Flown {                                                 // one mission of a sortie, as it went on this PC
    int mission=0;uint64_t began=0,ran=0,own=0,told=0,forAll=0,clear=0,quit=0,sent=0;   // own: its script ended it by itself. told: and says that it is won, from which on the others can know it. quit: by the pilot. sent: by our way home
    int turn=-1;bool wrote=false,replay=false;std::vector<int> gave;          // turn: when the script took it. wrote: the flag on the way
};
struct Game {
    enum class In:uint8_t {Off,Load,WayIn,Body,Over,Lost,Garage};
    Ram g;Save disk;In in=In::Off;Pilot p;
    std::array<uint8_t,kMissions> clears{};uint8_t run=1;
    std::vector<Flown> flown;                                  // of this sortie
    int target=kGarage,tries=0,question=0,step=0;
    uint64_t until=0,askedAt=0,bodyAt=0,answeredAt=0,windowAt=0,at=0,menuAt=0,stamp=0;
    bool scripted=false,turned=false,atHome=false;
    std::vector<uint8_t> kept;int keptQuestion=0;bool keptTurned=false;
    template<class T> T man(uint32_t o) const {return g.peek<T>(Ram::man+o);}
    template<class T> void man(uint32_t o,T v){g.poke(Ram::man+o,v);}
    int mission() const {return man<int32_t>(sortie::off::Game_Mission);}
    bool replay() const {return man<uint8_t>(sortie::off::Game_Replay)!=0 && !garage();}   // 0x140B8F6E0
    const Item& item() const {return kRoll[ix(target)];}
    uint32_t event(int n) const {return progress::flagOf(item().script,n);}
    bool runs() const {return in==In::Body || in==In::Over || in==In::Lost;}
    bool garage() const {return in==In::Garage;}
    bool menu(uint64_t t) const {return in==In::Garage && scripted && t>=menuAt && man<int32_t>(sortie::off::Game_Request)==-1;}
    Flown& now(){return flown.back();}

    // The save, in the memory and on the disk.
    uint8_t row(size_t i) const {return g.peek<uint8_t>(Ram::rows+8*i);}
    Save save() const {
        Save s;s.clears=clears;s.run=run;
        for(size_t i=0;i<kMissions;++i) s.bits[i]=row(i);
        for(size_t i=0;i<std::size(kFlags);++i) if(g.flag(kFlags[i])) s.flags|=uint8_t(1u<<i);
        return s;
    }
    void put(const Save& s){
        clears=s.clears;run=s.run;
        for(size_t i=0;i<kMissions;++i) g.poke(Ram::rows+8*i,s.bits[i]);
        for(size_t i=0;i<std::size(kFlags);++i) g.set(kFlags[i],s.flags>>i&1);
    }
    // 0x1410D4820: not in a replay.
    void mark(int m,uint8_t bit){
        if(replay()) return;
        const auto i=ix(m);const auto was=row(i);
        g.poke(Ram::rows+8*i,uint8_t(was|bit));
        if(bit!=kDone) return;
        ++clears[i];
        if(was&kDone) return;
        // 0x1410D4D40: of what the menu offers, the rest of a chapter that is over, and the others of a choice.
        for(size_t k=0;k<kMissions;++k) if((row(k)&7)==kOpen) for(size_t d=0;d<kMissions;++d) if(row(d)&kDone)
            if((kRoll[d].last && kRoll[d].chapter==kRoll[k].chapter) || (kRoll[k].group && kRoll[k].group==kRoll[d].group)){g.poke(Ram::rows+8*k,uint8_t(row(k)|kShut));break;}
    }
    void story(uint32_t id){if(!replay()) g.set(id,true);}     // 0x140AD4DD0
    // t001000000: what the garage opens when the pilot comes home, chapter by chapter.
    void garageScript(){
        const auto done=[&](int m){return (row(ix(m))&kDone)!=0;};
        const auto next=[&](std::initializer_list<int> all){for(const int m:all) if(!(row(ix(m))&(kOpen|kDone))) mark(m,kOpen);};
        int over=0;for(const auto& r:kRoll) if(r.last && done(r.mission)) over=std::max(over,int(r.chapter));
        const bool first=run==1,eighty=g.flag(8101);
        switch(over){
        case 0:
            next({7970,7920});
            if(!done(7970) || !done(7920)) break;
            next({7900,7980});
            if(!done(7900) || !done(7980)) break;
            next({first?2020:2025,2080});
            if(!done(first?2020:2025) || !done(2080)) break;
            next({2030});
            if(!done(2030)) break;
            next({eighty?2140:2100,2060});
            if((done(2100) || done(2140)) && done(2060)) next({2050});
            break;
        case 1:
            next({2120});
            if(!done(2120)) break;
            next({eighty?2230:7960});
            if(done(2230) || done(7960)) next({2180});
            break;
        case 2:
            next({3011});
            if(!done(3011)) break;
            next({3030,3420,2170});if(!first) next({7910});
            if(!done(3030) || !done(2170) || !(done(3420) || done(7910))) break;
            next({5100,2220,3430,7990});
            if(!done(5100) || !done(2220) || !(done(3430) || done(7990))) break;
            next({3043});
            if(!done(3043)) break;
            next({3320,3500,done(7910)?2240:7950});
            if(done(3320) && done(3500) && (done(2240) || done(7950))) next({3230});
            break;
        case 3:
            next({4000});
            if(!done(4000)) break;
            next({eighty || done(2230)?4015:4010});
            if(!done(4010) && !done(4015)) break;
            next({4020});
            if(!done(4020)) break;
            next({7930,4110});
            if(!done(7930) && !done(4110)) break;
            next({!first && (done(4110) || done(7910))?4026:4021});
            if(done(4021) || done(4026)) next({4030});
            break;
        case 4:
            if(!done(kSecond)) break;
            next({5010});
            if(!done(5010)) break;
            next({5020,5050});
            if(done(5020)) next({5040});
            if(done(5050)) next({5030});
            if(done(5040)) next({6000});
            if(done(5030)) next({6010});
            break;
        }
    }

    // The program starts, with the save of the disk.
    void boot(uint64_t t){
        put(disk);flown.clear();
        g.set(5051,false);
        man(sortie::off::Game_Request,int32_t(-1));man(sortie::off::Game_Replay,uint8_t(0));man(progress::off::Saved,uint64_t(0));
        askedAt=0;leave(kGarage,t);until=t+4000;
    }
    void ask(int to){man(sortie::off::Game_Request,int32_t(to));}
    // The old world goes, the next one loads.
    void leave(int to,uint64_t t){
        const bool again=to==target && to!=kGarage && !garage() && in!=In::Off;
        const bool kept_=again && man<uint64_t>(progress::off::Saved)!=0;
        man(sortie::off::Game_Request,int32_t(-1));man(sortie::off::Game_Mission,int32_t(to));
        g.poke(Ram::world+ac6::mem::off::WCM_LocalPlayer,uint64_t(0));g.poke(Ram::work+progress::off::Script,~0u);
        window(false,0);askedAt=0;atHome=false;p.withAt=0;
        target=to;in=In::Load;until=t+p.load;
        if(to==kGarage){man(progress::off::Saved,uint64_t(0));return;}
        if(!again){tries=0;man(progress::off::Saved,uint64_t(0));flown.push_back({to,t});now().replay=replay();}
        else ++tries;
        g.poke(Ram::state+progress::off::Resumed,uint8_t(kept_));g.poke(Ram::state+progress::off::Again,uint8_t(again && !kept_));
        // The own events of the script: gone, or as they were at the checkpoint.
        for(const int n:{2000,5000}){
            const auto from=Ram::flagData-Ram::arena+125*g.group(event(n)/1000);
            for(size_t i=0;i<125;++i) g.cells[from+i]=kept_ && n==2000?kept[i]:uint8_t(0);
        }
        question=kept_?keptQuestion:0;turned=kept_ && keptTurned;
    }
    void arrive(uint64_t t){
        g.poke(Ram::world+ac6::mem::off::WCM_LocalPlayer,uint64_t(Ram::player));
        if(target==kGarage){in=In::Garage;scripted=false;until=t+200;return;}
        g.poke(Ram::work+progress::off::Script,0x01000000u|uint32_t(item().script/100)<<16|uint32_t(item().script%100)<<8);
        in=In::WayIn;until=t+p.wayIn;
    }
    void window(bool open,int answer){
        using Q=ac6::coopstory::Question;
        g.poke(Ram::image+Q::kOpenKind,int32_t(open?15:0));g.poke(Ram::windows+Q::kAnswer,int32_t(answer));g.poke(Ram::shared+Q::kShown,int32_t(open));
    }
    void asking(uint64_t t){                                   // the question on the way
        using Q=ac6::coopstory::Question;
        if(!question && t>=bodyAt+p.askAfter){question=1;windowAt=t;window(true,-1);return;}
        if(question!=1) return;
        const bool shown=g.peek<int32_t>(Ram::shared+Q::kShown)!=0;
        if(shown && t-windowAt>=p.presses){g.poke(Ram::windows+Q::kAnswer,int32_t(p.answers[size_t(std::min(tries,3))]));g.poke(Ram::shared+Q::kShown,int32_t(0));return;}
        const int a=g.peek<int32_t>(Ram::windows+Q::kAnswer);
        if(shown || (a!=1 && a!=2)) return;
        question=2;answeredAt=t;window(false,0);
        g.set(event(target==2170?(a==1?2927:2923):(a==1?2800:2801)),true);
        now().gave.push_back(a==2);                            // the second answer is the turn 1
    }
    void end(uint64_t t,bool own){
        g.set(event(progress::common::over),true);(own?now().own:now().forAll)=t;
        in=In::Over;at=t;step=0;
        say("  mission %d ended here%s, tries %d",target,own?"":" (for all)",tries+1);
    }
    void body(uint64_t t){
        if(man<int32_t>(sortie::off::Game_Request)!=-1) return;                // on its way out
        if(asks(target)) asking(t);
        if((target==2100 || target==5050) && p.way && !turned && t>=bodyAt+1000 && p.wayAt!=kNever && int64_t(t)>=int64_t(p.wayAt)+p.wayLag){
            turned=true;g.set(event(target==2100?2301:2112),true);
            if(target==5050 && !replay()){story(8020);now().wrote=true;}
        }
        if(p.checkpoint && !man<uint64_t>(progress::off::Saved) && (asks(target) && p.past?question==2 && t>=answeredAt+p.checkpoint:!question && t>=bodyAt+p.checkpoint)){
            man(progress::off::Saved,++stamp);man(progress::off::SavedMission,int32_t(target));man(progress::off::SavedPlace,int32_t(1));
            const auto from=g.cells.begin()+ptrdiff_t(Ram::flagData-Ram::arena+125*g.group(event(2000)/1000));kept.assign(from,from+125);
            keptQuestion=question==2?2:0;keptTurned=turned;
        }
        if(g.flag(5051)){end(t,false);return;}
        if(p.withAt && t>=p.withAt){p.withAt=0;again(p.withFrom);return;}
        if(p.failAt && t>=p.failAt){p.failAt=0;g.set(event(progress::common::over),true);in=In::Lost;at=t;step=0;say("  mission %d is lost here",target);return;}
        const auto own=p.sees?p.winAt+uint64_t(p.lag):p.winAt+25000;           // the enemies are gone: sooner or later the own script sees it
        if(p.winAt!=kNever && t>=own && t>=bodyAt+(tries?8000:3000) && (!asks(target) || (question==2 && t>=answeredAt+1500))) end(t,true);
    }
    void over(uint64_t t){
        const auto since=t-at,tail=now().own?p.ownTail:p.tail,radio=std::min(p.radio,tail-900);
        switch(step){
        case 0:if(since<radio) return;g.set(event(5403),true);now().told=t;step=1;return;
        case 1:
            if(target==kDouble && !replay()){                  // on into the next one, without the garage and without COMPLETED
                if(since<radio+150) return;
                mark(kDouble,kDone);now().clear=t;mark(kSecond,kOpen);disk=save();ask(kSecond);step=6;return;
            }
            step=2;return;
        case 2:
            if(since<std::max(radio+50,p.late?tail-700:std::min<uint64_t>(1500,tail-700))) return;
            if(target==2170 && !g.flag(event(2923)) && !g.flag(event(2927)) && !g.flag(event(2928))) return;   // it waits for ever
            if(target==2170){now().turn=g.flag(event(2923)) || g.flag(event(2928));story(now().turn?8103:8104);}
            if(target==2020 || target==2025){now().turn=g.flag(event(2801));story(now().turn?8101:8102);}
            if(target==2100){now().turn=g.flag(event(2301));if(now().turn) story(8021);}
            if(target==5050) now().turn=g.flag(event(2112));
            until=std::max(at+tail,t+700);step=3;return;
        case 3:if(t>=until){if(!films(target,p.film)) g.set(event(progress::common::wonShown),true);at=t;step=4;}return;
        case 4:
            if(since<6000) return;
            g.set(event(5405),true);
            if(!replay()) now().clear=t;
            mark(target,kDone);if(target==6000 || target==6010) story(target==6000?6000:6001);
            disk=save();step=5;return;
        case 5:if(since>=12800){ask(kGarage);step=6;}return;
        }
    }
    void lost(uint64_t t){
        const auto since=t-at;
        if(since>=9700) g.set(event(progress::common::losing),true);
        if(!step && since>=14900){g.set(event(progress::common::lostShown),true);mark(target,kOpen);step=1;}
        if(step!=1 || since<17000) return;
        step=2;
        if(p.next==Pilot::Next::Home){now().quit=t;ask(kGarage);say("  mission %d is given up after that",target);return;}
        again(p.next==Pilot::Next::Checkpoint);begins=true;
    }
    bool begins=false;                                         // for the friends: this one starts again
    void again(bool from){
        from=from && man<uint64_t>(progress::off::Saved);
        if(!from) man(progress::off::Saved,uint64_t(0));
        ++(from?tallied.fromCheckpoint:tallied.again);ask(target);
        say("  mission %d starts again here, %s",target,from?"from the checkpoint":"from the beginning");
    }
    void giveUp(uint64_t t,bool pilot){(pilot?now().quit:now().sent)=t;ask(kGarage);}
    void frame(uint64_t t){
        if(const int to=man<int32_t>(sortie::off::Game_Request);to!=-1 && in!=In::Load){if(!askedAt) askedAt=t;else if(t-askedAt>=400) leave(to,t);}
        switch(in){
        case In::Off:break;
        case In::Load:if(t>=until) arrive(t);break;
        case In::WayIn:if(t>=until){g.set(event(progress::common::begun),true);in=In::Body;bodyAt=t;if(!now().ran) now().ran=t;}break;
        case In::Body:body(t);break;
        case In::Over:over(t);break;
        case In::Lost:lost(t);break;
        case In::Garage:
            if(!scripted && t>=until){g.set(5051,false);garageScript();disk=save();scripted=atHome=true;menuAt=t+p.talks;}
            break;
        }
    }
};
Game* calling=nullptr;                                         // whose game Trip::work calls into
void prepare(sortie::Choice* c){
    calling->man(sortie::off::Game_Mission,c->mission);calling->man(sortie::off::Game_Begun,uint8_t(0));
    calling->man(sortie::off::Game_Other,uint8_t(c->other==1));calling->man(sortie::off::Game_Replay,c->replay);
}
void confirm(const int32_t* mission){calling->ask(*mission);}

// ---------------------------------------------------------------- one PC: the add-on over its game
struct Pc {
    // What the add-on keeps, gone with the program.
    struct Addon {
        progress::Watch mission;ac6::coopnews::MissionNews news;ac6::coopnews::MissionFinish finish;ac6::coopstory::Story story;ac6::coopstory::HostLine hostLine;
        home::Watch watch;home::Errand errand;sortie::Trip trip{sortie::Start{prepare,confirm}};
        explicit Addon(uint32_t loads):mission(loads){}
    };
    Game game;std::unique_ptr<Addon> on;steamside::PC* seat=nullptr;int number;uint32_t boots=0;
    explicit Pc(int n):number(n){}
    SteamSquad& squad(){return *seat->squad;}
    void start(steamside::PC& s,uint64_t t){
        seat=&s;on=std::make_unique<Addon>(uint32_t(100000*++boots+10000*number));game.boot(t);
        auto* a=on.get();auto* g=&game;auto* q=s.squad.get();
        q->travels([a](int32_t id){return a->trip.ask(id);},[a]{return a->trip.where();},[g](int32_t id){
            using sortie::Marks;using ac6::lobby::Stand;
            const auto marks=Marks::read(g->g);
            return !marks?Stand::Unknown:marks->next(id)?Stand::Next:marks->has(id,Marks::kDone)?Stand::Done:Stand::Locked;
        });
        q->shared.push_back([a](Id id,std::span<const uint8_t> b){(void)a->news.hear(id,b);});
        q->shared.push_back([a,q](Id id,std::span<const uint8_t> b){if(id==q->leader()) (void)a->story.hear(b);});
    }
    void frame(uint64_t t){
        // The game's thread.
        game.frame(t);
        if(game.garage()){calling=&game;on->trip.work(game.g);}
        if(game.runs()) on->errand.work(game.g,true,[&]{say("  %c is sent home from %d",'A'+number,game.target);game.giveUp(t,false);});
        share(t);
        // placeCoopRow().
        on->trip.watch(std::optional(game.garage() && game.mission()==kGarage),t);
        seat->squad->tick(t,game.menu(t));
    }
    // shareMission() and followHost() of addon.cpp.
    void share(uint64_t t){
        auto& a=*on;auto& q=squad();const auto& m=game.g;
        (void)a.mission.update(m);
        const auto& s=a.mission.now();
        const auto here=ac6::coopnews::Facts::of(s);
        a.news.step(here,t);
        const auto bytes=a.news.packet();
        const auto all=q.others();
        a.news.keep(all);
        if(bytes) for(const auto id:all) (void)q.toss(id,*bytes);
        const auto behind=a.news.answers();
        for(const auto& [id,past]:behind) (void)q.toss(id,past);             // also from the garage
        if(!behind.empty()) if(const auto turn=a.story.late()) for(const auto& [id,past]:behind) (void)q.toss(id,*turn);
        const auto lead=q.leader();
        a.story.step(m,s,q.crew()>0,lead && lead==q.self(),t,a.news.ended(),a.hostLine.cut(lead,q.hostQuiet(),lead && q.reaches(lead),a.news));
        if(const auto turn=a.story.packet()) for(const auto id:q.others()) (void)q.toss(id,*turn);
        const auto host=lead?a.news.of(lead):std::nullopt;
        if(const auto reply=a.errand.reply();reply!=home::Errand::Reply::none){
            a.watch.went(reply!=home::Errand::Reply::refused,t);
            if(reply==home::Errand::Reply::taken && a.watch.parts()) q.part();
        }
        a.watch.step(s,q.crew()>0 && !a.story.leads(),{lead!=0,q.hostQuiet(),lead && q.reaches(lead),host && q.hostOut() && home::along(host->mission,here.mission),a.news.ended() && a.story.settled(),true},t);
        const bool free=game.runs();
        if(a.watch.due() && free) a.errand.want(s.mission,s.script);else a.errand.drop();
        const auto state=a.finish.step(m,s,a.news.won(),t,[&]{return a.story.settle(m);});
        CHECK(state!=ac6::coopnews::MissionFinish::State::refused);
    }
};

// ---------------------------------------------------------------- the evening
struct Trouble {
    enum Kind {Line,LineCut,Dropped,Quit,Kill,Cut,Out,Boot,Defeat} kind;
    uint64_t at;int a,b;uint64_t length;bool done=false;
};
struct Evening {
    uint64_t seed;unsigned n;
    Rng plan,wire;
    steamside::Table t;
    std::vector<std::unique_ptr<Pc>> pc;
    uint64_t now=0;
    // The line.
    unsigned loss,doubles;int delay,jitter,posted=0;
    int ordered[4][4]{};
    uint64_t deadFrom[4][4]{},deadUntil[4][4]{};
    // How long this pilot flew in one piece, and had not heard the host for 12 s, and nobody had won. After three seconds of it he
    // goes home. Not who has lost (the game's way home is shut from that moment on), not who loads, and not once a win is told.
    uint64_t stretch[4]{},toldFor[4][2]{};                      // [1]: in the second mission of the sortie
    bool mustGo[4][2]{};                                        // and the same for a host that is gone in any other way
    // The pilots.
    std::array<Save,4> model{};                                // what each save has to be
    bool alive[4]{true,true,true,true},crew[4]{},apart[4][4]{},same[4][4]{};
    unsigned back[4]{};                                        // away until this round
    uint64_t killedAt[4]{},readyAt[4]{};
    struct Join {int step=0;uint64_t at=0;} join[4];
    int host=0,chosen=0;unsigned round=0,rounds;bool go=false,standsRead=false;
    uint64_t lastPlanned=0,winAt=0,began=0,droppedAt=0,secondAt=0;
    std::vector<Trouble> troubles;

    static Id id(int i){return steamside::kFirst+Id(i);}
    static int who(Id p){return int(p-steamside::kFirst);}
    static std::wstring name(int i){return std::wstring(L"PILOT ")+wchar_t(L'A'+i);}
    bool here(int i) const {return round>=back[i];}
    bool lineDead(int a,int b) const {return now<deadUntil[a][b];}

    explicit Evening(uint64_t s):seed(s),n(2+unsigned(s%3)),plan{s*0x2545F4914F6CDD1Dull+59},wire{s*0x9E3779B97F4A7C15ull+61},t(n){
        running=this;happened.clear();ticks=now=t.ms;
        delay=int(plan.in(1,6));jitter=int(plan.in(0,6));loss=unsigned(plan.in(0,20));t.world.nth=0;doubles=unsigned(plan.in(0,5));
        // The saves. The first pilot's, and the others' beside it.
        const uint8_t run=plan.chance(12)?2:1;
        std::vector<Past> way;Save first=alone(run,{},0);
        const size_t length=plan.chance(40)?0:size_t(plan.in(1,31));further(first,way,length,plan);
        for(unsigned i=0;i<n;++i){
            const auto kind=i?plan.in(0,99):0;auto& m=model[i];const char* what="the same";
            if(kind<55) m=first;
            else if(kind<70){m=first;auto w=way;further(m,w,size_t(plan.in(1,4)),plan);what="ahead";}
            else if(kind<85){m=alone(run,way,way.size()-std::min<size_t>(way.size(),size_t(plan.in(1,4))));what="behind";}
            else{std::vector<Past> w;const uint8_t other=plan.chance(25)?uint8_t(3-run):run;m=alone(other,{},0);further(m,w,length,plan);what=other==run?"another way":"another playthrough";}
            pc.push_back(std::make_unique<Pc>(int(i)));pc[i]->game.disk=m;
            say("%c: %s, playthrough %d, %d chapters over",'A'+i,what,m.run,m.chapters());
        }
        for(unsigned a=0;a<n;++a) for(unsigned b=0;b<n;++b) same[a][b]=a<b && model[a]==model[b];
        for(unsigned i=0;i<n;++i) pc[i]->start(t[i],now);
        rounds=unsigned(plan.in(5,15));posted=t.world.posted;
        if(n>2 && plan.chance(30)){back[n-1]=unsigned(plan.in(1,4));++tallied.late;}
        host=int(plan.in(0,n-1));if(!here(host)) host=0;
        say("seed %llu: %u PCs, line %d+%d frames, lost %u %%, twice %u %%, %u rounds",static_cast<unsigned long long>(seed),n,delay,jitter,loss,doubles,rounds);
    }
    ~Evening(){running=nullptr;}

    // Everything that was posted in this frame goes over the bad line; a dead one carries nothing (coop_campaign.cpp).
    void wireStep(){
        auto& sw=t.world;auto& q=sw.packets;
        const size_t fresh=std::min(q.size(),size_t(std::max(0,sw.posted-posted)));posted=sw.posted;
        std::vector<steamside::Packet> again;
        for(size_t k=q.size()-fresh;k<q.size();){
            auto& p=q[k];const int a=who(p.from),b=who(p.to);
            const bool sure=p.bytes.size()>3 && p.bytes[3]==1;    // the greeting: Steam brings it, once and in order
            if(!sure && wire.chance(loss)){q.erase(q.begin()+ptrdiff_t(k));continue;}
            int due=sw.frame+delay+int(wire.in(0,uint64_t(jitter)));
            if(sure){due=std::max(due,ordered[a][b]);ordered[a][b]=due;}
            p.due=due;
            if(!sure && wire.chance(doubles)){auto copy=p;copy.due+=int(wire.in(0,6));again.push_back(std::move(copy));}
            ++k;
        }
        for(auto& p:again) q.push_back(std::move(p));
        for(size_t k=0;k<q.size();){
            auto& p=q[k];const int a=who(p.from),b=who(p.to);
            bool drop=!alive[a] || !alive[b];
            if(!drop && lineDead(a,b)){
                const bool sure=p.bytes.size()>3 && p.bytes[3]==1;
                // A short break: Steam sends it again when the line is back. A long one: that connection is over.
                if(sure && deadUntil[a][b]-deadFrom[a][b]<10000) p.due=std::max(p.due,sw.frame+int((deadUntil[a][b]-now)/kStep)+1);
                else drop=true;
            }
            if(drop) q.erase(q.begin()+ptrdiff_t(k));else ++k;
        }
    }
    void add(Trouble::Kind k,uint64_t at,int a=0,int b=0,uint64_t length=0){troubles.push_back({k,at,a,b,length});lastPlanned=std::max(lastPlanned,at+(length>=kNever?0:length));}
    void out(int a){for(auto& [room,l]:t.world.lobbies) if(std::find(l.members.begin(),l.members.end(),id(a))!=l.members.end()) t.world.out(room,id(a));}
    void trouble(){
        for(size_t k=0;k<troubles.size();++k){
            const auto e=troubles[k];
            if(e.done || now<e.at) continue;
            troubles[k].done=true;
            auto& game=pc[size_t(e.a)]->game;
            switch(e.kind){
            case Trouble::Line:
                if(lineDead(e.a,e.b)) break;
                deadFrom[e.a][e.b]=deadFrom[e.b][e.a]=now;deadUntil[e.a][e.b]=deadUntil[e.b][e.a]=e.length>=kNever?kNever:now+e.length;
                if(e.length>=10000) add(Trouble::LineCut,now+10000,e.a,e.b);
                ++tallied.lines;say("the line %c-%c is dead for %lld ms",'A'+e.a,'A'+e.b,e.length>=kNever?-1ll:static_cast<long long>(e.length));
                break;
            case Trouble::LineCut:if(lineDead(e.a,e.b)) t.world.cut(id(e.a),id(e.b),5);break;
            case Trouble::Dropped:                             // its own way to Steam is broken, for all the others the host has left
                if(!alive[e.a]) break;
                for(unsigned b=0;b<n;++b) if(int(b)!=e.a){deadFrom[e.a][b]=deadFrom[b][e.a]=now;deadUntil[e.a][b]=deadUntil[b][e.a]=kNever;t.world.cut(id(e.a),id(int(b)),5);}
                out(e.a);droppedAt=now;++tallied.dropped;say("%c loses its way to Steam",'A'+e.a);
                break;
            case Trouble::Quit:
                if(!alive[e.a] || game.in!=Game::In::Body || game.man<int32_t>(sortie::off::Game_Request)!=-1) break;
                say("%c gives up",'A'+e.a);game.giveUp(now,true);++tallied.quits;
                if(e.length){back[e.a]=round+unsigned(e.length);++tallied.left;}
                break;
            case Trouble::Kill:
                if(!alive[e.a]) break;
                alive[e.a]=false;killedAt[e.a]=now;++tallied.kills;say("the program of %c is killed",'A'+e.a);
                add(Trouble::Cut,now+plan.in(3000,9000),e.a);add(Trouble::Out,now+plan.in(10000,14000),e.a);add(Trouble::Boot,now+plan.in(15000,30000),e.a);
                break;
            case Trouble::Cut:for(unsigned b=0;b<n;++b) if(int(b)!=e.a) t.world.cut(id(e.a),id(int(b)),5);break;
            case Trouble::Out:out(e.a);break;
            case Trouble::Boot:{
                auto old=std::move(pc[size_t(e.a)]->on);
                t.pcs[size_t(e.a)].reset();old.reset();
                t.pcs[size_t(e.a)]=std::make_unique<steamside::PC>(t.world,id(e.a),std::string("PILOT ")+char('A'+e.a));
                game.p.load=3000;auto flown=game.flown;pc[size_t(e.a)]->start(t[size_t(e.a)],now);game.flown=flown;
                alive[e.a]=true;join[e.a]={};say("%c starts the program again",'A'+e.a);
                break;}
            case Trouble::Defeat:game.p.failAt=now;++tallied.defeats;break;
            }
        }
    }

    // Who starts again takes the others with him, from the same checkpoint (coop_catch_up.hpp): mostly, he may not be heard.
    void together(){
        for(unsigned i=0;i<n;++i) if(auto& g=pc[i]->game;std::exchange(g.begins,false) && alive[i] && !plan.chance(25))
            for(unsigned k=0;k<n;++k) if(auto& o=pc[k]->game;k!=i && alive[k] && crew[k] && o.target==g.target && o.in==Game::In::Body && !lineDead(int(i),int(k)))
                o.p.withAt=now+plan.in(100,1200),o.p.withFrom=g.p.next==Pilot::Next::Checkpoint;
    }
    // The pilot at the lobby's rows.
    void lobby(int i){
        using namespace ac6::coopnative;
        auto& s=t[size_t(i)];const auto& v=s.now();
        if(!here(i)){if(v.in()) (void)s.press(Row::Leave);return;}
        if(v.in()){
            if(s.squad->leader()!=id(host)){(void)s.press(Row::Leave);join[i]={0,now+1500};return;}
            join[i]={};
            const auto& table=s.room().table_();
            if(i==host && chosen && table.mission!=chosen){(void)s.mission(chosen);return;}
            if(go && v.canReady && !v.ready && table.mission==chosen && now>=readyAt[i]){(void)s.press(Row::Ready);readyAt[i]=now+plan.in(500,2000);}
            return;
        }
        if(v.busy()) return;
        auto& j=join[i];
        if(now<j.at) return;
        if(i==host){
            if(v.page==Page::Main) (void)s.press(Row::First);else (void)s.press(Row::Leave);
            j.at=now+25000;return;
        }
        if(!t[size_t(host)].in() || t[size_t(host)].room().is()!=ac6::lobby::Role::Host){j.at=now+500;return;}
        if(j.step==0){if(v.page!=Page::Join) (void)s.press(Row::Second);j={1,now+1500};return;}
        if(v.page!=Page::Join){j={0,now+2000};return;}
        size_t k=0;
        while(k<v.choices.size() && v.choices[k].name!=name(host)) ++k;
        if(k==v.choices.size()){(void)s.press(Row::Leave);j={0,now+2000};return;}
        if(v.sheet!=k/kChoices){(void)s.press(Row::Ready);j.at=now+100;return;}
        (void)s.press(kRows[1+k%kChoices]);++tallied.joins;j={0,now+8000};
    }
    void frame(){
        t.ms+=kStep;++t.world.frame;now=ticks=t.ms;
        for(unsigned i=0;i<n;++i) if(alive[i]) pc[i]->frame(now);
        together();wireStep();trouble();
        for(unsigned i=0;i<n;++i) if(alive[i] && pc[i]->game.menu(now) && t[i].squad->crew()==0) lobby(int(i));
        watch();
    }
    const Flown* flown(int i,int mission) const {for(const auto& f:pc[size_t(i)]->game.flown) if(f.mission==mission) return &f;return nullptr;}
    // Since when is the host gone for this guest, for good?
    uint64_t hostGone(int i,bool lines=true) const {
        uint64_t at=kNever;
        if(killedAt[host]) at=std::min(at,killedAt[host]);
        if(droppedAt) at=std::min(at,droppedAt);
        for(const auto& f:pc[size_t(host)]->game.flown) if(f.quit) at=std::min(at,f.quit);
        const auto from=deadFrom[host][i],until=deadUntil[host][i];
        if(lines && from>=began && from && (until>=kNever || until-from>=17000)) at=std::min(at,from);
        return at;
    }
    // The same at this moment: a line that is back is not dead any more.
    uint64_t goneNow(int i) const {
        auto at=hostGone(i,false);
        if(lineDead(host,i) && deadFrom[host][i]>=began) at=std::min(at,deadFrom[host][i]);
        return at;
    }
    // Does anybody say that he has won it, so that the others may know?
    bool anyWin(int mission) const {for(unsigned k=0;k<n;++k) if(crew[k]) if(const auto* f=flown(int(k),mission);f && f->told) return true;return false;}
    // When does this pilot know for sure that the mission is won?
    uint64_t knows(int i,int mission) const {
        uint64_t at=kNever;
        for(unsigned k=0;k<n;++k) if(crew[k]) if(const auto* f=flown(int(k),mission);f && f->own){
            const bool gone=killedAt[k] && killedAt[k]<f->told+kReach;
            const bool cut=int(k)!=i && deadFrom[k][i]>=began && deadFrom[k][i]<f->told+kReach && deadUntil[k][i]+3000>f->told;
            if(int(k)==i) at=std::min(at,f->own);
            else if(f->told && !gone && !cut) at=std::min(at,f->told);
        }
        return at;
    }
    uint64_t firstWin(int mission) const {uint64_t at=kNever;for(unsigned k=0;k<n;++k) if(crew[k]) if(const auto* f=flown(int(k),mission);f && f->own) at=std::min(at,f->own);return at;}
    std::array<size_t,4> seen{};std::array<bool,4> seenEnd{},seenSent{},inSecond{};
    // In every frame of a sortie.
    void watch(){
        for(unsigned i=0;i<n;++i) if(alive[i] && crew[i] && !pc[i]->game.flown.empty()){
            const auto& f=pc[i]->game.flown.back();
            if(seen[i]!=pc[i]->game.flown.size()){seen[i]=pc[i]->game.flown.size();seenEnd[i]=seenSent[i]=false;}
            if(f.mission==kSecond && f.ran && !inSecond[i] && chosen==kDouble){           // the second half has a goal of its own
                inSecond[i]=true;
                if(!secondAt){secondAt=now+plan.in(6000,18000);lastPlanned=std::max(lastPlanned,secondAt);}
                pc[i]->game.p.winAt=std::max(secondAt,now+3000);
            }
            if(!seenEnd[i] && f.forAll){seenEnd[i]=true;++tallied.forAll;CHECK(firstWin(f.mission)<=now);}   // ended for all, and nobody has won it
            // Won by one is won by all, five seconds later. At a fork the host may have to answer first.
            const auto& g=pc[i]->game;
            // He can be sent home now, and is told so.
            const bool flies=int(i)!=host && g.in==Game::In::Body && g.man<int32_t>(sortie::off::Game_Request)==-1 && !anyWin(f.mission);
            stretch[i]=flies && lineDead(host,int(i)) && now-deadFrom[host][i]>=12000?stretch[i]+kStep:0;
            const size_t leg=chosen!=kSecond && f.mission==kSecond;
            toldFor[i][leg]=std::max(toldFor[i][leg],stretch[i]);
            if(const auto gone=flies && !(f.mission==kSecond && !flown(host,kSecond))?goneNow(int(i)):kNever;gone!=kNever){
                const auto from=std::max(gone,f.ran);
                mustGo[i][leg]|=now>=std::max(from+kGiveUp,g.bodyAt+kToldAgain);
                CHECK(now<=std::max(from+20500,g.bodyAt+kToldAgain));       // the host is gone, and he flies on
            }
            if(const auto w=knows(int(i),f.mission);w!=kNever && g.in==Game::In::Body && g.man<int32_t>(sortie::off::Game_Request)==-1)
                CHECK(now<std::max(w,g.bodyAt)+(forks(f.mission)?45000:8500));
            if(!seenSent[i] && f.sent){
                seenSent[i]=true;++tallied.sent;
                const auto* h=flown(host,f.mission);
                const bool half=f.mission==kSecond && !h;      // the host is not in the second half at all
                const auto gone=hostGone(int(i));
                CHECK(int(i)!=host);
                CHECK(half || gone<=now);                      // sent home, and the host is there
                CHECK(knows(int(i),f.mission)+kReach>std::min(gone,now));     // sent home although it was won, and he could know it, before the host was gone
                // Nobody goes home while his world loads, and after it he is told for a while again: 1 + 5 s at most, and his own first way in longer.
                CHECK(half || now<=std::max({gone+20500,f.ran+20500,g.bodyAt+kToldAgain}));   // too late
                if(!half && !droppedAt && gone==deadFrom[host][i] && f.ran<=gone) CHECK(now-gone>=14000);   // too early
            }
        }
    }
    void run(uint64_t ms){for(const auto end=now+ms;now<end;) frame();}
    bool home() const {
        for(unsigned i=0;i<n;++i) if(!alive[i] || !pc[i]->game.atHome || !pc[i]->game.menu(now) || pc[i]->on->trip.where()!=sortie::Where::Garage) return false;
        return true;
    }

    // Who is there tonight gets together, the host picks a mission, everybody is READY.
    void lobbyStage(){
        const auto begin=now;
        unsigned there=0;for(unsigned i=0;i<n;++i) there+=here(int(i));
        for(unsigned i=0;i<n && there<2;++i) if(!here(int(i))){back[i]=round;++there;}
        if(!here(host) || plan.chance(22)){const int was=host;do host=int(plan.in(0,n-1));while(!here(host));tallied.hosts+=host!=was;}
        go=false;chosen=0;
        const auto& mine=model[size_t(host)];
        auto list=mine.list();std::vector<int> old,oldForks;
        for(const auto& r:kRoll) if(mine.done(r.mission)){old.push_back(r.mission);if(forks(r.mission)) oldForks.push_back(r.mission);}
        const bool again=!old.empty() && (list.empty() || plan.chance(14));
        const auto& from=again?(!oldForks.empty() && plan.chance(40)?oldForks:old):list;
        CHECK(!from.empty());                                  // nothing the host could play
        chosen=from[size_t(plan.in(0,from.size()-1))];
        say("round %u: %c is the host, mission %d%s",round+1,'A'+host,chosen,again?" (replay)":"");
        if(!again){                                            // by the own game's list, not by the rule's
            const auto marks=sortie::Marks::read(pc[size_t(host)]->game.g);CHECK(marks && marks->next(chosen));
        }
        while(true){
            frame();
            bool all=true;
            for(unsigned i=0;i<n;++i) if(here(int(i))) all=all && t[i].in() && t[i].squad->leader()==id(host) && t[i].squad->members().size()+1>=std::min(4u,count()) && t[i].room().table_().mission==chosen;
            if(all && !go){go=true;for(unsigned i=0;i<n;++i) readyAt[i]=now+plan.in(600,3000);}
            CHECK(now-begin<150000);                           // stuck in the lobby
            // As the host's game is asked: what the list says about everybody's save.
            if(go && !standsRead && pc[size_t(host)]->on->trip.where()!=sortie::Where::Garage){
                standsRead=true;
                for(const auto& s:t[size_t(host)].room().table_().seats) if(s.crew){
                    const auto& m=model[size_t(who(s.id))];using ac6::lobby::Stand;
                    CHECK(s.stand==(m.offered(chosen)?Stand::Next:m.done(chosen)?Stand::Done:Stand::Locked));
                }
            }
            if(t[size_t(host)].squad->crew()) break;
        }
        for(unsigned i=0;i<n;++i) crew[i]=false;
        for(const auto& s:t[size_t(host)].room().table_().seats) if(s.crew) crew[size_t(who(s.id))]=true;
        for(unsigned i=0;i<n;++i) CHECK(crew[i]==here(int(i)));    // everybody who was READY goes along
        // One sortie in a round: who is home first is not READY again at once, or the mission flies twice before it is looked at.
        go=standsRead=false;
    }
    unsigned count() const {unsigned c=0;for(unsigned i=0;i<n;++i) c+=here(int(i));return c;}

    void plans(){
        began=now;secondAt=droppedAt=0;seen={};seenEnd=seenSent=inSecond={};
        for(auto& k:killedAt) k=0;
        winAt=now+plan.in(17000,38000);lastPlanned=winAt;
        const auto wayAt=plan.chance(60)?winAt-plan.in(500,9000):kNever;
        const uint64_t asked=plan.in(3000,9000),checkpoint=plan.chance(45)?plan.in(500,asked):0;const bool past=plan.chance(50);   // the same place for all
        for(unsigned i=0;i<n;++i){
            auto& g=pc[i]->game;g.flown.clear();auto& p=g.p;p=Pilot{};
            p.load=plan.in(1500,6000);p.wayIn=plan.in(800,2500);p.askAfter=asked+(plan.chance(50)?plan.in(0,600):plan.in(0,7000));p.presses=plan.chance(80)?plan.in(300,3000):plan.in(5000,20000);
            for(auto& a:p.answers) a=int(plan.in(1,2));
            const auto quick=plan.in(0,99);
            p.lag=int64_t(quick<65?plan.in(0,1200):quick<85?plan.in(1200,4900):plan.in(5000,9000));p.sees=!plan.chance(12);
            p.winAt=winAt;p.wayAt=wayAt;p.way=wayAt!=kNever && !plan.chance(12);p.wayLag=int64_t(plan.chance(80)?plan.in(0,900):plan.in(900,5000));
            p.checkpoint=checkpoint;p.past=past;
            p.tail=plan.in(2000,14000);p.ownTail=plan.chance(50)?2200:plan.in(2000,14000);p.late=plan.chance(50);p.radio=uint64_t(plan.chance(40)?100:plan.in(100,12000));p.film=plan.chance(50);
            p.talks=plan.chance(80)?plan.in(300,1500):plan.in(1500,9000);
        }
        pc[size_t(plan.in(0,n-1))]->game.p.sees=true;
        const auto somebody=[&]{int i;do i=int(plan.in(0,n-1));while(!crew[i]);return i;};
        const auto guest=[&]{int i;do i=somebody();while(i==host);return i;};
        const auto when=[&]{return plan.chance(50)?winAt-3000+plan.in(0,9000):began+plan.in(5000,winAt-began+4000);};
        const auto lost=[&](int i){
            auto& p=pc[size_t(i)]->game.p;const auto k=plan.in(0,99);p.next=k<60?Pilot::Next::Again:k<90?Pilot::Next::Checkpoint:Pilot::Next::Home;
            add(Trouble::Defeat,began+plan.in(9000,winAt-began+1500),i);
        };
        if(plan.chance(12)) pc[size_t(somebody())]->game.p.load=plan.in(15000,32000);
        if(plan.chance(20)) lost(somebody());
        if(plan.chance(6)){const auto next=Pilot::Next(plan.in(0,1));const auto at=began+plan.in(9000,20000);for(unsigned i=0;i<n;++i) if(crew[i]){pc[i]->game.p.next=next;add(Trouble::Defeat,at+plan.in(0,1500),int(i));}}
        const auto k=plan.in(0,99);
        if(k<45){}                                             // a quiet sortie
        else if(k<60){static constexpr uint64_t lengths[]{3000,8000,12000,22000,kNever};add(Trouble::Line,when(),host,guest(),lengths[plan.in(0,4)]);}
        else if(k<64){const int a=guest(),b=somebody();if(a!=b) add(Trouble::Line,when(),a,b,plan.chance(50)?3000:12000);}
        else if(k<68){const auto at=when();const auto length=plan.chance(40)?uint64_t(12000):kNever;for(unsigned i=0;i<n;++i) if(int(i)!=host && crew[i]) add(Trouble::Line,at,host,int(i),length);}
        else if(k<72) add(Trouble::Dropped,when(),host);
        else if(k<79) add(Trouble::Quit,when(),host,0,plan.chance(30)?plan.in(1,3):0);
        else if(k<86) add(Trouble::Quit,when(),guest(),0,plan.chance(50)?plan.in(1,3):0);
        else if(k<93) add(Trouble::Kill,when()+(plan.chance(30)?plan.in(0,14000):0),host);
        else add(Trouble::Kill,when()+(plan.chance(30)?plan.in(0,14000):0),guest());
        ++tallied.sorties;tallied.forks+=forks(chosen);
        say("  to be won at %.1f s",double(winAt)/1000);
    }
    void missionStage(){
        for(unsigned i=0;i<4;++i){stretch[i]=toldFor[i][0]=toldFor[i][1]=0;mustGo[i][0]=mustGo[i][1]=false;}
        plans();
        while(true){
            frame();
            bool flew=true;for(unsigned i=0;i<n;++i) if(crew[i] && alive[i]) flew=flew && !pc[i]->game.flown.empty();
            if(flew && now-began>3000 && home()) break;
            CHECK(flew || now-began<65000);                    // a pilot of the crew did not go along
            CHECK(now<lastPlanned+182000);                     // stuck: not everybody is home
        }
        judge();troubles.clear();
        for(auto& row:deadUntil) for(auto& x:row) x=std::min(x,now);
        for(auto& row:deadFrom) for(auto& x:row) x=0;
    }

    enum class Verdict:uint8_t {No,Yes,Either};
    // Does this mission belong into that save, if it is the next one there?
    Verdict verdict(int i,int mission) const {
        const auto* f=flown(i,mission);const size_t leg=chosen!=kSecond && mission==kSecond;
        if(!f || f->quit) return Verdict::No;                  // not flown to the end, by the pilot's own choice
        if(killedAt[i]) return f->clear && f->clear<=killedAt[i]?Verdict::Yes:Verdict::No;
        const auto won=firstWin(mission);
        if(won==kNever) return Verdict::No;
        if(i==host) return Verdict::Yes;
        if(mission==kSecond && !flown(host,kSecond) && hostGone(i)==kNever) return Verdict::Either;   // the host is home already, by his own save
        auto gone=hostGone(i);
        // A line that was back before he had flown for three seconds after the twelfth, because he had lost or his world loaded: as if nothing had been.
        if(gone!=kNever && gone==deadFrom[host][i] && deadUntil[host][i]<kNever && !f->sent && toldFor[i][leg]<3600){
            if(toldFor[i][leg]>=2100) return Verdict::Either;
            gone=hostGone(i,false);
        }
        if(gone==kNever) return Verdict::Yes;
        if(const auto k=knows(i,mission);k!=kNever && k+kReach<=gone) return Verdict::Yes;
        // Sent home, or it was time to be: nothing of it is kept. Who had lost it, or whose world loaded, could not be sent home then,
        // and a win that is told before he can be is his as well.
        return f->sent || mustGo[i][leg] || toldFor[i][leg]>=3600?Verdict::No:Verdict::Either;
    }
    // The line to the host broke before he could tell how it has ended, and was still dead when this pilot's script wrote the clear.
    bool unheard(int i,int mission) const {
        const auto *f=flown(i,mission),*h=flown(host,mission);const auto from=deadFrom[host][i];
        return f && f->clear && from>=began && (!h || !h->told || from<h->told+kReach) && from<f->clear && deadUntil[host][i]>=f->clear;
    }
    // Everybody is home: every save against the rule.
    void judge(){
        std::array<bool,4> smooth{};
        std::vector<int> order{host};for(unsigned i=0;i<n;++i) if(int(i)!=host) order.push_back(int(i));
        std::vector<int> all{chosen};if(chosen==kDouble) all.push_back(kSecond);
        std::map<int,bool> hostKept;uint8_t hostFlags=0;
        for(const int i:order){
            judged=i;
            auto& game=pc[size_t(i)]->game;const Save is=game.save();Save must=model[size_t(i)];
            CHECK(!game.g.flag(5051));                         // the next mission would be over at once
            CHECK(is==game.disk);
            smooth[size_t(i)]=crew[i] && !killedAt[i];
            if(crew[i]) for(const int m:all){
                const auto* f=flown(i,m);
                const int wrote=is.clears[ix(m)]-must.clears[ix(m)];
                if(f) ++tallied.legs;
                CHECK(wrote>=0 && wrote<=1);                   // a clear is written once
                if(!must.offered(m)){CHECK(!wrote);if(f) ++tallied.replays;continue;}      // a replay, or further on: nothing of it
                const auto v=verdict(i,m);
                if(v!=Verdict::Yes) smooth[size_t(i)]=false;
                CHECK(v!=Verdict::Yes || wrote);               // his next mission is won, and not in his save
                CHECK(v!=Verdict::No || !wrote);               // in his save, and it was not won with the host there
                if(m==kSecond && f && !flown(host,m)){++tallied.halves;tallied.halvesKept+=wrote!=0;}
                ++(v==Verdict::Yes?tallied.own:v==Verdict::No?tallied.none:tallied.either);if(v==Verdict::Either) tallied.eitherKept+=wrote!=0;
                if(!wrote){
                    if(m==5050 && f && f->wrote && is.flag(8020) && !must.flag(8020)){must.raise(8020);++tallied.over;}   // see the top of this file
                    continue;
                }
                // The turn of the story: the host's, as his save has it, or as he answered when this sortie is not in his save.
                int turn=0;
                if(forks(m)){
                    turn=m==5050?is.flag(8020):m==2100?is.flag(8021):m==2170?is.flag(8103):is.flag(8101);
                    const auto* h=flown(host,m);
                    if(i==host){if(m!=5050) CHECK(turn==h->turn);}
                    else if(const bool alike=(hostFlags&turnFlags(m))==(is.flags&turnFlags(m));hostKept[m]){
                        // the same story as the host's. Not to be had: a flag of a try before this evening's sortie stays, as for a pilot alone;
                        // and where the host was lost at the moment of the decision, his own script's turn is right as well, if it is whole.
                        if(alike) ++tallied.same;
                        else if(!asks(m) && turn && (must.flags&turnFlags(m))) ++tallied.stays;
                        else{CHECK((v==Verdict::Either || unheard(i,m)) && turn==f->turn);++tallied.apart;}
                    }
                    else if(v==Verdict::Yes && h && h->turn>=0 && h->replay) CHECK(turn==h->turn);   // the host's answer of this time
                    else if(asks(m) && h && !h->gave.empty()) CHECK(std::find(h->gave.begin(),h->gave.end(),turn)!=h->gave.end());
                    if(asks(m) && i!=host && std::find(game.p.answers.begin(),game.p.answers.end(),turn+1)==game.p.answers.end()) ++tallied.turnsOther;
                }
                must.clear(m,turn);if(i==host) hostKept[m]=true;
            }
            must.open();
            CHECK(is.flags==must.flags);                       // the flags of the story
            for(size_t k=0;k<kMissions;++k) CHECK((is.bits[k]&kDone)==(must.bits[k]&kDone));
            CHECK(is.bits==must.bits);                         // what is open now
            CHECK(is==must);
            CHECK(is.over() || !is.list().empty());            // a save has always a mission to go on with, until the story is over
            if(i==host) hostFlags=is.flags;
            model[size_t(i)]=is;
        }
        judged=-1;
        for(unsigned a=0;a<n;++a) for(unsigned b=0;b<n;++b) apart[a][b]=apart[a][b] || !smooth[a] || !smooth[b];
    }
    int judged=-1;
    void play(){
        for(round=0;round<rounds;++round){
            lobbyStage();missionStage();
            for(auto& c:crew) c=false;
            run(plan.in(200,2500));
        }
        // Who began together and stayed together has the same story.
        for(unsigned a=0;a<n;++a) for(unsigned b=a+1;b<n;++b) if(same[a][b] && !apart[a][b]){++tallied.pairs;CHECK(pc[a]->game.save()==pc[b]->game.save());}
    }
};
void tell(const char* what,int line){
    std::fprintf(stderr,"\ncoop story evening line %d: %s\n",line,what);
    if(!running){std::fflush(stderr);return;}
    auto& c=*running;
    std::fprintf(stderr,"seed %llu, %u PCs, round %u, at %.2f s (run it alone: coop_story_evening_test.exe %llu %llu)\n",static_cast<unsigned long long>(c.seed),c.n,c.round+1,double(c.now)/1000,
                 static_cast<unsigned long long>(c.seed),static_cast<unsigned long long>(c.seed));
    if(c.judged>=0) std::fprintf(stderr,"  it is the save of %c\n",'A'+c.judged);
    for(unsigned i=0;i<c.n && i<c.pc.size();++i){
        auto& p=*c.pc[i];
        if(!p.on || !c.t.pcs[i]){std::fprintf(stderr,"  %c: not running\n",'A'+i);continue;}
        const auto& s=p.on->mission.now();const auto save=p.game.save();
        std::fprintf(stderr,"  %c%s: in=%d mission=%d replay=%d outcome=%d question=%d waits=%d | lobby in=%d role=%d crew=%u note=%d | chapters %d flags %02x, by the rule %02x\n",'A'+i,c.alive[i]?"":" (killed)",
                     int(p.game.in),p.game.mission(),p.game.replay(),int(s.outcome),p.game.question,p.on->story.waiting(),c.t[i].in(),int(c.t[i].room().is()),p.squad().crew(),int(c.t[i].room().note()),
                     save.chapters(),save.flags,c.model[i].flags);
        for(const auto& f:p.game.flown) std::fprintf(stderr,"      flew %d%s from %.1f, ran %.1f, own end %.1f, for all %.1f, clear %.1f, quit %.1f, sent home %.1f, turn %d, answers given %zu\n",f.mission,f.replay?" (replay)":"",
                     double(f.began)/1000,double(f.ran)/1000,double(f.own)/1000,double(f.forAll)/1000,double(f.clear)/1000,double(f.quit)/1000,double(f.sent)/1000,f.turn,f.gave.size());
        for(size_t k=0;k<kMissions;++k) if(save.bits[k]!=c.model[i].bits[k] || save.clears[k]!=c.model[i].clears[k])
            std::fprintf(stderr,"      mission %d: marks %d cleared %d, before this round %d and %d\n",kRoll[k].mission,save.bits[k],save.clears[k],c.model[i].bits[k],c.model[i].clears[k]);
    }
    for(const auto& line_:happened) std::fprintf(stderr,"  %s\n",line_.c_str());
    std::fflush(stderr);
}
void atEnd(){if(running) tell("a check of the stand-ins ended the program",0);}
}  // namespace

int main(int argc,char** argv){
    std::atexit(atEnd);
    uint64_t from=1,to=0;
    if(argc>=3){from=std::strtoull(argv[1],nullptr,10);to=std::strtoull(argv[2],nullptr,10);}
    goOn=argc>=4;
    const double budget=argc>=4?std::atof(argv[3]):1e9;   // seconds
    const auto begin=std::chrono::steady_clock::now();
    const auto spent=[&]{return std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();};
    unsigned played=0,failed=0;double hours=0;
    std::map<int,std::pair<unsigned,uint64_t>> by;             // check -> how often, the first seed
    for(uint64_t seed=from;to?seed<=to && spent()<budget:spent()<15;++seed){
        try{
            Evening e(seed);
            try{e.play();}catch(const Failed& f){++failed;auto& x=by[f.line];if(!x.first++) x.second=seed;}
            hours+=double(e.now)/3.6e6;
        }catch(const Failed& f){++failed;auto& x=by[f.line];if(!x.first++) x.second=seed;}
        ++played;
    }
    const auto& a=tallied;
    std::printf("coop story evening: seeds %llu to %llu, %u played, %u failed, %.1f h of play in %.0f s\n",static_cast<unsigned long long>(from),static_cast<unsigned long long>(from+played-1),played,failed,hours,spent());
    std::printf("  sorties %u (%u of the five forks), missions on all PCs %u: the next one there, kept %u, not kept %u, at the decision %u (%u kept); a replay or further on %u; ended for all %u\n",
                a.sorties,a.forks,a.legs,a.own,a.none,a.either,a.eitherKept,a.replays,a.forAll);
    std::printf("  sent home %u, gave up %u, killed %u, dead lines %u, lost Steam %u, defeats %u, again %u, from the checkpoint %u, came late %u, stayed away %u, other hosts %u, joins %u\n",
                a.sent,a.quits,a.kills,a.lines,a.dropped,a.defeats,a.again,a.fromCheckpoint,a.late,a.left,a.hosts,a.joins);
    std::printf("  pairs of friends who stayed together to the end %u, the host's turn against the own wish %u; open questions: flag of a mission not kept %u, second halves without the host %u (%u kept)\n",
                a.pairs,a.turnsOther,a.over,a.halves,a.halvesKept);
    std::printf("  a guest's turn of a fork: the host's %u, there before the sortie %u, his own when the host was lost %u\n",a.same,a.stays,a.apart);
    for(const auto& [line,x]:by) std::printf("  check at line %d failed %u times, first with seed %llu\n",line,x.first,static_cast<unsigned long long>(x.second));
    std::fflush(stdout);
    return failed?1:0;
}
