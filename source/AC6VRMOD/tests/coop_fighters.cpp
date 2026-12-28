// How many pilots can fight (coop_fighters.hpp), on two to four pretended PCs. Packets get lost, come twice, late and in
// another order. No Steam, no game.
#include "coop_fighters.hpp"
#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>
#undef CHECK
#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"fighters line %d: %s\n",__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6::coopfighters;
constexpr int32_t kMission=7970,kOther=7980;
struct Net {
    struct Pc { Here is; Fighters part; bool line=true,there=true; };
    struct Flying { uint64_t at; size_t to; uint64_t from; std::array<uint8_t,Fighters::kSize> b; };
    std::vector<Pc> pc;
    std::vector<Flying> air;
    std::mt19937 dice{7};
    unsigned lost=0,sent=0;            // lost: percent. Then every fifth comes twice and each takes 20 to 180 ms.
    uint64_t ms=1000;
    explicit Net(size_t n,unsigned lose=0):pc(n),lost(lose){for(size_t i=0;i<n;++i) pc[i].is={kMission,1,false,false,i==0};}
    void run(uint64_t t){
        for(const auto end=ms+t;ms<end;){
            ms+=11;
            for(size_t i=0;i<air.size();) if(air[i].at<=ms){
                const auto f=air[i];air.erase(air.begin()+ptrdiff_t(i));
                CHECK(pc[f.to].part.hear(f.from,f.from==100,f.b));
            }else ++i;
            for(size_t i=0;i<pc.size();++i){
                std::vector<uint64_t> others;for(size_t k=0;k<pc.size();++k) if(k!=i && pc[k].there) others.push_back(100+k);
                pc[i].part.step(pc[i].is,others,ms);
                if(const auto b=pc[i].part.packet()) for(const auto id:others){
                    ++sent;const auto k=size_t(id-100);
                    if(!pc[i].line || !pc[k].line || dice()%100<lost) continue;
                    const auto way=[&]{return lost?20+dice()%160:20;};
                    air.push_back({ms+way(),k,100+i,*b});
                    if(lost && dice()%5==0) air.push_back({ms+way(),k,100+i,*b});
                }
            }
        }
    }
    bool all(unsigned n) const {for(const auto& p:pc) if(p.line && p.part.total()!=n) return false;return true;}
    void play(){for(auto& p:pc) p.is.plays=true;}
};

