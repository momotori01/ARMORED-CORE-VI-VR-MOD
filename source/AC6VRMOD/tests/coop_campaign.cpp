// A whole evening of co-op, thousands of times: two to four whole PCs in one process go lobby -> READY -> sortie -> shot
// down, standby beside a friend, restart -> won by one, ended for all -> garage, same lobby -> the next mission, over a
// line with delay, jitter, loss, doubles and another order, with pilots who leave, programs that are killed, lines that
// are dead for 3 s, 12 s or for ever, a host who disappears or gives up, everybody down at once, one who loads slowly or
// stands still, one who lies there at 100 % and never touches the starter, and the restart from the checkpoint. Every run
// is made of its seed alone.
//
// Each PC: the real squad on the stand-in for Steam (coop_squad_steam.cpp), the real ACs on the fake game
// (coop_partner_game.hpp), and joined in the order of addon.cpp's flySquad: shareMission (MissionNews), followHost
// (coophome::Watch), Flight, CoopAir with the Squadron's company and friends, shareFighters; then the game's thread:
// Squadron::work, the game's update, SquadDown::update.
//
// Left out, and so not covered: the enemies (shareFoes; only the AP and the strain of one are told, unchecked), what the
// scripts do with ScriptHelp, the story (its leads() is "host when
// the crew went out" here), catch up (so "again" is every pilot's own, all by the same plan), cutscenes and their skip,
// the ally lock and its permission, the tags, the voice, AC TEST. Stand-ins of the test for what needs the real game:
//   mission_progress   Cabin::st is the truth of the fake game (loads, the way in, the end, the result screen)
//   MissionFinish      `finishAfter` ms after MissionNews::won() the mission ends as won, whatever comes in between: the script
//                      has seen the flag (the running game: 2.2 s in AC TEST, 11.6 s in mission 7970)
//   Errand and Way     Watch::due() is taken at once unless the end is decided, as Way::bar says
//   the game's end     the mark of destroy() is "failed" 1.5 s later; every load makes the world anew (newWorld)
// The first lobby is gathered on a good line (the helpers of coop_squad_steam.cpp have fixed waits); everything after
// that, every lobby made anew included, is on the bad one. A killed program is not started again.
//
// The bounds that are checked (ms): kLobby from "everybody home" to the next sortie, kHome from the last planned trouble
// or the win to "everybody in the garage", and the smaller ones beside each check.
//
//   coop_campaign_test.exe            the seeds from 1 on that fit into 75 s (COOP_CAMPAIGN_SECONDS=<s>: into so many), and
//                                     stops at the first failure. The number is printed; a fixed one is still to be set
//   coop_campaign_test.exe FROM TO    these seeds; with a third argument, seconds: go on after a failure for so long at
//                                     most, and count the failures by check
#include "coop_fighters.hpp"
#include "coop_squad_steam.hpp"
#include "coop_squadron.hpp"
#include "coop_mission_news.hpp"
#include "coop_air.hpp"
#include "coop_home.hpp"
#include "coop_partner_game.hpp"
#include "coop_foes_strain.hpp"
#include "coop_script_help.hpp"
#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#undef CHECK
#define main steam_main
namespace steamside {
#include "coop_squad_steam.cpp"
}
#undef main
#undef CHECK

namespace {
using ac6::steamsquad::SteamSquad;
using Id=ac6::steamsquad::Id;
using Where=ac6::coopsortie::Where;
using Outcome=ac6::progress::Outcome;
constexpr int32_t kGarage=9001,kFull=11510;
constexpr uint64_t kLobby=150000,kHome=130000,kNever=~0ull;
const unsigned kRounds=[]{const char* n=std::getenv("COOP_CAMPAIGN_ROUNDS");const int r=n?std::atoi(n):0;return r>0?unsigned(r):3u;}();
const bool endless=kRounds>3;                                  // nobody stays away for good
uint64_t ticks=1000;
uint64_t clockNow(){return ticks;}
bool burst(const ac6::mem::Memory&,ac6::downed::Burst){return true;}
cp::Parts variant(int n){auto p=mine;p.id[Slot::Head]+=n*100;return p;}
const ac6::downed::Body body=ac6::downed::Body::around({100,5,50});

// What happened last, for the report of a failure.
std::deque<std::string> happened;
void say(const char* form,...){
    char text[200];va_list a;va_start(a,form);std::vsnprintf(text,sizeof text,form,a);va_end(a);
    char line[240];std::snprintf(line,sizeof line,"%9.2f s  %s",double(ticks)/1000,text);
    happened.emplace_back(line);if(happened.size()>24) happened.pop_front();
}
struct Failed {int line;};
struct Campaign;
Campaign* running=nullptr;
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
struct Tallied {unsigned sat{},satWon{},satHome{},satLast{};uint64_t satLongest{};   // who never touched the starter: for a minute or more, and how it ended
    unsigned backs{},films{},sorties{},shots{},restarts{},lost{},wins{},forAll{},homes{},kills{},lines{},loners{},leaves{},retries{},frozen{},slow{},joins{};
    // The tighter bounds that are no checks, for reasons of the line (see where they are counted): only counted, so that a
    // source that gets slower shows in the output.
    unsigned win3Asked{},win3Missed{},homeEarly{},homeShortLine{},homeAsked{},aloneAsked{},aloneLate{};} tallied;

struct Cabin {                         // what the add-on of one PC has beside the squad, and the game under it
    enum class In : uint8_t {Garage,Loading,Mission};
    static constexpr uintptr_t hull=World::me+0x20000,state=World::me+0x60000;
    World w;
    cp::Squadron acs{w,reset,clockNow,burst};
    SteamSquad& squad;
    steamside::PC& seat;
    cp::Flight<SteamSquad> flight{squad,acs};
    ac6::VoiceExchange exchange;
    ac6::CoopAir air{exchange};
    ac6::CoopAir::Cabin c;
    ac6::coopnews::MissionNews news;
    ac6::coophome::Watch watch;
    ac6::coopfighters::Fighters able;
    ac6::progress::State st;           // the truth of this game
    // What the PCs tell each other about one enemy and the scripts, as coop_two_pcs.cpp has it: each over its own first
    // byte. Only so that these packets are on the line, too; what they say is not checked here.
    using Strain=ac6::coopfoes::SharedStrain;
    static inline const ac6::coopfoes::Key foe{0x13800001,30200000,0};
    ac6::coopscript::ScriptHelp help;
    Strain strain;
    ac6::coopfoes::SharedDamage foeAp;
    Strain::Added mine,theirs;bool falls=false;unsigned begun=0;int32_t left=100000;
    void enemies(const ac6::coopnews::Facts& facts,uint64_t ms){
        if(facts.load!=begun){begun=facts.load;strain.begin(facts.mission,begun,ms);foeAp.begin(facts.mission,begun,ms);left=100000;mine=theirs={};}
        help.keep(squad.others());help.step(facts.mission,st.loaded?facts.load:0,ms,[](uint32_t){return false;});
        if(const auto b=help.packet(ms)) send(*b);
        if(facts.mission!=kGarage){
            const auto more=strain.step(foe,{std::exchange(mine,{}),{},{}},std::exchange(falls,false),ms);
            theirs.quick+=more.quick;theirs.lasting+=more.lasting;
            if(more.begins) falls=true;
            if(const auto is=foeAp.step(foe,left,ac6::coopfoes::SharedDamage::By::Own,ms)) left=*is;
            for(auto& b:strain.packets(ms)) send(b);
            if(const auto b=foeAp.packet(ms)) send(*b);
        }
    }
    std::vector<ac6::coopnews::Word> words;
    In in=In::Garage;
    int number;unsigned known=0;
    int32_t target=kGarage,flyMission=kGarage;
    uint64_t flyLoad=1,loadEnd=0,runAt=0,decidedAt=0,doomAt=0,wonAt=0,finishAfter=500;
    bool film=false;                                           // the game shows one: no controls, and the world stands
    bool wasLoading=false,retry=false,flying=false,led=false,twice=false,tooBig=false;
    Id ledBy=0;
    // What the campaign remembers of it.
    uint64_t homeAt=0,pressedAt=0,readySince=0,endedAt=0,aloneAt=0,runningSince=0,inPlay=0,stepped=0,downAt=0,upAt=0,restartedAt=0;
    unsigned leftLooks=0,fails=0,abandons=0,aloneWrites=0,aloneEarly=0,wordsRead=0,tries=0;
    bool wasDown=false,wasReady=false,wasDoomed=false,played=false,fights=false;
    uint64_t wasLoad=0;

