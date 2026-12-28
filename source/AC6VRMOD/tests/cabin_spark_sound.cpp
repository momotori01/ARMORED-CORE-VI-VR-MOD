// The crack of a cockpit spark (src/cabin_spark_sound.hpp) with a sound engine that only notes what it is told. As the game's own it
// works through its orders between two pictures: an object that has just been announced is not known yet.
#include "cabin_spark_sound.hpp"
#include <iostream>
#include <map>
#include <set>
#include <vector>

using namespace ac6;
using spark::Place;
using spark::Vec;
#define CHECK(x) do{if(!(x)){std::cerr<<"cabin_spark_sound line "<<__LINE__<<"  " #x "\n";std::exit(1);}}while(0)

namespace {
struct Note { uint32_t event; uint64_t object; float gain; };
std::vector<Note> posted;
std::vector<std::pair<uint32_t,int>> stopped;
std::set<uint64_t> announced, known;
std::set<uint32_t> over;                         // playing numbers that have come to their end
std::map<uint64_t,Place> places;
Place ears{{0,0,1},{0,1,0},{1000,20,-300}}, last{};
float gain=1;
bool up=true, placed=true, refuse=false;
int orders=0;
void work(){known.insert(announced.begin(),announced.end());announced.clear();}

spark::Engine fake(){
    spark::Engine e;
    e.initialized=[]{return up;};
    e.registerObject=[](uint64_t o,const char*){++orders;announced.insert(o);return 1;};
    e.listeners=[](uint64_t o,uint64_t* id,uint32_t& n){if(!known.contains(o)) return 15;if(id) id[0]=77;n=1;return 1;};
    e.post=[](uint32_t event,uint64_t object,uint32_t,void*,void*,uint32_t,void*,uint32_t){
        if(refuse) return 0u;
        posted.push_back({event,object,gain});return uint32_t(posted.size());};
    e.stop=[](uint32_t id,int32_t fade,int){stopped.push_back({id,fade});};
    e.eventOf=[](uint32_t id){return over.contains(id)?0u:1u;};
    e.defaultListeners=[](uint64_t){return 1;};
    e.gain=[](uint64_t,uint64_t,float g){gain=g;return 1;};
    e.setPlace=[](uint64_t o,const Place& p){places[o]=last=p;return 1;};
    e.ears=[](uint64_t id,Place& p){if(id!=77 || !placed) return 2;p=ears;return 1;};
    return e;
}
bool near_(float a,float b,float by=.02f){return std::abs(a-b)<by;}
}

