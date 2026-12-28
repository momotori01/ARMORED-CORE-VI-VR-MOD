// src/mission_progress.hpp against a stand-in for the game's memory: the flag tree, a whole mission, a retry, a checkpoint,
// a failure, and memory that cannot be read. Argument: a recording made by build/tmp/ws-markers/mission-progress/replay.py
// (one change per line); it is played through the same reader and the events are printed with their times.
#include "mission_progress.hpp"
#include <cstdio>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
using namespace ac6;
using namespace ac6::progress;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}

struct Fake final:mem::Memory{
    static constexpr uintptr_t image=0x140000000ull;
    std::map<uintptr_t,std::vector<uint8_t>> parts;
    uintptr_t next=0x20000000;
    mutable int writes{},reads{};
    uintptr_t broken{};                 // a read that touches this address fails
    uintptr_t game,state,run,flags,fe,view,head,data,world,man;
    std::map<uint32_t,uintptr_t> nodes; // group -> its bytes
    uintptr_t add(size_t n){const auto at=next;next+=(n+0x1F)&~size_t(0xF);parts[at].resize(n);return at;}
    uint8_t* at(uintptr_t a,size_t n)const{
        auto it=parts.upper_bound(a);if(it==parts.begin())return nullptr;--it;
        if(a+n>it->first+it->second.size())return nullptr;
        return const_cast<uint8_t*>(it->second.data())+(a-it->first);
    }
    bool read(uintptr_t a,void* out,size_t n)const noexcept override{
        ++reads;if(broken&&a<=broken&&broken<a+n)return false;
        const auto p=at(a,n);if(!p)return false;std::memcpy(out,p,n);return true;
    }
    bool write(uintptr_t,const void*,size_t)const noexcept override{++writes;return false;}
    uintptr_t base()const noexcept override{return image;}
    template<class T>void put(uintptr_t a,T v){const auto p=at(a,sizeof v);if(!p){check(false,"the test wrote outside");return;}std::memcpy(p,&v,sizeof v);}
    uintptr_t node(const std::vector<uint32_t>& keys,size_t lo,size_t hi,uint32_t& index){
        if(lo>=hi)return head;
        const size_t mid=(lo+hi)/2;const auto n=add(0x38);
        put(n,node(keys,lo,mid,index));put(n+0x10,node(keys,mid+1,hi,index));put(n+8,head);put(n+0x20,keys[mid]);
        if(keys[mid]%7==0){const auto own=add(125);put(n+0x28,2);put(n+0x30,uint64_t(own));nodes[keys[mid]]=own;}
        else{put(n+0x28,1);put(n+0x30,index);nodes[keys[mid]]=data+125*index;++index;}
        return n;
    }
    explicit Fake(std::vector<uint32_t> keys){
        parts[image+0x4E00000].resize(0x20000);
        game=add(0x1000);state=add(0x40);run=add(0x40);flags=add(0x48);fe=add(0x4000);view=add(0x13800);world=add(0xB000);man=add(0x1000);head=add(0x38);data=add(125*keys.size());
        put(image+rva::GameMan,game);put(image+rva::EventState,state);put(image+rva::Running,run);put(image+rva::EventFlagMan,flags);put(image+rva::FeMan,fe);put(fe+0x28,view);put(view,image+0x39B1698);
        put(flags+0x1C,1000u);put(flags+0x20,125u);put(flags+0x24,uint32_t(keys.size()));put(flags+0x28,data);put(flags+0x38,head);
        put(head+0x19,uint8_t(1));uint32_t index=0;put(head+8,node(keys,0,keys.size(),index));
        put(image+0x4E0F598,world);put(man,image+mem::rva::PlayerInsVtable);
        notice(-1);mission(-1);ask(-1);block(~0u);kept(0,-1,-1);for(int i=0;i<3;++i)gauge(i,-1);
    }
    void ask(int v){put(game+0x18,v);}
    void player(bool there){put(world+0xA5A0,uint64_t(there?man:0));}
    void gauge(int slot,int name,uint64_t handle=~0ull){put(fe+0x3A30+0x20*slot,name);put(fe+0x3A38+0x20*slot,handle);}
    void mission(int v){put(game+0x1C,v);}
    void map(uint32_t v){put(world+0xA5B4,v);}
    void block(uint32_t v){put(run+0x2C,v);}
    void kept(uint64_t d,int m,int place){put(game+0xE90,d);put(game+0xEA0,m);put(game+0xEA4,place);}
    void counters(int retries,int deaths,int again,int resumed){put(state+0x28,retries);put(state+0x2C,deaths);put(state+0x34,uint8_t(again));put(state+0x35,uint8_t(resumed));}
    void notice(int v){put(view+0x132B8,v);put(view+0x132C0,uint64_t(v>0?0x7000:0));}   // what the player of the third kind plays
    bool flag(uint32_t id,bool on){
        const auto n=nodes.find(id/1000);if(n==nodes.end())return false;
        const auto p=at(n->second+id%1000/8,1);const uint8_t b=uint8_t(0x80u>>(id%1000&7));*p=on?*p|b:*p&uint8_t(~b);return true;
    }
    void clear(int script){for(int i=0;i<ownFlags;++i)flag(flagOf(script,i),false);}
};
static std::vector<uint32_t> own(int script){std::vector<uint32_t> k;for(int i=0;i<10;++i)k.push_back(flagOf(script,0)/1000+uint32_t(i));return k;}
static std::vector<uint32_t> keysOf(std::initializer_list<int> scripts){
    std::vector<uint32_t> k{0,5,8,9,6001,50000};for(int s:scripts)for(uint32_t x:own(s))k.push_back(x);
    std::sort(k.begin(),k.end());return k;
}
static bool is(std::span<const Event> e,std::initializer_list<std::pair<Kind,int>> want){
    if(e.size()!=want.size())return false;
    size_t i=0;for(const auto& [k,n]:want){if(e[i].kind!=k||e[i].number!=n)return false;++i;}
    return true;
}