    Cabin(steamside::PC& pc,int n):squad(*pc.squad),seat(pc),number(n){
        stand(spot());
        w.poke(World::me+0x30000+ac6::mem::off::Phys_Orientation,std::array<float,4>{0,1,0,0});
        w.block(hull,0x400);w.poke<uint64_t>(World::me+0x10000+ac6::mem::off::Mod_Data,hull);
        w.block(state,0x40);w.poke<uint64_t>(World::me+0x50000+0xC8,state);   // where the game says that it is destroyed
        w.poke(World::own+cp::Paint::kAt,colours(n+1).raw);
        squad.paints([this]{return cp::Paint::own(w);});
        squad.shared.push_back([this](Id from,std::span<const uint8_t> b){
            const int takers=int(news.hear(from,b))+int(able.hear(from,from==squad.leader(),b))+int(help.hear(from,b,ticks))+int(strain.hear(from,b,ticks))+int(foeAp.hear(from,b,ticks));
            twice=twice || takers>1;                           // no packet is for two of them
        });
        st.mission=kGarage;st.load=1;st.loaded=true;
        acs.onGameThread();
        fresh();
    }
    ~Cabin(){squad.shared.clear();squad.paints({});acs.end();}
    float spot() const {return 100.f+40.f*float(number);}
    float x=0,z=50;
    void stand(float to,float along=50){x=to;z=along;w.poke(World::me+0x30000+ac6::mem::off::Phys_Position,ac6::mem::Vec3{to,5,along});}
    void fresh(){                      // a new AC of the game, where the last one was in memory
        w.poke<int32_t>(hull+ac6::revive::off::Data_Hp,7000+number);w.poke<int32_t>(hull+ac6::revive::off::Data_MaxHp,kFull);
        w.poke<uint8_t>(hull+ac6::revive::off::Data_Flags,uint8_t(0));w.poke<uint8_t>(World::me+0x366,uint8_t(0));
        stand(spot());
    }
    int32_t ap() const {return w.peek<int32_t>(hull+ac6::revive::off::Data_Hp);}
    bool doomed() const {return w.peek<uint8_t>(World::me+0x366)&1;}           // the game destroys it in its next update
    bool open() const {return in==In::Mission && st.running && st.outcome==Outcome::open;}
    // Every load of a map takes the old world down and makes another one (0x141263F50 and 0x141264400, WorldChrMan with all
    // characters and with the one maker of them): what the maker was doing for the old one is over.
    void newWorld(){
        for(unsigned i=0;i<w.count;++i){
            const auto c=Game::first+i*0x100000ull;
            if(!onTheMap(c)) continue;
            for(const auto off:{0ull,0x10000ull,0x20000ull,0x30000ull,0x40000ull,0x50000ull,0x60000ull,0x70000ull,0xA0000ull,0xB0000ull}) w.blocks.erase(c+off);
            w.removed.push_back(c);
        }
        w.block(Game::list,16*128);w.block(Game::made,8*8);w.makes=0;
        w.poke<uint64_t>(Game::wcm+cf::off::WCM_MadeEnd,Game::made);
        w.block(Game::creator,0x400);w.poke<uint64_t>(Game::creator,w.base()+cf::rva::CreatorVtable);w.poke<uint8_t>(Game::creator+cf::off::Cr_Idle,1);
        w.poke<int32_t>(Game::creator+cf::off::Cr_Chara,77);w.poke<uint8_t>(Game::creator+cf::off::Cr_Repeat,1);w.poke(Game::creator+cf::off::Cr_Ring,3.f);
    }
    // The game: another world is asked for, and is there.
    void depart(int32_t to,uint64_t ms,uint64_t took){in=In::Loading;target=to;loadEnd=ms+took;st.mission=to;st.loaded=false;st.running=false;decidedAt=doomAt=wonAt=0;}
    void arrive(uint64_t ms){
        ++st.load;st.loaded=true;newWorld();fresh();played=fights=false;
        if(target==kGarage){in=In::Garage;if(st.outcome!=Outcome::abandoned) st.outcome=Outcome::open;seat.at=Where::Garage;}
        else{in=In::Mission;st.outcome=Outcome::open;runAt=ms+1000;++tries;}
    }
    void giveUp(uint64_t ms){st.outcome=Outcome::abandoned;++abandons;depart(kGarage,ms,3000);}
    void win(uint64_t ms){st.outcome=Outcome::succeeded;decidedAt=ms;}
    [[nodiscard]] bool onTheMap(uintptr_t chr) const {return !std::count(w.removed.begin(),w.removed.end(),chr);}
    template<class Bytes> void send(const Bytes& b){
        tooBig=tooBig || b.size()>cp::motion::kMost;
        for(const Id id:squad.others()) (void)squad.toss(id,b);
    }
    void step(uint64_t ms){
        homeAt=0;
        if(in==In::Loading && ms>=loadEnd) arrive(ms);
        if(in==In::Mission){
            if(!st.running && st.outcome==Outcome::open && ms>=runAt){st.running=true;runningSince=ms;}
            if(open()){
                if(doomed()){if(!doomAt) doomAt=ms;else if(ms-doomAt>=1500){st.outcome=Outcome::failed;decidedAt=ms;++fails;}}
                else if(wonAt || news.won()){if(!wonAt) wonAt=ms;else if(ms-wonAt>=finishAfter){st.outcome=Outcome::succeeded;decidedAt=ms;++tallied.forAll;}}
            }else if(decidedAt && ms-decidedAt>=4000){         // the result screen
                if(st.outcome==Outcome::failed && retry && tries<3){++tallied.retries;depart(st.mission,ms,3000);}else depart(kGarage,ms,3000);
            }
        }
        // flySquad's own count of the loads, and the mission it knows.
        const bool loading=in==In::Loading;
        if(loading && !wasLoading) ++flyLoad;
        wasLoading=loading;
        if(!loading) flyMission=st.mission;
        const bool out=flyMission>0 && flyMission!=kGarage,stands=loading || film;
        const bool playing=open() && !film;
        played=played || playing;
        if(loading) inPlay=0;else if(playing) inPlay+=std::min<uint64_t>(ms-stepped,100);   // ms with the controls since the load
        stepped=ms;
        if(loading || air.own().down) fights=false;
        if(playing && !air.own().down) fights=true;
        // shareMission.
        const auto facts=ac6::coopnews::Facts::of(st);
        news.step(facts,ms);
        const auto bytes=news.packet();
        news.keep(squad.others());
        if(bytes) send(*bytes);
        for(const auto& [id,past]:news.answers()) (void)squad.toss(id,past);
        enemies(facts,ms);                                     // shareScript, and a little of shareFoes
        if(squad.crew() && !flying){flying=true;led=squad.leader()==squad.self();ledBy=squad.leader();}
        if(!squad.crew()) flying=false;
        // followHost.
        const Id lead=squad.leader();
        const auto host=lead?news.of(lead):std::nullopt;
        const bool guest=squad.crew()>0 && !led;
        watch.step(st,guest,ac6::coophome::Host{lead!=0,squad.hostQuiet(),lead && squad.reaches(lead),host && squad.hostOut() && ac6::coophome::along(host->mission,facts.mission),news.ended()},ms);
        if(watch.due() && !stands){
            const bool can=in==In::Mission && st.loaded && st.outcome==Outcome::open;
            watch.went(can,ms);
            if(can){if(watch.parts()) squad.part();homeAt=ms;giveUp(ms);}
        }
        for(const auto& x:news.said()) words.push_back(x);
        // flySquad.
        flight.step(playing,flyLoad,flyMission);
        for(const Id id:squad.others()) acs.news(id,news.aloft(id),news.home(id));
        squad.radio(true,out?flyMission:0);
        auto company=out?acs.company():0u;
        auto friends=acs.friends();
        if(out && watch.holds()){company=std::max(company,1u);friends.up=std::max(friends.up,1u);}
        c=air.step(w,int64_t(ms)*1'000'000,flyLoad,company,friends,{});
        acs.waits(c.progress);
        // shareFighters.
        able.step({out?flyMission:0,flyLoad,playing && out,air.own().down,squad.leader()==squad.self()},squad.others(),ms);
        if(const auto b=able.packet()) send(*b);
        // The game's thread.
        acs.work();w.update();
        for(;known<w.count;++known){
            const auto made=Game::first+known*0x100000ull;
            w.ac(made,5,cp::rva::AiControllerVt);w.poke<int32_t>(made+0x20000+ac6::revive::off::Data_MaxHp,kFull);
        }
        if(in==In::Mission) (void)air.desk.update(w,World::me,body,double(ms)*.001);
        else if(in==In::Garage) air.desk.leave();
        // Every AC that stands is updated by the game, the ones that were let go of or left to their map, too.
        for(const auto& [chr,b]:w.bodies) if(chr!=World::me && onTheMap(chr)) w.think(chr);
        // Our table stays on those that were left to their map (Puppet::forget: their memory may go at any moment). While the
        // map is still there none of them does anything, however often the game updates it.
        if(loading) for(const auto& [chr,b]:w.bodies) if(chr!=World::me && onTheMap(chr)){
            const auto asks=cp::intent(w,chr);
            CHECK(asks && asks->request==cp::Intent{}.request && asks->move[0]==0 && asks->move[2]==0);
            ++leftLooks;
        }
    }
};

struct Trouble {
    enum Kind {Shoot,AllDown,Leave,HostGivesUp,Kill,Cut,Out,Back,Line,LineCut,Freeze,Film} kind;
    uint64_t at;int a,b;uint64_t length;bool done=false;
};
struct Campaign {
    using In=Cabin::In;
    uint64_t seed;unsigned n;
    Rng plan,wire;
    steamside::Table t;
    std::vector<std::unique_ptr<steamside::PC>> buried;        // programs that were killed: they do nothing any more, not even to leave
    std::vector<std::unique_ptr<Cabin>> pc;
    uint64_t now=0;
    // The line.
    unsigned loss,doubles;int delay,jitter;int posted=0;
    uint64_t lag=0;                                            // ms that the news take on a slow line; 0 on the others
    int together[4][4],ordered[4][4]{};
    uint64_t deadFrom[4][4]{},deadUntil[4][4]{},lastBad[4][4]{},lastDisturb=0;
    // The truth about the pilots.
    bool dead[4]{},loner[4]{},leaving[4]{};
    uint64_t filmUntil[4]{},filmAt=0;                          // filmAt: the last moment in which anybody saw one
    uint64_t frozenUntil[4]{},killedAt[4]{},readyAt[4]{},pressAfter[4]{},excuse[4]{},otherExcuse[4]{},noHelperAt[4]{},anyUpAt[4]{};
    struct Join {int step=0;uint64_t at=0;} join[4];
    int missionSet[4]{};
    uint64_t differs[4][4]{},wreckDiffers[4][4]{};
    unsigned wins[4][4]{},failsHeard[4][4]{},goneHeard[4][4]{};
    // The round.
    unsigned round=0;bool holdReady=true,wonRound=false,presses=true,retryAll=false;int slow=-1,winner=-1;
    bool sits[4]{},satLong[4]{};int sitter=-1;                 // never touches the starter in this sortie; sitter: the one who is picked for it
    uint64_t winAt=kNever,wonAt=0,lastPlanned=0,fightersAt=0;unsigned fighters=99,fightersWho=99;bool winChecked=false;
    uint64_t hostHomeAt[4]{};
    std::vector<Trouble> troubles;

