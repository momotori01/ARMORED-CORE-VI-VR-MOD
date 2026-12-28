// No second eye while a mission's world is taken down: the rule, the ends of missions as they were recorded on 2026-12-24 and 25, and the way to the
// step that runs the map. "world_ends_test --before" leaves the step out, as 42k to 42n did: it must fail, with the right eyes that were drawn then.
#include "world_ends.hpp"
#include <cstdio>
#include <cstring>
#include <map>
#include <vector>
static int bad=0;
#define CHECK(x) do{ if(!(x)){ std::printf("line %d: %s\n",__LINE__,#x); ++bad; } }while(0)
using namespace ac6;
using worldends::leaves;
using worldends::Map;

// One frame at the end of a mission. ms: its length. there: the player's AC is there at its present. seat: the seat's picture is still shown.
// down: the map's step was at its end when the right eye was about to be drawn.
struct Frame { float ms; bool there,seat,down; };
// before: second eyes drawn without the AC and no guard at all, as recorded. early: second eyes drawn with the AC while the map's step was at its end already.
struct End { const char* name; std::vector<Frame> frames; int before,early; };
enum class Guard { none, player, step };   // 42j and older, 42k to 42n, now
struct Drawn { int without{},down{},both{}; };

// What the replay does (replay_stereo.cpp): a frame of more than 60 ms has lost its fence signals to the watchdog and is left out.
// held: the game's fence signals are kept for a second eye, decided at the present before (ReplayStereoOnPresent).
static Drawn drawn(const End& e,Guard guard){
    Drawn n;
    bool there=e.frames[0].there,held=there;
    for(const auto& f:e.frames){
        const bool loading=!there;   // read after the present before this one
        const bool ends=guard!=Guard::none && leaves(false,true,loading,f.there,guard==Guard::step && f.down);
        if(held && f.seat && !ends && f.ms<=60){++n.both; n.without+=!f.there; n.down+=f.there && f.down;}
        held=f.seat && !ends;
        there=f.there;
    }
    return n;
}

// The game's memory: only what was put there can be read.
struct Fake final : mem::Memory {
    std::map<uintptr_t,uint8_t> bytes;
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        for(size_t i=0;i<n;++i){const auto b=bytes.find(a+i); if(b==bytes.end()) return false; static_cast<uint8_t*>(out)[i]=b->second;}
        return true;
    }
    bool write(uintptr_t,const void*,size_t) const noexcept override { std::puts("a write"); ++bad; return false; }
    uintptr_t base() const noexcept override { return 0x140000000; }
    template<class T> void set(uintptr_t a,T v){ uint8_t b[sizeof(T)]; std::memcpy(b,&v,sizeof(T)); for(size_t i=0;i<sizeof(T);++i) bytes[a+i]=b[i]; }
    void drop(uintptr_t a,size_t n){ for(size_t i=0;i<n;++i) bytes.erase(a+i); }
};
constexpr uintptr_t kSteps=0x7FF46EA00000,kMap=kSteps+0x90000;   // the steps on the way, 64 KB apart, and the map's
static uintptr_t at(size_t i){ return kSteps+i*0x10000; }
static void state(Fake& m,uintptr_t step,int now,int next){ m.set<uint64_t>(step,m.base()+worldends::kMapTable); m.set<int32_t>(step+0x48,now); m.set<int32_t>(step+0x4C,next); }
static Fake game(int now,int next){
    Fake m;
    m.set<uint64_t>(m.base()+worldends::kMain,at(0));
    const size_t n=std::size(worldends::kWay);
    for(size_t i=0;i<n;++i){
        m.set<uint64_t>(at(i),m.base()+worldends::kWay[i].table);
        m.set<uint64_t>(at(i)+worldends::kWay[i].next,i+1<n?at(i+1):kMap);
    }
    state(m,kMap,now,next);
    return m;
}

