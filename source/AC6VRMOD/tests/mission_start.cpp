// src/mission_start.hpp: the four rules, the player's file, and the reader. Argument: docs/AC6VR.mission.txt, to
// check that the file we hand out says the same as the built-in table.
#include "mission_start.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
using namespace ac6;
using namespace ac6::start;
static int bad;
static void check(bool ok,const char* what){if(!ok){++bad;printf("FAIL %s\n",what);}}
static bool is(const Decision& d,Power p,Why w){return d.power==p && d.why==w;}
struct Fake final:mem::Memory{
    std::map<uintptr_t,int64_t> words;
    bool read(uintptr_t a,void* out,size_t n)const noexcept override{
        const auto it=words.find(a);if(it==words.end()||n>8)return false;
        std::memcpy(out,&it->second,n);return true;
    }
    bool write(uintptr_t,const void*,size_t)const noexcept override{++writes;return false;}
    uintptr_t base()const noexcept override{return 0x140000000ull;}
    mutable int writes{};
};
// The game's side of the story, one call per event.
struct Play{
    Router r;Table t;int now{-1},savedMission{-1},savedMap{-1};
    void see(int request){r.watch(Game{now,request,savedMission,savedMap});}
    Decision go(){return r.at(Game{now,-1,savedMission,savedMap},t);}
    void toGarage(){savedMission=savedMap=-1;see(garage);now=garage;see(garage);see(-1);}
    Decision enter(int m){now=m;see(-1);see(m);see(m);see(-1);return go();}   // the order seen live
    void checkpoint(){savedMission=now;savedMap=50100000;see(-1);}
    Decision again(){savedMission=savedMap=-1;return enter(now);}
    Decision resume(){return enter(savedMission);}
};
int main(int argc,char** argv){
    // From the garage: the table.
    Play p;p.toGarage();
    check(is(p.enter(2030),Power::cold,Why::table),"a sortie is dark");
    p.toGarage();check(is(p.enter(5040),Power::running,Why::table),"one that begins in the air");
    p.toGarage();check(is(p.enter(6010),Power::running,Why::table),"one whose AC has just come down");
    for(int m:{7920,7970}){
        p.toGarage();check(is(p.enter(m),Power::cold,Why::table),"Chapter 1-1: startup from garage");
        check(is(p.again(),Power::cold,Why::table),"Chapter 1-1: start over");
        p.checkpoint();check(is(p.resume(),Power::running,Why::midway),"Chapter 1-1: resume without startup");
        check(is(p.again(),Power::cold,Why::table),"Chapter 1-1: start over after checkpoint");
    }
    // The 59 of the story: 5 that are under way, 24 powered landings, 30 startup sequences.
    const int under[]={3230,5040,6000,6020,7940},
        landed[]={2050,2055,2080,2211,2220,2230,2250,3011,3030,3320,3420,3430,4030,
            4035,4100,5010,5020,5050,5100,5105,6010,7950,7980,7990},
        standing[]={2010,2020,2025,2030,2060,2100,2120,2140,2170,2180,2200,2240,3043,3500,
            4000,4010,4015,4020,4021,4026,4110,4200,5030,5110,7900,7910,7920,7930,7960,7970};
    check(std::size(under)==5 && std::size(landed)==24 && std::size(standing)==30,"59 missions");
    int running=0;
    for(int m=firstMission;m<9000;++m){
        const auto in=[m](const auto& a){return std::find(std::begin(a),std::end(a),m)!=std::end(a);};
        p.toGarage();const bool on=p.enter(m).power==Power::running;
        running+=on;
        if(on!=(in(under) || in(landed)) || (on && in(standing))){printf("mission %d ",m);check(false,"its power");}
    }
    check(running==29,"29 begin running");
    p.toGarage();check(is(p.enter(9203),Power::running,Why::table) ,"training");
    p.toGarage();check(is(p.enter(9331),Power::running,Why::table),"arena, the last number");
    p.toGarage();check(is(p.enter(9332),Power::cold,Why::table),"after the arena");
    p.toGarage();check(is(p.enter(9100),Power::running,Why::table),"AC TEST");
    p.toGarage();check(is(p.enter(9100),Power::running,Why::table),"AC TEST, once more from the garage");
    {
        // A start for a test: dark, over the table and over a file that says otherwise. Nothing else changes.
        Play dark;dark.t=parse("9100 running\n2010 running\n");dark.t.coldTest();
        dark.toGarage();check(is(dark.enter(9100),Power::cold,Why::file),"AC TEST of a test");
        dark.toGarage();check(is(dark.enter(9100),Power::cold,Why::file),"and again");
        dark.toGarage();check(is(dark.enter(2010),Power::running,Why::file) && dark.t.skipped==0,"the rest of the file");
        dark.toGarage();check(is(dark.enter(9203),Power::running,Why::table),"training");
        Play asked;asked.t=parse("9100 cold\n");asked.toGarage();check(is(asked.enter(9100),Power::cold,Why::file),"who wants it dark writes it down");
    }
    // Again from the beginning: the table once more. From a checkpoint: running.
    p.toGarage();p.enter(2030);
    check(is(p.again(),Power::cold,Why::table),"again, from the beginning");
    p.checkpoint();check(is(p.resume(),Power::running,Why::midway),"from the checkpoint");
    check(is(p.resume(),Power::running,Why::midway),"from the checkpoint, twice");
    check(is(p.again(),Power::cold,Why::table),"the beginning after a checkpoint");
    // The map comes up again and nobody asked for the mission: its next area.
    check(is(p.go(),Power::running,Why::midway),"the next area");
    // The next mission without the garage, but another AC stands still.
    p.checkpoint();p.savedMission=p.savedMap=-1;
    check(is(p.enter(4030),Power::running,Why::onward),"straight on");
    check(is(p.enter(4200),Power::cold,Why::table),"another AC");
    check(is(p.again(),Power::cold,Why::table),"and again from its beginning");
    p.checkpoint();check(is(p.resume(),Power::running,Why::midway),"its checkpoint");
    // The game was closed in the middle of a mission and goes on from the title.
    Play title;title.savedMission=4020;title.savedMap=41000000;
    check(is(title.enter(4020),Power::running,Why::midway),"continued from the title");
    // An old checkpoint of another mission says nothing about this one.
    Play stale;stale.toGarage();stale.savedMission=4020;stale.savedMap=41000000;
    check(is(stale.enter(2030),Power::cold,Why::table),"another mission's checkpoint");
    // The request was missed.
    Play blind;blind.toGarage();blind.now=2030;blind.see(-1);
    check(is(blind.go(),Power::cold,Why::table),"missed, from the garage: the table");
    check(is(blind.go(),Power::running,Why::midway),"missed, no garage: it goes on");
    // The add-on came up late, or no number can be read.
    Router r;check(is(r.at(Game{3043,-1,-1,-1}),Power::cold,Why::table),"nothing known before");
    r.watch(Game{garage,-1,-1,-1});
    check(is(r.at({}),Power::cold,Why::unknown) && is(r.at(Game{garage,-1,-1,-1}),Power::cold,Why::unknown),"no number");
    check(is(r.at(Game{3043,-1,-1,-1}),Power::cold,Why::table),"the garage is not forgotten meanwhile");
    r.reset();check(is(r.at(Game{3043,-1,-1,-1}),Power::cold,Why::table),"after a reset");

    // The player's file.
    const auto t=parse("\xEF\xBB\xBF# note\r\n\r\n5030 \xE8\xB5\xB7\xE5\x8B\x95\xE6\xB8\x88\xE3\x81\xBF  # x\r\n"
        "5040\xE3\x80\x80\xE5\x88\x87\r\n  9300-9331\tcold\n2010 running my note\n2010 cold\n4200 \xE8\xB5\xB7\xE5\x8B\x95");
    check(t.skipped==0 && t.rules.size()==6,"every line is understood");
    check(t.of(5030)==Power::running && t.of(5040)==Power::cold && t.of(9310)==Power::cold && t.of(4200)==Power::running,"values");
    check(t.of(2010)==Power::cold,"the last line wins");
    check(!t.of(2020) && !t.of(9332),"not in the file");
    const auto broken=parse("5030\nabc cold\n5030 maybe\n9331-9300 cold\n99 cold\n123456 cold\n-5 cold\n5030- cold\n1-2-3 cold\n\xFF\xFE cold\n5040 cold");
    check(broken.skipped==10 && broken.rules.size()==1 && broken.of(5040)==Power::cold,"broken lines are skipped, the rest counts");
    check(parse("").rules.empty() && parse("\n\n#\n").skipped==0,"an empty file");
    // As we hand it out (a number and the power), and after AC6VR.exe has put the titles behind them.
    const auto bare=parse("2010 cold\r\n5040 running\r\n9300-9331 running  # ours\r\n"),
        named=parse("2010 cold  # \xE9\xA1\x8C\xE5\x90\x8D / Title\r\n5040 running  # \xE9\xA1\x8C \"No. 2\" #3 / K\xC3\xA1 5030 cold\r\n9300-9331 running  # ours\r\n");
    for(const auto* each:{&bare,&named})
        check(each->skipped==0 && each->rules.size()==3 && each->of(2010)==Power::cold && each->of(5040)==Power::running &&
            each->of(9331)==Power::running && !each->of(5030),"with and without titles");
    check(parse(std::string(5000,'9')).skipped==1,"one long line");
    std::string many;for(int i=0;i<1200;++i) many+="5030 cold\n";
    check(parse(many).rules.size()==ruleLimit && parse(many).skipped==200,"a limit");
    check(load("no such file here.txt").rules.empty(),"no file");
    p=Play{};p.t=t;p.toGarage();check(is(p.enter(5040),Power::cold,Why::file),"the file over the table");
    check(is(p.enter(5030),Power::running,Why::onward),"but not over the rules above");
    p.toGarage();check(is(p.enter(2020),Power::cold,Why::table),"a mission that is not in the file");
    if(argc>1){
        const auto own=load(argv[1]);
        std::ifstream in(argv[1],std::ios::binary);
        for(std::string l;std::getline(in,l);) if(!l.empty() && l[0]>='0' && l[0]<='9' && l.rfind("9300-9331 ",0) && l.rfind("9100 ",0))
            check(l.find('#')==l.npos,"no title of the game in the file we hand out");
        check(own.skipped==0 && own.rules.size()>60,"the file we hand out");
        const Table none;
        for(int m=firstMission;m<10000;++m) if(const auto v=own.of(m)){
            Router a;check(a.at(Game{m,-1,-1,-1},none).power==*v,"it says the same as the built-in table");
        }
    }

    // The reader.
    Fake m;const uintptr_t at=0x7ff4f0000000ull;
    check(!game(m),"no GameMan static");
    m.words[0x144E140B0ull]=0;check(!game(m),"no GameMan yet");
    m.words[0x144E140B0ull]=int64_t(at);check(!game(m),"unreadable");
    m.words[at+0x18]=9100;m.words[at+0x1C]=9100;m.words[at+0xEA0]=-1;check(!game(m),"half of it");
    m.words[at+0xEB0]=-1;const auto g=game(m);
    check(g && g->mission==9100 && g->request==9100 && g->savedMission==-1 && g->savedMap==-1,"all four numbers");
    check(m.writes==0,"never writes");
    printf("%s\n",bad?"mission_start FAILED":"mission_start ok");
    return bad!=0;
}