    static Id id(int i){return steamside::kFirst+Id(i);}
    static int ix(Id who){return int(who-steamside::kFirst);}
    static std::wstring name(int i){return std::wstring(L"PILOT ")+wchar_t(L'A'+i);}
    bool live(int i) const {return !dead[i] && now>=frozenUntil[i];}
    bool lineDead(int a,int b) const {return now<deadUntil[a][b];}
    bool lineGood(int a,int b,uint64_t ms) const {return now-lastBad[a][b]>=ms;}
    bool calm(uint64_t ms) const {return now-lastDisturb>=ms;}
    bool sameRoom(int a,int b) const {return together[a][b]==t.world.frame;}
    int32_t missionOf(unsigned r) const {return r%2?7920:7970;}

    explicit Campaign(uint64_t s):seed(s),n(2+unsigned(s%3)),plan{s*0x2545F4914F6CDD1Dull+7},wire{s*0x9E3779B97F4A7C15ull+11},t(n){
        running=this;happened.clear();ticks=t.ms;
        for(auto& row:together) for(auto& x:row) x=-100000;
        for(unsigned i=0;i<n;++i) t[i].ac=ac6::steamsquad::gearOf(variant(int(i)).id);
        t.gather();
        for(unsigned i=0;i<n;++i) pc.push_back(std::make_unique<Cabin>(t[i],int(i)));
        delay=int(plan.in(1,8));jitter=int(plan.in(0,10));loss=unsigned(plan.in(0,20));t.world.nth=0;doubles=unsigned(plan.in(0,5));
        // A slow line now and then. Drawn apart, so that the other evenings stay as they are.
        if(Rng poor{s*0xD6E8FEB86659FD93ull+3};poor.chance(15)){delay=int(poor.in(20,60));jitter=int(poor.in(10,40));loss=unsigned(poor.in(10,30));}
        lag=uint64_t(delay+jitter>18?(delay+jitter)*12:0);
        posted=t.world.posted;now=t.ms;
        if(n>2 && plan.chance(25)) leaving[n-1]=true;          // one comes late: into the lobby, or to a lobby that is out
        say("seed %llu: %u PCs, line %d+%d frames, lost %u %%, twice %u %%",static_cast<unsigned long long>(seed),n,delay,jitter,loss,doubles);
    }
    ~Campaign(){running=nullptr;}