// The order of a sortie, a retry and a way back as two real missions showed it (12-23 05:46 and 06:30): the number changes
// first, then the mission is asked for, the machine goes, the request is taken back, the machine is there.
static void way(){
    const int s=110;const uint32_t block=0x01010A00;Fake g(keysOf({110}));Watch w;
    const auto set=[&](int n,bool on=true){g.flag(flagOf(s,n),on);};
    const auto over=[&](int m,int to){   // asks for `to`, and the world changes; returns nothing told on the way but `ended`
        g.ask(to);(void)m;const auto e=w.update(g);std::vector<Event> all(e.begin(),e.end());
        const auto was=w.now().load;g.player(false);for(const auto& x:w.update(g))all.push_back(x);
        check(!w.now().loaded&&w.now().load==was,"no new number before the new world");
        g.put(Fake::image+rva::Running,uint64_t(0));g.block(~0u);g.clear(s);g.mission(to);for(const auto& x:w.update(g))all.push_back(x);
        g.ask(-1);for(const auto& x:w.update(g))all.push_back(x);
        g.put(Fake::image+rva::Running,uint64_t(g.run));g.player(true);for(const auto& x:w.update(g))all.push_back(x);
        check(w.now().loaded&&w.now().load==was+1,"a new number with the new world");
        (void)w.update(g);check(w.now().load==was+1,"one only");return all;
    };
    const auto start=[&]{set(5401);g.block(block);return w.update(g);};
    check(w.update(g).empty()&&w.now().load==0&&!w.now().loaded,"the title");
    g.mission(garage);g.player(true);check(w.update(g).empty()&&w.now().load==1,"the garage is the first world");
    g.mission(2010);check(w.update(g).empty()&&w.now().load==1,"the number changes before the world does");
    check(over(garage,2010).empty(),"a sortie is not a restart");
    check(is(start(),{{Kind::started,int(Start::fresh)}}),"in");
    const auto again=over(2010,2010);
    check(is(again,{{Kind::restarting,int(Start::again)},{Kind::ended,2010}}),"again is told before the world goes");
    g.counters(1,0,1,0);check(is(start(),{{Kind::started,int(Start::again)}}),"in again");
    g.kept(0x30000000,2010,911);check(is(w.update(g),{{Kind::checkpoint,911}}),"kept");
    check(is(over(2010,2010),{{Kind::restarting,int(Start::checkpoint)},{Kind::ended,2010}}),"to the checkpoint");
    g.counters(2,0,0,1);check(is(start(),{{Kind::started,int(Start::checkpoint)}})&&w.now().load==4,"in from there");
    const auto home=over(2010,garage);
    check(is(home,{{Kind::abandoned,garage},{Kind::ended,garage}}),"given up, told when the garage is asked for");
    g.mission(2010);(void)w.update(g);(void)over(garage,2010);g.kept(0,-1,-1);g.counters(0,0,0,0);(void)start();
    set(5406);check(is(w.update(g),{{Kind::succeeded,5406}}),"won");
    check(is(over(2010,garage),{{Kind::ended,garage}}),"home after a success is no giving up");
    // The world came back faster than it was looked at: another world all the same.
    const auto was=w.now().load;const auto other=g.add(0xB000);g.world=other;g.player(true);g.put(Fake::image+0x4E0F598,other);
    (void)w.update(g);check(w.now().load==was+1,"another world without a gap");
}
static void bosses(){
    Fake g(keysOf({110}));Watch w;g.player(true);g.mission(2010);g.gauge(0,2350,77);
    check(w.update(g).empty(),"a gauge outside the body is nobody's");g.gauge(0,-1);
    g.block(0x01010A00);g.flag(flagOf(110,5401),true);(void)w.update(g);
    g.gauge(0,530,77);g.gauge(1,540,78);auto e=w.update(g);
    check(is(e,{{Kind::boss,530},{Kind::boss,540}})&&e[1].slot==1&&w.now().bosses[1].handle==78,"two at once");
    check(w.update(g).empty(),"told once");
    g.gauge(1,541,79);e=w.update(g);check(is(e,{{Kind::bossGone,540},{Kind::boss,541}})&&e[0].slot==1,"another one in its place");
    g.gauge(1,-1);g.gauge(0,-1);check(is(w.update(g),{{Kind::bossGone,530},{Kind::bossGone,541}})&&w.now().bosses[0].name==-1,"gone");
    g.gauge(2,8320,80);(void)w.update(g);g.block(~0u);
    check(is(w.update(g),{{Kind::ended,2010},{Kind::bossGone,8320}}),"gone with the mission");
}