void sortie(size_t n,unsigned lost){
    Net t(n,lost);const uint64_t soon=lost?2500:120;
    // They come into the mission one after the other.
    t.run(1000);CHECK(t.all(0));
    for(size_t i=0;i<n;++i){t.pc[i].is.plays=true;t.run(soon);CHECK(t.all(unsigned(i+1)));}
    // A film, or the menu: nobody is out.
    for(auto& p:t.pc) p.is.plays=false;t.run(8000);CHECK(t.all(unsigned(n)));t.play();
    // Shot down, and up again: not before the pilot has the controls.
    for(size_t i=0;i<n;++i){
        t.pc[i].is.down=true;t.run(11);CHECK(!t.pc[i].part.fights());t.run(soon);CHECK(t.all(unsigned(n-1)));
        t.run(12000);CHECK(t.all(unsigned(n-1)));
        t.pc[i].is.plays=false;t.pc[i].is.down=false;t.run(3000);CHECK(t.all(unsigned(n-1)));
        t.pc[i].is.plays=true;t.run(soon);CHECK(t.all(unsigned(n)));
    }
    // The host down first, then the others one by one: the host counts on. All down is 0 here and 1 for the enemies.
    for(size_t i=0;i<n;++i){t.pc[i].is.down=true;t.run(soon);CHECK(t.all(unsigned(n-1-i)));}
    CHECK(shown(unsigned(n),unsigned(n),t.pc[0].part.total())==1);
    for(size_t i=n;i--;){t.pc[i].is.down=false;t.run(soon);CHECK(t.all(unsigned(n-i)));}
    // One begins again at a checkpoint: out while it loads.
    auto& last=t.pc[n-1].is;last.plays=false;++last.load;t.run(soon);CHECK(t.all(unsigned(n-1)));t.run(9000);CHECK(t.all(unsigned(n-1)));
    last.plays=true;t.run(soon);CHECK(t.all(unsigned(n)));
    // One goes home, and one is in another mission: they are not here.
    last.plays=false;last.mission=0;++last.load;t.run(soon);
    for(size_t i=0;i+1<n;++i) CHECK(t.pc[i].part.total()==n-1);CHECK(!t.pc[n-1].part.total());
    last={kOther,last.load+1,true,false,false};t.run(soon);CHECK(t.pc[n-1].part.total()==1);
    for(size_t i=0;i+1<n;++i) CHECK(t.pc[i].part.total()==n-1);
}
void lines(){
    // A line breaks: out after five seconds, and in again with the first packet.
    Net t(3);t.play();t.run(1000);CHECK(t.all(3));
    t.pc[2].line=false;t.run(4000);CHECK(t.all(3));t.run(2000);CHECK(t.all(2) && t.pc[2].part.total()==1);
    t.pc[2].line=true;t.run(700);CHECK(t.all(3));
    // The host's breaks: the other two count by themselves and agree. Back: the host's number again.
    t.pc[0].line=false;t.run(6000);CHECK(t.all(2) && t.pc[0].part.total()==1);
    t.pc[1].is.down=true;t.run(200);CHECK(t.all(1));t.pc[1].is.down=false;t.run(200);CHECK(t.all(2));
    t.pc[0].line=true;t.run(700);CHECK(t.all(3));
    // Out of the squad for good: at once, without waiting for the silence.
    t.pc[2].there=false;t.pc[2].line=false;t.run(100);CHECK(t.all(2));
}
void hostsWord(){
    // Two PCs that hear different things: the host's number counts, also while the host is down.
    Fighters guest;const std::vector<uint64_t> others{100,102};
    const auto tell=[&](uint64_t id,bool fights,uint8_t count,int32_t mission,uint32_t serial){
        std::array<uint8_t,Fighters::kSize> b{kFighters,kVersion,uint8_t(fights),count};std::memcpy(b.data()+4,&mission,4);std::memcpy(b.data()+8,&serial,4);return guest.hear(id,id==100,b);};
    const auto step=[&](uint64_t ms){guest.step({kMission,1,true,false,false},others,ms);return guest.total();};
    CHECK(step(1000)==1);
    CHECK(tell(100,false,2,kMission,1) && step(1011)==2 && tell(102,true,1,kMission,1) && step(1022)==2);
    CHECK(tell(100,true,4,kMission,2) && step(1033)==4);
    // Overtaken packets change nothing, also around the end of the numbers. In another mission the host's says nothing here.
    CHECK(tell(100,false,1,kMission,1) && step(1044)==4 && tell(100,true,3,kOther,3) && step(1055)==2);
    CHECK(tell(100,true,3,kMission,0x7FFFFFFFu) && step(1066)==3 && tell(100,true,2,kMission,0xFFFFFFF0u) && step(1077)==2 && tell(100,true,3,kMission,5) && step(1088)==3 && tell(100,true,1,kMission,0xFFFFFFF1u) && step(1099)==3);
    // Its program was started again: small numbers after a silence.
    CHECK(step(9000)==1 && tell(100,true,2,kMission,1) && step(9011)==2);
    // Not one of these.
    CHECK(!tell(100,true,5,kMission,9) && !tell(100,true,3,-1,9));
    std::array<uint8_t,Fighters::kSize> b{kFighters,kVersion,1,3};
    for(const auto& [at,value]:std::vector<std::pair<size_t,uint8_t>>{{0,0x58},{1,2},{2,2},{3,5}}){auto odd=b;odd[at]=value;CHECK(!guest.hear(100,true,odd));}
    CHECK(!guest.hear(100,true,std::span(b).first(11)) && !guest.hear(100,true,{}) && step(9022)==2);
    // Nobody else in the sortie any more.
    guest.step({kMission,1,true,false,false},std::vector<uint64_t>{},9033);CHECK(guest.total()==1);
    guest.step({0,2,false,false,false},std::vector<uint64_t>{},9044);CHECK(!guest.total());
}
void boards(){
    // crew, made for, fighting
    CHECK(!shown(0,0,0) && !shown(0,0,3));                                    // no sortie of the lobby
    for(unsigned n=0;n<=4;++n) CHECK(shown(3,1,n)==1);                        // difficulty off
    CHECK(shown(3,3,0)==1 && shown(3,3,1)==1 && shown(3,3,2)==2 && shown(3,3,3)==3 && shown(3,3,4)==3 && shown(1,1,1)==1);
    CHECK(!now());board().store(3);CHECK(now()==3);board().store(0);
}
void traffic(){
    // Two packets a second to each of the others, and four at once after a change.
    Net t(4);t.play();t.run(3000);t.sent=0;t.run(10000);CHECK(t.sent>=4*3*18 && t.sent<=4*3*21);
}
}  // namespace
int main(){
    for(size_t n=2;n<=4;++n) for(const unsigned lost:{0u,30u}) sortie(n,lost);
    lines();hostsWord();boards();traffic();
    std::puts("fighters: coming in, films, shut down and up, loads, leaving, broken lines, the host's number ok");
}