    // Everything that was posted in this frame goes over the bad line; a dead one carries nothing.
    void wireStep(){
        auto& sw=t.world;auto& q=sw.packets;
        for(auto& [room,l]:sw.lobbies) for(const Id a:l.members) for(const Id b:l.members) if(a!=b) together[ix(a)][ix(b)]=sw.frame;
        const size_t fresh=std::min(q.size(),size_t(std::max(0,sw.posted-posted)));posted=sw.posted;
        std::vector<steamside::Packet> again;
        for(size_t k=q.size()-fresh;k<q.size();){
            auto& p=q[k];const int a=ix(p.from),b=ix(p.to);
            const bool sure=p.bytes.size()>3 && p.bytes[3]==1;    // the greeting: Steam brings it, once and in order
            CHECK(p.bytes.size()<=1112);                          // 1100 and the head
            CHECK(sw.frame-together[a][b]<=140);                  // nothing for somebody who left the room 1.5 s ago or more
            if(!sure && wire.chance(loss)){q.erase(q.begin()+ptrdiff_t(k));continue;}
            int due=sw.frame+delay+int(wire.in(0,uint64_t(jitter)));
            if(sure){due=std::max(due,ordered[a][b]);ordered[a][b]=due;}
            p.due=due;
            if(!sure && wire.chance(doubles)){auto copy=p;copy.due+=int(wire.in(0,6));again.push_back(std::move(copy));}
            ++k;
        }
        for(auto& p:again) q.push_back(std::move(p));
        for(size_t k=0;k<q.size();){
            auto& p=q[k];const int a=ix(p.from),b=ix(p.to);
            bool drop=dead[a] || dead[b];
            if(!drop && lineDead(a,b)){
                const bool sure=p.bytes.size()>3 && p.bytes[3]==1;
                // A short break: Steam sends it again when the line is back. A long one: that connection is over.
                if(sure && deadUntil[a][b]-deadFrom[a][b]<10000) p.due=std::max(p.due,sw.frame+int((deadUntil[a][b]-now)/11)+1);
                else drop=true;
            }
            if(drop) q.erase(q.begin()+ptrdiff_t(k));else ++k;
        }
        for(unsigned a=0;a<n;++a) for(unsigned b=0;b<n;++b) if(a!=b && (!live(int(a)) || !live(int(b)) || lineDead(int(a),int(b)))){
            lastBad[a][b]=now;
            if(sameRoom(int(a),int(b))) lastDisturb=now;
        }
    }
    void add(Trouble::Kind k,uint64_t at,int a=0,int b=0,uint64_t length=0){troubles.push_back({k,at,a,b,length});lastPlanned=std::max(lastPlanned,at+(length==kNever?0:length));}
    void trouble(){
        for(size_t k=0;k<troubles.size();++k){
            auto e=troubles[k];
            if(e.done || now<e.at) continue;
            troubles[k].done=true;
            auto& sw=t.world;
            switch(e.kind){
            case Trouble::Shoot:case Trouble::AllDown:{
                // Only with friends: alone a hit is the game's own business. Everybody: when all who fly have their friends.
                const auto can=[&](unsigned i){return live(int(i)) && pc[i]->open() && !pc[i]->film && !pc[i]->air.own().down && pc[i]->acs.company()!=0;};
                bool ready=false;
                if(e.kind==Trouble::Shoot) ready=can(unsigned(e.a));
                else{
                    unsigned flies=0,able=0;
                    for(unsigned i=0;i<n;++i){flies+=!dead[i] && pc[i]->in!=In::Garage;able+=can(i);}
                    ready=able>1 && able==flies;
                }
                if(!ready){troubles[k].done=now>=e.at+10000;break;}   // a little later, then
                for(unsigned i=0;i<n;++i) if((e.kind==Trouble::AllDown || int(i)==e.a) && can(i)){
                    pc[i]->air.desk.shoot();++tallied.shots;say("%c is shot down%s",'A'+i,e.kind==Trouble::AllDown?" (everybody)":"");
                }
                break;
            }
            case Trouble::Leave:
                if(live(e.a) && pc[e.a]->open()){pc[e.a]->giveUp(now);leaving[e.a]=true;++tallied.leaves;say("%c gives up and will leave the lobby",'A'+e.a);}
                break;
            case Trouble::HostGivesUp:
                if(live(e.a) && pc[e.a]->open()){pc[e.a]->giveUp(now);say("%c (host) gives up",'A'+e.a);}
                break;
            case Trouble::Kill:
                if(dead[e.a]) break;
                dead[e.a]=true;t[size_t(e.a)].steps=false;killedAt[e.a]=now;++tallied.kills;say("the program of %c is killed",'A'+e.a);
                add(Trouble::Cut,now+plan.in(3000,9000),e.a);add(Trouble::Out,now+plan.in(10000,14000),e.a);
                if(plan.chance(60) || endless) add(Trouble::Back,now+plan.in(16000,60000),e.a);
                break;
            case Trouble::Back:{
                // The same player with a new program. What was on its way to the old one is gone with it.
                const auto i=size_t(e.a);const Id me=id(e.a);
                pc[i].reset();buried.push_back(std::move(t.pcs[i]));
                std::erase_if(sw.packets,[&](const steamside::Packet& p){return p.from==me || p.to==me;});
                std::erase_if(sw.calls,[&](const auto& c){return c.second.pc==me;});std::erase_if(sw.mail,[&](const auto& m){return m.to==me;});
                std::erase_if(sw.open,[&](const auto& o){return o.first.first==me;});std::erase_if(sw.broken,[&](const auto& o){return o.first.first==me;});
                t.pcs[i]=std::make_unique<steamside::PC>(sw,me,std::string("PILOT ")+char('A'+e.a));
                t[i].ac=ac6::steamsquad::gearOf(variant(e.a).id);
                pc[i]=std::make_unique<Cabin>(t[i],e.a);pc[i]->retry=retryAll;pc[i]->finishAfter=5000;
                dead[i]=loner[i]=leaving[i]=false;
                for(unsigned k=0;k<i;++k) loner[i]=loner[i] || (lineDead(int(k),int(i)) && deadUntil[k][i]==kNever);   // that line is dead for the new program as well
                lonerLeaves[i]=now+25000;frozenUntil[i]=0;missionSet[i]=0;join[i]={0,now+plan.in(1000,8000)};readyAt[i]=now+3000;pressAfter[i]=1000;
                for(unsigned k=0;k<n;++k){wins[i][k]=wins[k][i]=failsHeard[i][k]=failsHeard[k][i]=goneHeard[i][k]=goneHeard[k][i]=0;}
                ++tallied.backs;say("%c has started the game again",'A'+e.a);
                break;
            }
            case Trouble::Cut:
                for(unsigned b=0;b<n;++b) if(int(b)!=e.a) sw.cut(id(e.a),id(int(b)),5);
                break;
            case Trouble::Out:
                for(auto& [room,l]:sw.lobbies) if(std::find(l.members.begin(),l.members.end(),id(e.a))!=l.members.end()) sw.out(room,id(e.a));
                say("Steam takes %c out of its room",'A'+e.a);
                break;
            case Trouble::Line:
                if(dead[e.a] || dead[e.b] || lineDead(e.a,e.b)) break;
                deadFrom[e.a][e.b]=deadFrom[e.b][e.a]=now;
                deadUntil[e.a][e.b]=deadUntil[e.b][e.a]=e.length==kNever?kNever:now+e.length;
                if(e.length==kNever){loner[std::max(e.a,e.b)]=true;lonerLeaves[std::max(e.a,e.b)]=now+25000;++tallied.loners;}
                if(e.length>=10000) add(Trouble::LineCut,now+10000,e.a,e.b);
                ++tallied.lines;say("the line %c-%c is dead for %lld ms",'A'+e.a,'A'+e.b,e.length==kNever?-1ll:static_cast<long long>(e.length));
                break;
            case Trouble::LineCut:sw.cut(id(e.a),id(e.b),5);break;
            case Trouble::Film:
                for(unsigned i=0;i<n;++i) if((e.a<0 || int(i)==e.a) && live(int(i)) && pc[i]->open()){filmUntil[i]=now+e.length;pc[i]->film=true;++tallied.films;say("%c sees a film for %llu ms",'A'+i,static_cast<unsigned long long>(e.length));}
                break;
            case Trouble::Freeze:
                if(!live(e.a)) break;
                frozenUntil[e.a]=now+e.length;t[size_t(e.a)].steps=false;++tallied.frozen;say("%c stands still for %llu ms",'A'+e.a,static_cast<unsigned long long>(e.length));
                break;
            }
        }
        for(unsigned i=0;i<n;++i) if(pc[i]->film && (now>=filmUntil[i] || !pc[i]->open())){pc[i]->film=false;filmUntil[i]=std::min(filmUntil[i],now);}
        for(unsigned i=0;i<n;++i) if(!dead[i] && !t[i].steps && now>=frozenUntil[i]){t[i].steps=true;say("%c runs again",'A'+i);}
    }
    // The pilot at the lobby's rows.
    void lobbyBrain(int i){
        using namespace ac6::coopnative;
        auto& s=t[size_t(i)];const auto& v=s.now();
        if(leaving[i]){
            if(v.in()){(void)s.press(Row::Leave);say("%c leaves the lobby",'A'+i);}
            leaving[i]=false;join[i]={0,now+plan.in(3000,30000)};return;   // and asks to come back, perhaps while the others fly
        }
        if(loner[i]){                                          // cannot hear the host any more: out of that lobby after a while, and alone
            if(v.in() && now>=lonerLeaves[i]){(void)s.press(Row::Leave);say("%c leaves the lobby it cannot hear",'A'+i);}
            return;
        }
        // The lobby to go to: the fullest one there is, else the one of the first pilot who is there.
        int h=-1;size_t most=0;
        for(unsigned k=0;k<n;++k) if(int(k)!=i && !dead[k] && !loner[k] && t[k].in() && t[k].room().is()==ac6::lobby::Role::Host && t[k].seen()>most){h=int(k);most=t[k].seen();}
        if(v.in()){
            join[i]={};
            if(h>=0 && s.room().is()==ac6::lobby::Role::Host && s.seen()==1 && (most>1 || h<i)){(void)s.press(Row::Leave);join[i]={0,now+1000};say("%c gives up a lobby with nobody in it",'A'+i);return;}
            if(s.room().is()==ac6::lobby::Role::Host && missionSet[i]!=int(round)+1){if(s.mission(missionOf(round))) missionSet[i]=int(round)+1;return;}
            bool home=v.lines.size()>1;
            for(const auto& l:v.lines) home=home && (l.silent || (l.place!=ac6::lobby::Place::Mission && l.place!=ac6::lobby::Place::Test));   // the host does not wait for a silent seat either
            if(home && !holdReady && v.canReady && !v.ready && !v.mission.empty() && now>=readyAt[i]){(void)s.press(Row::Ready);readyAt[i]=now+plan.in(500,2000);}
            return;
        }
        if(v.busy()) return;
        for(unsigned k=0;k<n && h<0;++k) if(!dead[k] && !loner[k]) h=int(k);
        auto& j=join[i];
        if(h<0 || now<j.at) return;
        if(h==i){                                              // the lowest one that is left opens a lobby
            if(v.page==Page::Main){(void)s.press(Row::First);say("%c opens a lobby",'A'+i);}else (void)s.press(Row::Leave);
            j.at=now+25000;return;
        }
        if(!t[size_t(h)].in() || t[size_t(h)].room().is()!=ac6::lobby::Role::Host){j.at=now+500;return;}
        if(j.step==0){
            if(v.page!=Page::Join) (void)s.press(Row::Second);
            j={1,now+1500};return;
        }
        if(v.page!=Page::Join){j={0,now+2000};return;}
        size_t k=0;
        while(k<v.choices.size() && v.choices[k].name!=name(h)) ++k;
        if(k==v.choices.size()){(void)s.press(Row::Leave);j={0,now+4000};return;}
        if(v.sheet!=k/kChoices){(void)s.press(Row::Ready);j.at=now+100;return;}
        (void)s.press(kRows[1+k%kChoices]);++tallied.joins;say("%c asks for the lobby of %c",'A'+i,'A'+h);
        j={0,now+8000};
    }
    void brains(){
        for(unsigned i=0;i<n;++i) if(live(int(i))){
            auto& p=*pc[i];auto& s=t[i];
            if(p.in==In::Garage && s.at==Where::Away && !s.went.empty()){
                const bool slowly=slow==int(i);
                if(slowly) ++tallied.slow;
                p.depart(s.went.back(),now,slowly?plan.in(25000,40000):plan.in(2000,6000));
                say("%c goes out to %d%s",'A'+i,s.went.back(),slowly?", loading slowly":"");
            }
            if(p.in==In::Garage && s.at==Where::Garage) lobbyBrain(int(i));
            if(!p.open()) continue;
            if(p.air.own().down){
                if(!sits[i] && p.c.ready && !p.c.queued && p.readySince && now>=p.readySince+pressAfter[i]){p.air.press();p.pressedAt=now;}
                continue;
            }
            if(plan.chance(1)){p.left-=int32_t(plan.in(50,400));p.mine={100,40};}   // a hit on the enemy now and then
            // Beside the first friend who lies there: round it, 10 m from each other. Two ACs are never in one place, their bodies push each other away.
            float x=p.spot(),z=50;
            for(unsigned k=0;k<n;++k) if(k!=i && live(int(k)) && pc[k]->open() && pc[k]->air.own().down && pc[k]->st.mission==p.st.mission){
                const float round=2.0943951f*float(i<k?i:i-1);x=pc[k]->x+6*std::cos(round);z=pc[k]->z+6*std::sin(round);break;
            }
            p.stand(x,z);
        }
    }
    // Somebody who is up, in this mission, and can be heard by `i`.
    bool helper(int i) const {
        for(unsigned k=0;k<n;++k) if(int(k)!=i && live(int(k)) && sameRoom(i,int(k)) && lineGood(i,int(k),3000) && pc[k]->open() && pc[k]->st.mission==pc[size_t(i)]->st.mission &&
            !pc[k]->air.own().down && !pc[k]->doomed() && now-pc[k]->runningSince>=3000) return true;
        return false;
    }
    bool anyUp(int i) const {
        for(unsigned k=0;k<n;++k) if(int(k)!=i && !dead[k] && pc[k]->in!=In::Garage && !pc[k]->air.own().down) return true;
        return false;
    }
    void verify(){
        using What=ac6::coopnews::Word::What;
        // How many can fight, by the truth of every game.
        unsigned able=0,who=0;
        for(unsigned i=0;i<n;++i) if(!dead[i] && pc[i]->film) filmAt=now;
        for(unsigned i=0;i<n;++i) if(live(int(i)) && pc[i]->in==In::Mission && pc[i]->fights && pc[i]->flying){++able;who|=1u<<i;}
        if(who!=fightersWho){fightersWho=who;fighters=able;fightersAt=now;}
        for(unsigned i=0;i<n;++i){
            auto& p=*pc[i];
            if(!live(int(i))){p.aloneAt=p.endedAt=0;continue;}
            CHECK(!p.twice);
            CHECK(!p.tooBig);
            const bool down=p.air.own().down,doom=p.doomed(),sameLoad=p.wasLoad==p.flyLoad && p.in==In::Mission;
            if(!helper(int(i))) noHelperAt[i]=now;
            if(anyUp(int(i))) anyUpAt[i]=now;
            // The host of this pilot, and what is wrong with it.
            excuse[i]=otherExcuse[i]=0;
            const bool hostHome=p.flying && !p.led && p.ledBy && ix(p.ledBy)>=0 && ix(p.ledBy)<int(n) && pc[size_t(ix(p.ledBy))]->in==In::Garage;
            if(!hostHome) hostHomeAt[i]=0;else if(!hostHomeAt[i]) hostHomeAt[i]=now;
            int lead=p.flying && !p.led && p.ledBy?ix(p.ledBy):-1;
            if(lead>=int(n)) lead=-1;
            if(lead>=0){
                const auto& h=*pc[size_t(lead)];
                if(p.target!=kGarage){                         // on the way out or out; not on the way home
                    const bool there=h.in==In::Mission?h.st.mission==p.st.mission:h.in==In::Loading && h.target!=kGarage;
                    const bool other=(!sameRoom(int(i),lead) && !dead[lead]) || !there || (lineDead(int(i),lead) && deadUntil[i][lead]-deadFrom[i][lead]>=10000);   // 12 s: Steam has cut it at 10, and the new greeting may or may not be there by 15
                    if(other) otherAt[i]=now;
                    if(other || dead[lead]) troubleAt[i]=now;
                    if((!sameRoom(int(i),lead) && !dead[lead]) || !there || (lineDead(int(i),lead) && deadUntil[i][lead]-deadFrom[i][lead]>12500) || dead[lead]) strictAt[i]=now;
                }
                excuse[i]=troubleAt[i];otherExcuse[i]=otherAt[i];
                if(live(lead) && lineGood(int(i),lead,1500+lag)) hostOkAt[i]=now;   // so long until a word has come over a line that is back
            }
            // Shot down: AP 1 and not destroyed as long as it lies there.
            if(down && p.wasDown && sameLoad) CHECK(p.ap()==1 && !doom);
            if(down && !p.wasDown){p.downAt=now;p.pressedAt=0;say("%c is down",'A'+i);}
            if(p.c.ready && !p.wasReady) p.readySince=now;
            // Who never touches the starter: how long he lay there, and what took him out of it.
            if(sits[i] && p.c.ready && p.readySince){
                tallied.satLongest=std::max(tallied.satLongest,now-p.readySince);
                if(now-p.readySince>=60000 && !satLong[i]){satLong[i]=true;++tallied.sat;}
            }
            if(satLong[i] && !p.c.ready){
                satLong[i]=false;
                if(p.st.outcome==Outcome::succeeded) ++tallied.satWon;else if(p.st.outcome==Outcome::abandoned) ++tallied.satHome;
            }
            if(!p.c.active) p.readySince=0;
            if(p.wasDown && !down && sameLoad && !doom && p.st.outcome==Outcome::open){
                // Up again: only from 100 %, only by the starter, and with half the AP.
                say("%c starts again",'A'+i);++tallied.restarts;
                CHECK(p.wasReady || p.c.ready);
                CHECK(p.pressedAt && now-p.pressedAt<3000);
                p.restartedAt=now;
            }
            if(p.restartedAt && now-p.restartedAt>=700){
                if(sameLoad && !down && now-p.restartedAt<720) CHECK(p.ap()==kFull/2);
                p.restartedAt=0;
            }
            if(doom && !p.wasDoomed && sameLoad){
                say("%c is destroyed",'A'+i);++tallied.lost;
                CHECK(now-noHelperAt[i]<2500+lag);                 // not while a friend who is up has been heard all the time
                CHECK(!(p.endedAt && now-p.endedAt>100));      // nor when a friend has won, and it is about to end as won here
                CHECK(p.st.outcome!=Outcome::succeeded);       // nor when it has
                // A guest whose host has just gone does not fail while it waits for it.
                if(lead>=0 && dead[lead] && !p.homeAt) CHECK(!(now-killedAt[lead]>2000 && now-hostOkAt[i]<13000 && now-otherExcuse[i]>70000));
            }
            // Nobody up anywhere for 13 s: the mission is over here, too.
            if(down && p.open() && !p.news.ended() && !p.c.ready && now-p.downAt>=13000 && now-anyUpAt[i]>=13000 && now-filmAt>=13000 && calm(13000) && now-excuse[i]>=60000) CHECK(!down);
            // A wreck on the friends' PCs exactly while its owner is down.
            for(unsigned k=0;k<n;++k) if(k!=i && live(int(k)) && p.open() && pc[k]->open() && p.st.mission==pc[k]->st.mission){
                bool other=false;
                for(const auto& sign:pc[k]->acs.signs()) if(sign.id==id(int(i)) && sign.chr && sign.down!=down) other=true;
                if(!other || p.film) wreckDiffers[k][i]=0;
                else if(!wreckDiffers[k][i]) wreckDiffers[k][i]=now;
                else CHECK(!(now-wreckDiffers[k][i]>2500+lag && lineGood(int(i),int(k),4000)));
            }else wreckDiffers[k][i]=0;
            // Nobody wins what nobody has won; and what is decided ends here as soon as the script is through with it (5 s for
            // the own one first, and 5 s more at most), whatever happens to the others.
            if(p.in==In::Mission && p.st.running && p.st.outcome==Outcome::open){
                if(p.news.won() || p.news.ended()) CHECK(wonRound);
                if(p.news.ended()){if(!p.endedAt) p.endedAt=now;CHECK(now-p.endedAt<10000+p.finishAfter);}else p.endedAt=0;
            }else p.endedAt=0;
            // An outcome is told once.
            for(;p.wordsRead<p.words.size();++p.wordsRead){
                const auto& x=p.words[p.wordsRead];const int who=ix(x.pilot);
                CHECK(who>=0 && who<int(n) && who!=int(i));
                if(x.what==What::succeeded){CHECK(wonRound);CHECK(++wins[i][who]<=1);}
                if(x.what==What::failed) CHECK(++failsHeard[i][who]<=pc[size_t(who)]->fails);
                if(x.what==What::abandoned) CHECK(++goneHeard[i][who]<=pc[size_t(who)]->abandons);
            }
            // The way home without the host: not without a reason, not before 13 s after its program died, and not later than 35 s.
            if(p.homeAt==now && now){
                ++tallied.homes;say("%c goes home without its host",'A'+i);
                CHECK(lead>=0);
                CHECK(now-excuse[i]<70000);
                ++tallied.homeAsked;
                if(now-strictAt[i]>=70000) ++tallied.homeShortLine;   // the only reason: a line that was dead for 10 to 12.5 s
                if(dead[lead] && now-otherExcuse[i]>70000 && now-killedAt[lead]<13000) ++tallied.homeEarly;   // counted from the kill, not from the last word
                if(dead[lead] && now-otherExcuse[i]>70000) CHECK(now-hostOkAt[i]>=13000);
            }
            if(lead>=0 && dead[lead] && p.open() && p.runningSince<killedAt[lead] && now-frozenUntil[i]>20000 && !p.film && now-filmUntil[i]>20000) CHECK(now-killedAt[lead]<35000);
            // The friends' ACs are there when both have flown for half a minute.
            for(unsigned k=0;k<n;++k) if(k!=i && live(int(k)) && p.open() && pc[k]->open() && p.st.mission==pc[k]->st.mission && sameRoom(int(i),int(k)) && p.flying && pc[k]->flying &&
                p.inPlay>=30000 && pc[k]->inPlay>=30000 && calm(25000)) CHECK(p.acs.character(id(int(k)))!=0);
            // The number who can fight, and for how many the enemies are made.
            if(p.in==In::Mission && p.flying && calm(8000+lag) && now-fightersAt>=4000+lag && p.squad.room() && !(hostHomeAt[i] && now-hostHomeAt[i]<6000) && p.able.total()!=fighters){
                if(!miscounts[i]) miscounts[i]=now;
                CHECK(lag && now-miscounts[i]<1500+lag);
            }else miscounts[i]=0;
            for(unsigned k=0;k<i;++k) if(live(int(k)) && p.flying && pc[k]->flying && p.squad.room() && p.squad.room()==pc[k]->squad.room() && calm(8000))
                CHECK(p.squad.difficulty()==pc[k]->squad.difficulty());
            // Alone: not one write into the game.
            const bool alone=(!p.squad.room() && !p.squad.crew()) || (p.in==In::Garage && p.squad.members().empty());
            if(!alone) p.aloneAt=0;
            else if(!p.aloneAt){p.aloneAt=now;p.aloneWrites=p.aloneEarly=0;}
            else if(now-p.aloneAt>=4000 && !p.aloneEarly){p.aloneEarly=p.w.writes+1;++tallied.aloneAsked;}
            else if(now-p.aloneAt>=8000){if(!p.aloneWrites){p.aloneWrites=p.w.writes+1;tallied.aloneLate+=p.aloneWrites!=p.aloneEarly;}CHECK(p.w.writes+1==p.aloneWrites);}
            // The lobby is the same on every PC of it.
            for(unsigned k=0;k<i;++k){
                bool other=false;
                if(live(int(k)) && t[i].in() && t[k].in() && t[i].room().roomId()==t[k].room().roomId()){
                    const auto& a=t[i].now();const auto& b=t[k].now();
                    other=a.lines.size()!=b.lines.size() || a.mission!=b.mission;
                    for(size_t l=0;!other && l<a.lines.size();++l) other=a.lines[l].name!=b.lines[l].name || a.lines[l].ready!=b.lines[l].ready;
                }
                if(!other) this->differs[i][k]=0;
                else if(!this->differs[i][k]) this->differs[i][k]=now;
                else CHECK(!(now-this->differs[i][k]>10000 && calm(10000)));
            }
            p.wasDown=down;p.wasReady=p.c.ready;p.wasDoomed=doom;p.wasLoad=p.flyLoad;
        }
        // Won by one is won by all who could hear it, six seconds later at the latest. (News twice a second, up to a fifth
        // of them lost on this line: within three seconds all of them are lost once in some ten thousand wins.)
        if(wonRound && !winCounted && now-wonAt>=3000){
            winCounted=true;
            if(live(winner)) for(unsigned i=0;i<n;++i) if(int(i)!=winner && live(int(i)) && lineGood(int(i),winner,6000) && sameRoom(int(i),winner) && pc[i]->in==In::Mission &&
                pc[i]->st.running && pc[i]->runningSince+3000<wonAt && pc[i]->st.mission==missionOf(round) && pc[i]->flying){
                ++tallied.win3Asked;tallied.win3Missed+=!(pc[i]->st.outcome==Outcome::succeeded || pc[i]->news.ended());
            }
        }
        if(wonRound && !winChecked && now-wonAt>=6000+lag){
            winChecked=true;
            if(live(winner)) for(unsigned i=0;i<n;++i) if(int(i)!=winner && live(int(i)) && lineGood(int(i),winner,9000+lag) && sameRoom(int(i),winner) && pc[i]->in==In::Mission &&
                pc[i]->st.running && pc[i]->runningSince+3000<wonAt && pc[i]->st.mission==missionOf(round) && pc[i]->flying)
                CHECK(pc[i]->st.outcome==Outcome::succeeded || pc[i]->news.ended());
        }
    }
    uint64_t miscounts[4]{},troubleAt[4]{},otherAt[4]{},hostOkAt[4]{},lonerLeaves[4]{},strictAt[4]{};bool winCounted=false;
    void frame(){
        t.frame();now=ticks=t.ms;
        for(unsigned i=0;i<n;++i) if(live(int(i))) pc[i]->step(now);
        wireStep();trouble();brains();verify();
    }
    void run(uint64_t ms){for(const auto end=now+ms;now<end;) frame();}