// Home from a mission its number stays, and only the map tells the garage (four PCs, 2026-12-27). Without that the tries of the last sortie
// counted on in the next one. A restart: the script says "begun" once more in the old world before that is gone.
static void home(){
    constexpr int s=110;const uint32_t block=0x01010A00;Fake g(keysOf({s}));Watch w;
    const auto begun=[&](bool on){g.flag(flagOf(s,5401),on);g.block(on?block:~0u);const auto e=w.update(g);return std::vector<Event>(e.begin(),e.end());};
    g.mission(2010);g.map(~0u);g.player(true);(void)w.update(g);
    check(is(begun(true),{{Kind::started,int(Start::fresh)}})&&w.now().attempt==1,"the first sortie");
    g.map(block);check(w.update(g).empty()&&w.now().mission==2010&&w.now().running,"the map of a mission is there");
    g.ask(2010);check(is(w.update(g),{{Kind::restarting,int(Start::again)}}),"asked for once more");
    (void)begun(false);g.ask(-1);(void)begun(true);g.player(false);(void)w.update(g);g.map(~0u);g.player(true);(void)begun(false);(void)begun(true);
    check(w.now().attempt==3,"two for one restart");
    g.ask(garage);check(is(w.update(g),{{Kind::abandoned,garage}}),"given up");
    (void)begun(false);g.player(false);g.ask(-1);(void)w.update(g);g.player(true);(void)w.update(g);
    check(w.now().loaded&&w.now().mission==2010,"nothing tells the garage before its map is there");
    g.map(0x000A0000);check(w.update(g).empty()&&w.now().mission==garage&&!w.now().attempt&&!w.now().running,"home");
    g.ask(2010);check(w.update(g).empty()&&w.now().mission==garage,"asked for, and still at home");
    g.player(false);g.ask(-1);(void)w.update(g);check(w.now().mission==2010&&!w.now().loaded,"on the way");
    g.map(~0u);g.player(true);(void)w.update(g);
    check(is(begun(true),{{Kind::started,int(Start::fresh)}})&&w.now().attempt==1,"the next sortie into the same mission counts from one");
}