int main(int argc,char** argv){
    const Guard now=argc>1 && !std::strcmp(argv[1],"--before")?Guard::player:Guard::step;
    // The rule.
    static_assert(!leaves(false,true,false,true,false));    // a mission, the AC test, the garage with its AC
    static_assert(leaves(false,true,true,true,false));      // it was gone at the last present: the world it is in now is not up yet
    static_assert(leaves(false,true,false,false,false));    // it went in this very frame
    static_assert(leaves(false,true,true,false,false));
    static_assert(leaves(false,true,false,true,true));      // it is still there, and the game has begun to take the map apart
    static_assert(!leaves(false,false,true,false,true));    // memory that cannot be read (another version, AC6VR_SCENE=0): as before
    static_assert(!leaves(false,false,false,false,false));
    static_assert(!leaves(true,true,true,false,true));      // the garage's own test pictures have no AC under control
    // The last frames as the test headset had them (docs/performance.md); the seat's picture stays for some after. The last one is made up.
    // The step's state was not recorded frame by frame: it is put where the fog's volumes were made anew, which the taking down does.
    const std::vector<End> ends{
        {"2030, lost, 05:45 (the card stopped)",{{39,1,1,1},{47,1,1,1},{97,0,1,1},{58.3f,0,1,1}},1,2},
        {"2030, lost, 05:49 (the card stopped)",{{41,1,1,1},{49,1,1,1},{105,0,1,1},{59.6f,0,1,1}},1,2},
        {"2030, lost, 05:41 (came through)",{{42,1,1,1},{50,1,1,1},{89,0,1,1},{59,0,1,1},{40,0,1,1},{46,0,1,1},{40,0,0,1}},3,2},
        {"2030, alive, 07:03",{{50,1,1,1},{42,1,1,1},{83,0,1,1},{70,0,1,1},{40,0,1,1},{44,0,1,1},{37,0,0,1}},2,2},
        {"9100, the AC test",{{42,1,1,1},{38,1,1,1},{53,0,1,1},{41,0,1,1},{37,0,1,1},{40,0,1,1},{40,0,0,1}},4,2},
        // 12-25 06:50, 42n: the guard that asked for the AC was at work from the fifth frame on. The right eye of the fourth did not come back.
        {"2100, closed, 06:50 (the card stopped)",{{13.3f,1,1,0},{44,1,1,1},{47,1,1,1},{41,1,1,1},{76,0,1,1},{64,0,1,1},{38,0,1,1},{38,0,0,1}},1,3},
        {"a faster PC: every frame under 60 ms",{{20,1,1,1},{25,1,1,1},{50,0,1,1},{35,0,1,1},{20,0,1,1},{20,0,1,1},{20,0,0,1}},4,2},
    };
    for(const auto& e:ends){
        const auto none=drawn(e,Guard::none),player=drawn(e,Guard::player),n=drawn(e,now);
        std::printf("%-40s right eyes while the world went: without the AC %d, 42k %d, now %d; with it %d, 42k %d, now %d; in play %d\n",
                    e.name,none.without,player.without,n.without,none.down,player.down,n.down,n.both-n.down-n.without);
        CHECK(none.without==e.before);
        CHECK(player.without==0 && player.down==e.early);   // what the older guard let through
        CHECK(n.without==0);
        CHECK(n.down==0);
        int play=0;
        for(const auto& f:e.frames) play+=!f.down;
        CHECK(n.both-n.down-n.without==play);               // the frames in play keep both eyes
    }
    // A sortie: no AC, then there it is. Two frames with it are left out (the reading and the held signals are a present old), then both eyes.
    const auto sortie=drawn({"sortie",{{14,0,1,0},{14,0,1,0},{14,1,1,0},{14,1,1,0},{14,1,1,0},{14,1,1,0}},0,0},now);
    CHECK(sortie.without==0 && sortie.both==2);

    // The map's step. Which states mean what.
    for(int s=0;s<=17;++s){
        CHECK(worldends::judge(s,s)==Map::lives);
        CHECK(worldends::judge(s,s<17?s+1:17)==Map::lives);
        CHECK(worldends::judge(s,18)==Map::goes);
    }
    CHECK(worldends::judge(18,18)==Map::goes && worldends::judge(18,19)==Map::goes && worldends::judge(19,19)==Map::goes && worldends::judge(19,-1)==Map::goes);
    CHECK(worldends::judge(-1,-1)==Map::none);
    for(const int s:{-2,20,21,99,0x7FFFFFFF,-0x7FFFFFFF}) CHECK(worldends::judge(s,s)==Map::unknown && worldends::judge(17,s)==Map::unknown && worldends::judge(s,17)==Map::unknown);
    CHECK(worldends::judge(17,-1)==Map::unknown && worldends::judge(-1,17)==Map::unknown);
    // A whole mission: up, in play, the end, and the next one. The step is freed in between.
    {
        auto m=game(0,0);
        worldends::Watch w;
        for(int s=0;s<=17;++s){ state(m,kMap,s,s); CHECK(!w.ask(m)); }
        for(int i=0;i<1000;++i) CHECK(!w.ask(m));
        state(m,kMap,17,18); CHECK(w.ask(m)); CHECK(w.last.now==17 && w.last.next==18);
        state(m,kMap,18,18); CHECK(w.ask(m));
        state(m,kMap,19,19); CHECK(w.ask(m));
        state(m,kMap,-1,-1); CHECK(w.ask(m) && w.down());               // finished, and still in its place
        m.set<uint64_t>(at(4)+0xE0,0); CHECK(w.ask(m));                 // no map at all
        const auto next=kMap+0x10000;                                   // and the next one, elsewhere
        m.set<uint64_t>(at(4)+0xE0,next); state(m,next,0,0); CHECK(!w.ask(m) && !w.down());
        state(m,next,17,17); CHECK(!w.ask(m));
    }
    // No map, or a finished one, without its end having been seen: nothing is held back.
    { auto m=game(-1,-1); worldends::Watch w; CHECK(!w.ask(m)); m.set<uint64_t>(at(4)+0xE0,0); CHECK(!w.ask(m)); }
    // Anything on the way that is not what it should be: as before, whatever the number says, and also in the middle of an end.
    for(size_t i=0;i<=std::size(worldends::kWay);++i){
        const auto step=i<std::size(worldends::kWay)?at(i):kMap;
        const auto from=i?at(i-1)+worldends::kWay[i-1].next:uintptr_t{0x140000000}+worldends::kMain;
        for(int how=0;how<5;++how){
            auto m=game(18,18);
            worldends::Watch w;
            CHECK(w.ask(m));
            if(how==0) m.set<uint64_t>(step,m.base()+0x3A5CFA8);       // another class
            if(how==1) m.drop(step,8);                                 // freed
            if(how==2) m.set<uint64_t>(from,step+4);                   // not a pointer
            if(how==3) m.drop(from,8);
            if(how==4){ if(i==std::size(worldends::kWay)) m.drop(step+0x48,8); else m.set<uint64_t>(from,0); }
            CHECK(!w.ask(m));
            CHECK(w.last.map==Map::unknown);
        }
    }
    if(bad){std::printf("FAILED %d\n",bad);return 1;}
    std::puts("world ends: ok");
    return 0;
}