    // Everybody is in the garage: the next sortie begins within kLobby. False: fewer than two pilots are left.
    bool lobbyStage(){
        const auto begin=now;
        wonRound=winChecked=winCounted=false;winner=-1;winAt=kNever;holdReady=false;
        for(auto& row:wins) for(auto& x:row) x=0;
        slow=plan.chance(20)?int(plan.in(0,n-1)):-1;
        presses=!plan.chance(5);retryAll=plan.chance(60);
        for(unsigned i=0;i<n;++i){pc[i]->retry=retryAll;pc[i]->finishAfter=plan.in(2000,14000);pc[i]->tries=0;pressAfter[i]=plan.in(300,2500);readyAt[i]=now+plan.in(200,3000);}
        // One of them, or nobody at all. Drawn apart, so that the other evenings stay as they are.
        Rng idle{seed*0xA24BAED4963EE407ull+round};
        sitter=idle.chance(30)?int(idle.in(0,n-1)):-1;
        for(unsigned i=0;i<n;++i){sits[i]=!presses || int(i)==sitter;satLong[i]=false;}
        if(plan.chance(20) && n>1){
            const int a=int(plan.in(0,n-1)),b=int((unsigned(a)+plan.in(1,n-1))%n);
            add(Trouble::Line,now+plan.in(1000,8000),a,b,plan.chance(60)?3000:12000);
        }
        say("round %u: the lobby",round+1);
        for(;;){
            frame();
            unsigned want=0;bool gone=false;
            for(unsigned i=0;i<n;++i){want+=!dead[i] && !loner[i];gone=gone || (!dead[i] && pc[i]->in!=In::Garage);}
            if(gone) return true;
            if(want<2) return false;
            CHECK(now-begin<kLobby);                           // stuck in the lobby
        }
    }
    void missionStage(){
        const auto begin=now;
        ++tallied.sorties;holdReady=true;lastPlanned=now;
        const auto when=[&](uint64_t a,uint64_t b){return begin+plan.in(a,b);};
        const int host=[&]{for(unsigned i=0;i<n;++i) if(!dead[i] && !loner[i]) return int(i);return 0;}();
        const auto guest=[&]{int g=int(plan.in(0,n-1));if(g==host) g=int((unsigned(g)+1)%n);return g;};
        for(uint64_t k=plan.in(0,3);k--;) add(Trouble::Shoot,when(8000,40000),int(plan.in(0,n-1)));
        if(plan.chance(15)) add(Trouble::AllDown,when(10000,35000));
        if(plan.chance(15)) add(Trouble::Leave,when(8000,35000),guest());
        if(plan.chance(7)) add(Trouble::HostGivesUp,when(10000,35000),host);
        // A PC that stands still with its line up (a load, a hang): up to 45 s of that send nobody home (coop_home.hpp, kBusy).
        if(plan.chance(10)) add(Trouble::Freeze,when(3000,35000),int(plan.in(0,n-1)),plan.chance(30)?plan.in(20000,40000):plan.in(2000,12000));
        if(plan.chance(12)){
            const bool theHost=plan.chance(50);const auto at=when(6000,35000);
            add(Trouble::Kill,at,theHost?host:guest());
            if(theHost && plan.chance(50)) add(Trouble::Shoot,at+4000,guest());
        }
        if(plan.chance(30)){
            const int a=int(plan.in(0,n-1)),b=int((unsigned(a)+plan.in(1,n-1))%n);
            const auto which=plan.in(0,99);
            if(which<50) add(Trouble::Line,when(3000,35000),a,b,3000);
            else if(which<85 || endless) add(Trouble::Line,when(3000,35000),a,b,12000);
            else add(Trouble::Line,when(3000,35000),host,guest(),kNever);
        }
        if(Rng reel{seed*0x9FB21C651E98DF25ull+round};reel.chance(35)) for(uint64_t k=reel.in(1,2);k--;)
            add(Trouble::Film,begin+reel.in(3000,40000),reel.chance(50)?-1:int(reel.in(0,n-1)),0,reel.in(4000,25000));
        winAt=presses?when(25000,60000):when(85000,95000);
        // The one who never starts is shot down early, and helped. Then perhaps all the others are, and the win may come long after.
        if(Rng idle{seed*0xA24BAED4963EE407ull+round+500};sitter>=0){
            add(Trouble::Shoot,begin+idle.in(8000,15000),sitter);
            if(idle.chance(40)) for(unsigned i=0;i<n;++i) if(int(i)!=sitter) add(Trouble::Shoot,begin+idle.in(38000,40000),int(i));
            if(idle.chance(50)) winAt+=idle.in(60000,120000);
        }
        auto bound=std::max(winAt,lastPlanned)+kHome;uint64_t left=0;
        say("round %u: the sortie, to be won at %.1f s",round+1,double(winAt)/1000);
        for(;;){
            frame();
            if(!wonRound && now>=winAt){
                std::vector<int> can;
                for(unsigned i=0;i<n;++i) if(live(int(i)) && pc[i]->open() && !pc[i]->air.own().down && !pc[i]->doomed() && pc[i]->st.mission==missionOf(round)) can.push_back(int(i));
                if(can.empty()) winAt=now+1000;
                else{
                    winner=can[size_t(plan.in(0,can.size()-1))];wonRound=true;wonAt=now;++tallied.wins;
                    pc[size_t(winner)]->win(now);say("%c wins the mission",'A'+winner);
                }
            }
            // The one who was cut off from the winner, or has nobody left: he plays on alone, and finishes the mission himself.
            if(wonRound && now-wonAt>=20000) for(unsigned i=0;i<n;++i) if(live(int(i)) && pc[i]->open() && !pc[i]->air.own().down && !pc[i]->doomed()){
                bool hears=false;
                for(unsigned k=0;k<n;++k) hears=hears || (k!=i && live(int(k)) && !loner[k] && !loner[i] && pc[k]->squad.room() && pc[k]->squad.room()==pc[i]->squad.room());
                if(!hears){pc[i]->win(now);say("%c finishes the mission alone",'A'+i);}
            }
            bool home=true;
            for(unsigned i=0;i<n;++i) if(!dead[i]) home=home && pc[i]->in==In::Garage && t[i].at==Where::Garage;
            if(home && now-begin>3000) break;
            // Everybody who is not at home lies there at 100 % and does not start: that is his own doing, and nobody else is held up by it.
            // Two minutes more he stays as he is (verify), and then he takes the starter and ends the mission himself.
            unsigned lie=0;bool others=false;
            for(unsigned i=0;i<n;++i) if(!dead[i]){
                const bool lies=sits[i] && pc[i]->open() && pc[i]->c.ready;
                lie+=lies;others=others || (!lies && pc[i]->in!=In::Garage);
            }
            if(!lie || others) left=0;
            else if(!left) left=now;
            else if(now-left>=120000){
                say("the last ones out there take the starter");tallied.satLast+=lie;
                for(auto& x:sits) x=false;
                left=0;bound=std::max(bound,now+kHome);
                if(!wonRound) winAt=now+5000;
            }
            CHECK(left || now<bound);                          // stuck: not everybody is home
        }
    }
    // Home, and the line had a while: nothing of the sortie is left on any PC.
    void settle(){
        auto until=now+8000;
        for(unsigned a=0;a<n;++a) for(unsigned b=0;b<n;++b) if(deadUntil[a][b]!=kNever && deadUntil[a][b]>now) until=std::max(until,deadUntil[a][b]+8000);
        for(unsigned a=0;a<n;++a) if(!dead[a]) until=std::max(until,frozenUntil[a]+8000);
        while(now<until) frame();
        for(unsigned i=0;i<n;++i) if(!dead[i]){
            auto& p=*pc[i];
            CHECK(p.in==In::Garage);
            CHECK(p.flight.flyingWith().empty() && !p.acs.company());
            CHECK(!p.c.active && !p.air.own().down);
            CHECK(!p.able.total());
            CHECK(!p.squad.crew() && p.squad.others().empty() && !p.squad.difficulty());
            // Squadron::end() leaves the ACs that still stand to their map, which the real game unloads; the fake keeps them.
            // Those are gone with their map (newWorld); what they do until then is looked at in Cabin::step.
            for(const auto& [chr,b]:p.w.bodies) CHECK(chr==World::me || !p.onTheMap(chr));
            for(unsigned k=0;k<n;++k) CHECK(!p.acs.character(id(int(k))));
        }
    }
    void play(){
        for(round=0;round<kRounds;++round){
            if(!lobbyStage()) break;
            missionStage();
            settle();
        }
        CHECK(!endless || round==kRounds);
        holdReady=true;run(12000);
    }
};
void tell(const char* what,int line){
    std::fprintf(stderr,"\ncoop campaign line %d: %s\n",line,what);
    if(!running){std::fflush(stderr);return;}
    auto& c=*running;
    std::fprintf(stderr,"seed %llu, %u PCs, at %.2f s (run it alone: coop_campaign_test.exe %llu %llu)\n",static_cast<unsigned long long>(c.seed),c.n,double(c.now)/1000,
                 static_cast<unsigned long long>(c.seed),static_cast<unsigned long long>(c.seed));
    for(unsigned i=0;i<c.n && i<c.pc.size();++i){
        auto& p=*c.pc[i];
        std::fprintf(stderr,"  %c%s%s: %s mission=%d load=%u running=%d outcome=%d | lobby in=%d role=%d crew=%u others=%zu | down=%d ready=%d ap=%d doomed=%d company=%u fighters=%u holds=%d\n",
                     'A'+i,c.dead[i]?" (killed)":"",c.loner[i]?" (line dead)":"",p.in==Cabin::In::Garage?"garage":p.in==Cabin::In::Loading?"loading":"mission",p.st.mission,p.st.load,
                     p.st.running,int(p.st.outcome),c.t[i].in(),int(c.t[i].room().is()),p.squad.crew(),p.squad.others().size(),p.air.own().down,p.c.ready,p.ap(),p.doomed(),
                     p.acs.company(),p.able.total(),p.watch.holds());
        std::fprintf(stderr,"     at %.1f %.1f",double(p.x),double(p.z));
        for(unsigned k=0;k<c.n;++k) if(k!=i) if(const auto r=p.acs.report(c.id(int(k)))) std::fprintf(stderr,", %c %s",int('A'+k),cp::Squadron::name(r->stage));
        std::fputc('\n',stderr);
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
    const char* const brief=std::getenv("COOP_CAMPAIGN_SECONDS");   // a shorter default run, for a busy PC
    const double usual=brief && std::atof(brief)>0?std::atof(brief):75;
    const auto begin=std::chrono::steady_clock::now();
    const auto spent=[&]{return std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count();};
    unsigned played=0,failed=0;double hours=0;
    std::map<int,std::pair<unsigned,uint64_t>> by;             // check -> how often, the first seed
    for(uint64_t seed=from;to?seed<=to && spent()<budget:spent()<usual;++seed){
        try{
            Campaign c(seed);
            try{c.play();}catch(const Failed& f){++failed;auto& x=by[f.line];if(!x.first++) x.second=seed;}
            hours+=double(c.now)/3.6e6;
        }catch(const Failed& f){++failed;auto& x=by[f.line];if(!x.first++) x.second=seed;}
        ++played;
    }
    std::printf("coop campaign: seeds %llu to %llu, %u played, %u failed, %.1f h of play in %.0f s\n",static_cast<unsigned long long>(from),static_cast<unsigned long long>(from+played-1),
                played,failed,hours,spent());
    std::printf("  started again after a crash %u, films %u\n",tallied.backs,tallied.films);
    std::printf("  sorties %u, shot down %u, restarts %u, destroyed %u, wins %u and for all %u, home without the host %u, killed %u, dead lines %u (for ever %u), left %u, retries %u, stood still %u, slow loads %u, joins asked %u\n",
                tallied.sorties,tallied.shots,tallied.restarts,tallied.lost,tallied.wins,tallied.forAll,tallied.homes,tallied.kills,tallied.lines,tallied.loners,tallied.leaves,tallied.retries,tallied.frozen,tallied.slow,tallied.joins);
    std::printf("  never touched the starter: %u lay at 100 %% for a minute or more, at most %.0f s; %u of them ended as won, %u went home without the host; %u were the last ones out there, and started after two minutes more\n",
                tallied.sat,double(tallied.satLongest)/1000,tallied.satWon,tallied.satHome,tallied.satLast);
    std::printf("  tighter bounds, counted only: won by all after 3 s missed %u of %u; home without the host %u, of these before 13 s after the kill %u, for a line dead 10 to 12.5 s only %u; a write 4 to 8 s after being alone %u of %u\n",
                tallied.win3Missed,tallied.win3Asked,tallied.homeAsked,tallied.homeEarly,tallied.homeShortLine,tallied.aloneLate,tallied.aloneAsked);
    for(const auto& [line,x]:by) std::printf("  check at line %d failed %u times, first with seed %llu\n",line,x.first,static_cast<unsigned long long>(x.second));
    std::fflush(stdout);
    if(!to && played>=100 && !tallied.sat){std::puts("nobody lay there: nothing was seen of BACKLOG 161");return 1;}
    return failed?1:0;
}