// Every way a mission can end, by the first number that comes of it. "Over" alone is neither, and what follows is told no more.
static void ends(){
    struct End{Kind kind;std::vector<int> numbers;};
    for(const auto& end:{End{Kind::succeeded,{5403,5404,5424,5405}},End{Kind::succeeded,{5403,5404,5405}},End{Kind::succeeded,{5403}},End{Kind::succeeded,{5406,5403,5424}},
                         End{Kind::succeeded,{5424,5405}},End{Kind::failed,{5414,5425,5415}},End{Kind::failed,{5414,5427}},End{Kind::failed,{5490,5414}}}){
        constexpr int s=250;Fake g(keysOf({s}));Watch w;const auto set=[&](int n){g.flag(flagOf(s,n),true);};
        g.player(true);g.mission(2030);g.block(0x01023200);set(5401);check(is(w.update(g),{{Kind::started,int(Start::fresh)}}),"a mission");
        set(5402);set(5481);check(w.update(g).empty() && w.now().outcome==Outcome::open,"over, and not known how");
        for(size_t i=0;i<end.numbers.size();++i){
            set(end.numbers[i]);const auto e=w.update(g);
            check(i?e.empty():is(e,{{end.kind,end.numbers[0]}}),"the first number tells it, once");
            check(w.now().outcome==(end.kind==Kind::succeeded?Outcome::succeeded:Outcome::failed),"and it stays");
        }
    }
}