int main(){
    using Said=spark::Player::Said;
    using Mode=CockpitSparks::Mode;
    constexpr int64_t ms=1'000'000;
    // The numbers the game itself uses for these names (its sound banks).
    CHECK(boot::number("play_p000200000")==boot::kChoices[4].event);
    CHECK(spark::kSounds[0].event==150270323u && spark::kSounds[2].event==842782378u && spark::kSounds[4].event==1607135923u && spark::kFall.event==768611392u);
    CHECK(spark::kFirst>=0 && spark::kFirst<=int(spark::kSounds.size()));
    for(const auto& s:spark::kSounds) CHECK(s.gain>0 && s.gain<=boot::kMostGain && s.away>=2);
    const spark::Head ahead{{1,0,0},{0,1,0},{0,0,1},{0,1.05f,-.28f}};
    const auto cue=[](size_t site,Mode mode,int64_t now,bool again=false){
        return CockpitSparks::Cue{now,1,1,mode,CockpitSparkMounts::sites[site],false,again,0};};
    spark::Player none{spark::Engine{}};
    CHECK(none.crack(cue(0,Mode::Surge,1),ahead,1).what==Said::NoEngine && none.fall(1,ahead).what==Said::NoEngine);
    CHECK(none.frame(1,true,ahead).what==Said::Silent);

    spark::Player p{fake()};
    // All that was asked for has come to its end, as it does in the game within two seconds.
    const auto ended=[&]{for(uint32_t i=1;i<=posted.size();++i) over.insert(i);p.frame(1,true,ahead);};
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,0).what==Said::Silent && posted.empty());
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,9).what==Said::Silent && posted.empty());
    up=false;
    p.frame(1,true,ahead);
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,1).what==Said::NoEngine && posted.empty() && !orders);
    up=true;
    // Without the cabin nothing is asked of the engine.
    p.frame(1,false,ahead);
    CHECK(!orders);
    // All gaps are announced with the first picture: the first crack of each is heard.
    p.frame(1,true,ahead);
    CHECK(orders==int(CockpitSparkMounts::sites.size())+3);
    work();
    p.frame(1,true,ahead);
    CHECK(orders==int(CockpitSparkMounts::sites.size())+3);
    for(size_t i=0;i<CockpitSparkMounts::sites.size();++i){
        CHECK(p.crack(cue(i,Mode::Surge,int64_t(i)*200*ms+1),ahead,1).what==Said::Started);
        over.insert(uint32_t(posted.size()));
    }
    ended();
    posted.clear();over.clear();
    placed=false;
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,1).what==Said::NoPlace && posted.empty());
    placed=true;
    // The game lets go of all objects, as it might after a mission: one crack is lost, not all that follow.
    known.clear();announced.clear();
    p.frame(1,true,ahead);
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,1).what==Said::NoPlace);
    p.frame(1,true,ahead);work();

    // To the left, below and ahead; at the listener, wherever in the world that is.
    const float far_=spark::kSounds[0].away;
    auto s=p.crack(cue(0,Mode::Surge,1),ahead,1);
    CHECK(s.what==Said::Started && posted.size()==1 && posted[0].event==spark::kSounds[0].event);
    CHECK(s.way.x<-.3f && s.way.y<-.4f && s.way.z>.5f);
    CHECK(near_(last.at.x,1000+far_*s.way.x) && near_(last.at.y,20+far_*s.way.y) && near_(last.at.z,-300+far_*s.way.z));
    const auto object=posted[0].object;
    // The machine flies on and turns while it sounds: it stays at its gap, left of the pilot and as far away.
    ears.at={1040,25,-280};
    p.frame(200*ms,true,ahead);
    CHECK(near_(places[object].at.x,1040+far_*s.way.x) && near_(places[object].at.z,-280+far_*s.way.z));
    ears.ahead={1,0,0};
    p.frame(400*ms,true,ahead);
    CHECK(near_(places[object].at.z,-280-far_*s.way.x) && near_(places[object].at.x,1040+far_*s.way.z));
    ears.ahead={0,0,1};
    // The head turns to the left by a quarter: what was left is ahead.
    const spark::Head turned{{0,0,1},{0,1,0},{-1,0,0},{0,1.05f,-.28f}};
    p.frame(500*ms,true,turned);
    CHECK(places[object].at.z>-280+.3f*far_);
    // It has ended: told once, and its place is left alone.
    over.insert(s.playing);
    const auto end=p.frame(900*ms,true,ahead);
    CHECK(end.what==Said::Ended && end.playing==s.playing && end.event==posted[0].event && end.ms==899);
    const auto left=places[object];
    ears.at={0,0,0};
    CHECK(p.frame(911*ms,true,ahead).what==Said::Silent && places[object].at.x==left.at.x);
    ears.at={1000,20,-300};
    // The other side, on an object of its own; over the head.
    const auto right=p.crack(cue(3,Mode::Surge,1),ahead,1);
    CHECK(right.way.x>.3f && posted[1].object!=posted[0].object);
    CHECK(p.crack(cue(2,Mode::Surge,1),ahead,1).way.y>.4f);
    // Broken numbers are not played.
    ears.ahead={0,0,0};
    CHECK(p.crack(cue(0,Mode::Surge,1),ahead,1).what==Said::NoPlace);
    ears.ahead={0,0,1};
    p.frame(1,true,ahead);work();

    // Louder for a hit than for the calm crackle, smaller for the second of a volley, and never the same twice.
    ended();
    int64_t later=10'000*ms;
    const auto level=[&](Mode m,bool again){
        float sum=0;
        for(int i=0;i<200;++i){CHECK(p.crack(cue(0,m,later+=200*ms,again),ahead,1).what==Said::Started);over.insert(uint32_t(posted.size()));sum+=gain;}
        return sum/200;
    };
    const float hit=level(Mode::Surge,false),calm=level(Mode::LowAP,false),second=level(Mode::Surge,true);
    CHECK(hit>1.5f*calm && second<.8f*hit);
    CHECK(posted[posted.size()-1].gain!=posted[posted.size()-2].gain);
    CHECK(stopped.empty());

    // The switches fall: one clunk ahead, with a gain of its own, that no spark cuts.
    const auto fell=p.fall(5000*ms,ahead);
    CHECK(fell.what==Said::Started && posted.back().event==spark::kFall.event && gain==spark::kFall.gain && std::abs(fell.way.x)<.01f && fell.way.z>.5f);
    for(size_t i=0;i+1<posted.size();++i) CHECK(posted[i].object!=posted.back().object);

    ended();
    // The chosen one, from the table of our own: a recording for a spark, to its end, then a rest; never the same twice.
    posted.clear();stopped.clear();
    {
        std::set<uint32_t> heard;
        int64_t t=20000*ms,free=0;
        uint32_t before=0;
        int silent=0;
        for(int i=0;i<400;++i){
            t+=(i%5?150:1700)*ms;
            const auto o=p.crack(cue(size_t(i)%4,Mode::Surge,t),ahead,spark::kFirst,true);
            if(t<free){CHECK(o.what==Said::Resting && !o.playing);++silent;continue;}
            CHECK(o.what==Said::Started && !o.lost && o.event!=before && gain<1.3f);
            heard.insert(before=o.event);
            int length=0;
            for(int k=ownsound::Spark;k<=ownsound::SparkLast;++k) if(ownsound::id('e',k)==o.event) length=ownsound::kTakes[size_t(k)].ms;
            CHECK(length>1000);
            free=t+(length+spark::kRestMs)*ms;
            p.frame(t+1500*ms,true,ahead);
        }
        CHECK(heard.size()==5 && silent>200 && posted.size()==400u-size_t(silent) && stopped.empty());
        const auto f=p.fall(t,ahead,true);
        CHECK(f.what==Said::Started && f.event==ownsound::id('e',ownsound::Fall) && gain==1);
    }
    // Under a finger: each hand from the side where the switch stands, the chosen recording, and never two of one hand at once.
    {
        ended();
        posted.clear();stopped.clear();over.clear();
        for(auto& t:ownsound::kTakes) if(&t>=&ownsound::kTakes[ownsound::Click] && &t<=&ownsound::kTakes[ownsound::ClickLast]) CHECK(t.placed && t.ms>=20 && t.ms<=600);
        CHECK(spark::kClickFirst>=1 && ownsound::Click+spark::kClickFirst-1<=ownsound::ClickLast);
        p.frame(2'000'000*ms,true,ahead);work();p.frame(2'000'001*ms,true,ahead);
        const auto l=p.click(2'000'002*ms,0,{-.4f,.52f,.36f},ahead,1),r=p.click(2'000'002*ms,1,{.36f,.61f,.45f},ahead,2,1.25f);
        CHECK(l.what==Said::Started && l.event==ownsound::id('e',ownsound::Click) && l.way.x<-.3f && l.gain==1);
        CHECK(r.what==Said::Started && r.event==ownsound::id('e',ownsound::Click+1) && r.way.x>.3f && r.gain==1.25f);
        CHECK(posted.size()==2 && posted[0].object!=posted[1].object && stopped.empty());
        const auto again=p.click(2'000'060*ms,0,{-.38f,.53f,.37f},ahead,1);
        CHECK(again.playing && stopped.size()==1 && stopped[0].first==l.playing);
        CHECK(p.click(2'000'070*ms,0,{-.38f,.53f,.37f},ahead,0).what==Said::Silent && p.click(2'000'070*ms,2,{},ahead,1).what==Said::Silent && posted.size()==3);
        over.insert(again.playing);over.insert(r.playing);
        CHECK(p.frame(2'000'200*ms,true,ahead).what==Said::Ended);
        refuse=true;
        CHECK(p.click(2'000'300*ms,1,{.3f,.5f,.4f},ahead,1).lost);
        refuse=false;
        placed=false;
        CHECK(p.click(2'000'300*ms,1,{.3f,.5f,.4f},ahead,1).what==Said::NoPlace);
        placed=true;
        p.frame(2'000'400*ms,true,ahead);work();p.frame(2'000'401*ms,true,ahead);
        posted.clear();stopped.clear();
    }
    // The engine does not know the number: said, and with the game's own number the next one is heard.
    refuse=true;
    CHECK(p.crack(cue(0,Mode::Surge,3'000'000*ms),ahead,spark::kFirst,true).lost && p.fall(1,ahead,true).lost);
    refuse=false;
    s=p.crack(cue(0,Mode::Surge,3'000'001*ms),ahead,spark::kFirst,false);
    CHECK(s.what==Said::Started && !s.lost && s.event==spark::kSounds[size_t(spark::kFirst-1)].event);
    // Out of sight: what would go on is stopped, once.
    p.hush();
    s=p.crack(cue(0,Mode::Surge,3'005'000*ms),ahead,spark::kFirst,false);
    stopped.clear();
    p.hush();p.hush();
    CHECK(s.playing && stopped.size()==1 && stopped[0].first==s.playing);
    // So is a recording of the table, which would end by itself, and the clunk.
    stopped.clear();
    s=p.crack(cue(0,Mode::Surge,3'010'000*ms),ahead,spark::kFirst,true);
    const auto clunk=p.fall(3'010'000*ms,ahead,true);
    CHECK(s.what==Said::Started && clunk.what==Said::Started);
    p.hush();p.hush();
    CHECK(stopped.size()==2 && stopped[0].first==s.playing && stopped[1].first==clunk.playing);
    stopped.clear();

    // Sounds that go on until they are stopped: the engine is told of their end with their start, once. No picture has to come for it.
    for(int c=1;c<=int(spark::kSounds.size());++c){
        const auto& k=spark::kSounds[size_t(c-1)];
        if(!k.cutMs) continue;
        stopped.clear();
        s=p.crack(cue(0,Mode::Surge,9'000'000*ms),ahead,c);
        p.frame((9'000'000+k.cutMs-1)*ms,true,ahead);
        CHECK(stopped.size()==1 && stopped[0].first==s.playing && stopped[0].second==k.cutMs && k.cutMs<2000);
        p.frame((9'000'000+k.cutMs+1)*ms,true,ahead);p.frame((9'000'000+k.cutMs+12)*ms,true,ahead);
        CHECK(stopped.size()==1);
    }
    std::cout<<"PASS spark sound: first crack, place in flight, head, levels, ends, falling switches\n";
}