static void play(){
    constexpr int s=110;const uint32_t block=0x01010A00;   // m01_01_10_00, the smuggling run
    Fake g(keysOf({110,1040}));Watch w;
    const auto set=[&](int n,bool on=true){g.flag(flagOf(s,n),on);};
    check(scriptOf(block)==110&&scriptOf(~0u)==0&&scriptOf(0x3C000000)==0,"block to script");
    check(flagOf(110,5385)==2101105385u&&flagOf(1040,5920)==2110405920u,"the ids the game's scripts use");
    const auto f=Flags::open(g);check(f.has_value(),"the flags open");
    for(uint32_t id:{2101100000u,2101100007u,2101102310u,2101109999u,2110405920u,5074u,50000999u}){
        check(f->get(g,id)==false,"a flag that is off");g.flag(id,true);check(f->get(g,id)==true,"a flag that is on");
        check(f->get(g,id^1)==false,"its neighbour stays");g.flag(id,false);
    }
    check(!f->get(g,77000u),"a group the game does not have");
    check(w.update(g).empty()&&w.now().mission==-1,"nothing before the first map");
    g.mission(garage);g.block(0x01000100);g.flag(flagOf(1,5401),true);check(w.update(g).empty()&&!w.now().running,"the garage is not a mission");
    // The way in: the mission's own events of that time are no news, the body begins with the block.
    g.mission(2010);g.block(~0u);(void)w.update(g);set(2100);set(5300);set(5401);check(w.update(g).empty(),"the way in");
    g.block(block);check(is(w.update(g),{{Kind::started,int(Start::fresh)}}),"the body starts");
    check(w.now().running&&w.now().script==110&&w.now().attempt==1&&w.done(2100)&&!w.done(2310),"how it stands");
    check(w.update(g).empty(),"once only");
    g.notice(20103000);check(is(w.update(g),{{Kind::goal,20103000}})&&w.now().goal==20103000,"the first goal");
    set(2200);set(2202);set(5416);check(is(w.update(g),{{Kind::step,2200},{Kind::step,2202}}),"two steps, no common number");
    g.notice(-1);check(w.update(g).empty()&&w.now().goal==20103000,"the text is gone, the goal is not");
    g.notice(20103000);check(w.update(g).empty(),"the same text again is no new goal");
    g.put(g.view,uint64_t(1));g.notice(20103900);check(w.update(g).empty(),"not the display: nothing is read");g.put(g.view,Fake::image+0x39B1698);g.notice(-1);check(w.update(g).empty(),"no text");
    set(2202,false);check(w.update(g).empty(),"a step that is taken back is silent");
    set(2202);check(is(w.update(g),{{Kind::step,2202}}),"and counts when it is done again");
    set(2310);g.kept(0x30000000,2010,911);const auto cp=w.update(g);
    check(is(cp,{{Kind::step,2310},{Kind::checkpoint,911}})&&w.now().checkpoint&&w.now().place==911,"the checkpoint");
    check(cp[0].mission==2010&&cp[1].sequence==cp[0].sequence+1,"mission and sequence");
    // The machine is destroyed, then from the checkpoint: its steps come back before the body, so they are not told again.
    set(5490);check(is(w.update(g),{{Kind::failed,5490}})&&w.now().outcome==Outcome::failed,"failed");
    set(5425);check(w.update(g).empty(),"told once");
    g.block(~0u);check(is(w.update(g),{{Kind::ended,2010}})&&!w.now().running&&!w.done(2310),"the end of the attempt");
    g.clear(s);g.counters(1,1,0,1);(void)w.update(g);
    for(int n:{2100,2200,2202,2310,5401})set(n);g.block(block);
    check(is(w.update(g),{{Kind::started,int(Start::checkpoint)}})&&w.now().attempt==2&&w.now().outcome==Outcome::open&&w.now().retries==1&&w.now().deaths==1,"from the checkpoint");
    check(w.done(2310),"what was done before it");
    // Again from the beginning, and this time the block never went away in between.
    g.clear(s);g.kept(0,-1,-1);g.counters(2,1,1,0);check(is(w.update(g),{{Kind::ended,2010}}),"the flags were cleared under it");
    check(!w.now().checkpoint&&w.now().place==-1,"no checkpoint left");
    set(5401);check(is(w.update(g),{{Kind::started,int(Start::again)}})&&w.now().attempt==3,"again");
    g.notice(20103000);check(is(w.update(g),{{Kind::goal,20103000}}),"the first goal again");
    g.notice(20103900);check(is(w.update(g),{{Kind::goal,20103900}}),"the next goal");
    set(5402);set(5406);check(is(w.update(g),{{Kind::succeeded,5406}})&&w.now().outcome==Outcome::succeeded,"succeeded");
    g.notice(completedText);set(5424);check(w.update(g).empty()&&w.now().goal==20103900,"the text COMPLETED is not a goal");
    // Straight on into another mission.
    g.counters(0,0,0,0);g.mission(7920);g.block(0x010A2800);g.flag(flagOf(1040,5401),true);
    const auto next=w.update(g);
    check(is(next,{{Kind::ended,7920},{Kind::started,int(Start::fresh)}}),"the next mission");
    check(next[0].mission==2010&&next[1].mission==7920&&w.now().attempt==1&&w.now().script==1040,"whose events they are");
    // Memory that cannot be read says nothing and loses nothing.
    g.flag(flagOf(1040,2200),true);g.broken=g.nodes[flagOf(1040,3000)/1000]+3;
    check(w.update(g).empty()&&w.now().running,"unreadable");
    g.broken=0;check(is(w.update(g),{{Kind::step,2200}}),"told when it can be read again");
    g.broken=g.run+0x2C;check(w.update(g).empty()&&w.now().running,"the block cannot be read");
    g.broken=0;g.mission(garage);g.block(~0u);check(is(w.update(g),{{Kind::abandoned,garage},{Kind::ended,garage}})&&w.now().outcome==Outcome::abandoned,"given up, seen late");
    check(w.update(g).empty()&&w.now().attempt==0&&w.now().mission==garage,"back in the garage");
    way();bosses();
    // The machine is destroyed, as recorded in mission 3430 (2026-12-24): the script never says 5490.
    {
        Watch w2;Fake d(keysOf({110}));d.mission(2010);d.block(block);d.flag(flagOf(s,5401),true);
        check(is(w2.update(d),{{Kind::started,int(Start::fresh)}}),"destroyed: started");
        d.flag(flagOf(s,5402),true);check(w2.update(d).empty()&&w2.now().outcome==Outcome::open,"over, and nobody knows how yet");
        d.flag(flagOf(s,5414),true);check(is(w2.update(d),{{Kind::failed,5414}})&&w2.now().outcome==Outcome::failed,"destroyed: failed before it is shown");
        d.notice(failedText);d.flag(flagOf(s,5425),true);check(w2.update(d).empty(),"destroyed: told once");
        FinalPage page;check(!page.tells()&&!page.step(d,1000,false)&&page.tells(),"shown is not yet its page, and that one will be told");
        d.flag(flagOf(s,5415),true);check(!page.step(d,1050,false)&&page.step(d,1100,false)&&!page.tells(),"the menu of a failure, ten times a second");
        check(!page.step(d,1150,true)&&!page.step(d,1300,false),"again: the flag of the last try still stands after the load");
        d.flag(flagOf(s,5415),false);check(!page.step(d,1400,false),"and goes");
        d.flag(flagOf(s,5405),true);check(page.step(d,1500,false),"RESULT");
        d.block(~0u);check(!page.step(d,1600,false),"gone with the world");d.block(block);check(!page.step(d,1700,false),"back without a load seen");
        d.flag(flagOf(s,5405),false);check(!page.step(d,1800,false),"closed");d.flag(flagOf(s,5405),true);
        d.mission(garage);check(!page.step(d,1900,false)&&!page.tells(),"none in the garage");
    }
    // More at once than one frame can hold.
    Watch many;Fake h(keysOf({110}));h.mission(2010);h.block(block);h.flag(flagOf(s,5401),true);(void)many.update(h);
    for(int n=2000;n<2100;++n)h.flag(flagOf(s,n),true);
    check(many.update(h).size()==Watch::most&&many.dropped()==100-Watch::most,"the overflow is counted");
    // A mission without its groups: no steps, no start, no crash. A torn tree ends.
    Watch none;Fake e({5,6,8});e.mission(2010);e.block(block);check(none.update(e).empty()&&!none.now().running,"no groups");
    e.put(e.head+8,e.head+8);e.put(e.flags+0x24,0u);check(none.update(e).empty(),"no count");
    Fake loop({5});const auto root=[&]{uintptr_t p{};loop.read(loop.head+8,&p,8);return p;}();loop.put(root+0x10,root);loop.put(root,root);
    check(!Flags::open(loop)->get(loop,2101105401u),"a loop in the tree");
    g.reads=0;(void)w.update(g);check(g.reads<25,"cheap in the garage");
    g.mission(2010);g.block(block);(void)w.update(g);g.reads=0;(void)w.update(g);check(g.reads<80,"cheap in a mission");
    check(!g.writes&&!h.writes&&!e.writes,"never writes");
}

static int replay(const char* file){
    std::ifstream in(file);std::string line;std::vector<std::vector<std::string>> rows;std::vector<uint32_t> keys;
    while(std::getline(in,line)){std::istringstream s(line);std::vector<std::string> w;for(std::string x;s>>x;)w.push_back(x);if(!w.empty())rows.push_back(w);}
    for(const auto& r:rows)if(r[1]=="G")keys.push_back(uint32_t(std::stoul(r[2])));
    std::sort(keys.begin(),keys.end());keys.erase(std::unique(keys.begin(),keys.end()),keys.end());
    if(rows.empty()||keys.empty()){printf("nothing to play in %s\n",file);return 1;}
    Fake g(keys);Watch w;size_t shown=0;
    const auto n=[](const std::string& x){return std::stoll(x);};
    for(size_t i=0;i<rows.size();++i){
        const auto& r=rows[i];const char k=r[1][0];
        if(k=='M')g.mission(int(n(r[2])));
        if(k=='B')g.block(uint32_t(n(r[2])));
        if(k=='K')g.kept(std::stoull(r[2]),int(n(r[3])),int(n(r[4])));
        if(k=='E')g.counters(int(n(r[2])),int(n(r[3])),int(n(r[4])),int(n(r[5])));
        if(k=='N')g.notice(int(n(r[2])));
        if(k=='R')g.ask(int(n(r[2])));
        if(k=='P')g.player(r[2]=="1");
        if(k=='W')g.gauge(int(n(r[2])),int(n(r[3])),std::stoull(r[4]));
        if(k=='F')g.flag(uint32_t(std::stoul(r[2])),r[3]=="1");
        if(i+1<rows.size()&&rows[i+1][0]==r[0])continue;   // the same sample
        for(const auto& e:w.update(g)){++shown;printf("%s %-10s mission %d number %d attempt %d load %u\n",r[0].c_str(),name(e.kind),e.mission,e.number,w.now().attempt,w.now().load);}
    }
    printf("%zu events, %u dropped\n",shown,w.dropped());return 0;
}
int main(int argc,char** argv){
    play();
    ends();
    home();
    if(bad){printf("%d checks failed\n",bad);return 1;}
    if(argc>1)return replay(argv[1]);
    puts("mission progress ok");
}
