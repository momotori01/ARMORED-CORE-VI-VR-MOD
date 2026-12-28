// CPU only. A synthetic address space with a near dither table laid out as AC6 1.09 lays it out: 46 rows, the numbers our
// own. No game, hook, window or GPU.
#include "ac6_fades.hpp"
#include <cstdio>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

using namespace ac6;
using parts::Step;
using parts::WorldFades;
using Row=WorldFades::Row;
#define REQUIRE(x) do {if(!(x)) throw std::runtime_error(std::to_string(__LINE__)+" " #x);}while(false)

namespace {
// Numbers of our own, of the kinds the game's table has: rows for near things, rows that begin beyond 60 m, one that is
// whole from 1 m as it is, and a long tail of rows that are alike. In the order of their ids.
std::vector<Row> invented(){
    std::vector<Row> r{{4,3.f,6.f,12.f,32.f,0.f},{6,2.f,8.f,14.f,24.f,0.f}};
    for(uint32_t i=0;i<13;++i) r.push_back({20+i,300.f+40*i,400.f+40*i,500.f+40*i,600.f+40*i,.5f});
    for(const Row& x:{Row{40,8.f,16.f,32.f,48.f,.5f},Row{70,1.f,1.5f,2.f,2.5f,.5f},Row{71,1.f,2.5f,4.f,5.f,.5f},
                      Row{72,4.f,8.f,13.f,21.f,0.f},Row{73,8.f,12.f,22.f,28.f,0.f},Row{74,1.f,1.02f,1.04f,1.06f,.5f},
                      Row{75,1.f,1.15f,1.25f,1.35f,.5f},Row{77,1.f,1.f,1.f,1.f,0.f}}) r.push_back(x);
    for(uint32_t i=0;i<23;++i) r.push_back({900+i,1.f,1.2f,1.4f,1.6f,0.f});
    return r;
}
const std::vector<Row> stock=invented();
struct Fake final:mem::Memory {
    mutable std::map<uintptr_t,std::vector<unsigned char>> blocks;
    mutable unsigned reads=0,writes=0;
    uintptr_t image=0x140000000ull,next=0x7ff4f0000000ull;
    bool refuse=false;
    std::function<void()> after; // every write
    unsigned char* at(uintptr_t a,size_t n) const {
        auto it=blocks.upper_bound(a);
        if(it==blocks.begin()) return nullptr;
        --it;
        return a+n<=it->first+it->second.size()?it->second.data()+(a-it->first):nullptr;
    }
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        ++reads;
        const auto* from=at(a,n);
        if(from) std::memcpy(out,from,n);
        return from!=nullptr;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        auto* to=refuse?nullptr:at(a,n);
        if(!to) return false;
        std::memcpy(to,in,n);
        ++writes;
        if(after) after();
        return true;
    }
    uintptr_t base() const noexcept override {return image;}
    uintptr_t alloc(size_t n){
        const auto a=next;
        blocks[a].assign(n,0);
        next+=(n+0x1fff)&~size_t(0xfff);
        return a;
    }
    template<class T> void set(uintptr_t a,const T& v){
        auto* to=at(a,sizeof(T));
        REQUIRE(to);
        std::memcpy(to,&v,sizeof(T));
    }
};
struct World {
    Fake f;
    WorldFades fades;
    uintptr_t owner{},owner2{},manager{},begin{};
    size_t size=stock.size();
    World(){
        for(const auto& s:mem::kSignatures){
            f.blocks[f.image+s.rva].assign(16,0);
            for(uint8_t i=0;i<s.size;++i) f.set(f.image+s.rva+i,s.bytes[i]);
        }
        f.blocks[f.image+mem::rva::ChrCtrlVtable].assign(0x100,0);
        f.set<uint64_t>(f.image+mem::rva::ChrCtrlVtable+mem::off::Ctrl_VtPostModules,f.image+mem::rva::ChrCtrlPostModules);
        f.blocks[f.image+WorldFades::kOwner].assign(8,0);
        f.blocks[f.image+WorldFades::kOwner2].assign(8,0);
        owner=f.alloc(0x100);owner2=f.alloc(0xE000);manager=f.alloc(0x1100);
        f.set<uint64_t>(f.image+WorldFades::kOwner,owner);
        f.set<uint64_t>(f.image+WorldFades::kOwner2,owner2);
        f.set<uint64_t>(owner+WorldFades::kManager,manager);
        f.set<uint64_t>(owner2+WorldFades::kManager2,manager);
        build(stock);
    }
    void build(const std::vector<Row>& rows){
        begin=f.alloc(rows.size()*sizeof(Row));
        size=rows.size();
        for(size_t i=0;i<size;++i) f.set(begin+i*sizeof(Row),rows[i]);
        f.set<uint64_t>(manager+WorldFades::kBegin,begin);
        f.set<uint64_t>(manager+WorldFades::kBegin+8,begin+size*sizeof(Row));
    }
    std::vector<Row> rows() const {return rowsAt(begin,size);}
    std::vector<Row> rowsAt(uintptr_t a,size_t n) const {
        std::vector<Row> out(n);
        REQUIRE(f.read(a,out.data(),n*sizeof(Row)));
        return out;
    }
    Row& row(uint32_t id){
        for(size_t i=0;i<size;++i)
            if(auto* r=reinterpret_cast<Row*>(f.at(begin+i*sizeof(Row),sizeof(Row)));r->id==id) return *r;
        throw std::runtime_error("no such row");
    }
};
bool equal(const std::vector<Row>& a,const std::vector<Row>& b){
    return a.size()==b.size() && !std::memcmp(a.data(),b.data(),a.size()*sizeof(Row));
}
constexpr unsigned kChanged=32; // of the 46: not the 13 far ones, and not 77, which is whole from 1 m as it is

void changesOnlyTheNearRowsAndGivesThemBack(){
    World w;
    REQUIRE(w.fades.apply(w.f,false)==Step::idle && !w.f.reads);
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden);
    REQUIRE(w.fades.held()==kChanged && w.f.writes==2*kChanged);
    const auto now=w.rows();
    unsigned same=0;
    for(size_t i=0;i<now.size();++i){
        const auto &a=stock[i],&b=now[i];
        REQUIRE(a.id==b.id && a.a0==b.a0 && a.a1==b.a1 && a.x==b.x);
        if(a.near1<=1 || a.near1>60){REQUIRE(a.near0==b.near0 && a.near1==b.near1);++same;}
        else REQUIRE(b.near0==WorldFades::kGone && b.near1==WorldFades::kWhole);
    }
    REQUIRE(same==stock.size()-kChanged);
    w.f.writes=0;
    for(int i=0;i<5;++i) REQUIRE(w.fades.apply(w.f,true)==Step::held);
    REQUIRE(!w.f.writes);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored);
    REQUIRE(equal(w.rows(),stock) && !w.fades.holding());
    w.f.reads=0;
    REQUIRE(w.fades.apply(w.f,false)==Step::idle && !w.f.reads);
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden && w.fades.apply(w.f,false)==Step::restored && equal(w.rows(),stock));
}
void followsWhatTheGameSets(){
    World w;
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden);
    w.row(72).near0=11;w.row(72).near1=12; // both numbers of a row
    REQUIRE(w.fades.apply(w.f,true)==Step::reasserted);
    REQUIRE(w.row(72).near0==WorldFades::kGone && w.row(72).near1==WorldFades::kWhole);
    w.row(6).near1=30;                       // one of them: the other is still ours, and never becomes "the game's"
    REQUIRE(w.fades.apply(w.f,true)==Step::reasserted);
    w.row(70).near0=.1f;w.row(70).near1=.2f; // whole soon enough by itself now
    REQUIRE(w.fades.apply(w.f,true)==Step::held && w.row(70).near1==.2f);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored);
    REQUIRE(w.row(72).near0==11 && w.row(72).near1==12 && w.row(6).near0==14 && w.row(6).near1==30);
    REQUIRE(w.row(70).near0==.1f && w.row(70).near1==.2f && w.row(73).near0==22 && w.row(73).near1==28);
}
void takesUpATableBuiltAnew(){
    World w;
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden);
    // Freed and built anew from the game's own data, shorter: the old memory is never written.
    const auto old=w.begin;
    const auto was=w.rowsAt(old,stock.size());
    std::vector<Row> fewer(stock.begin(),stock.begin()+20);
    w.build(fewer);
    REQUIRE(w.fades.apply(w.f,true)==Step::reasserted);
    REQUIRE(w.fades.apply(w.f,true)==Step::held);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored);
    REQUIRE(equal(w.rows(),fewer) && equal(w.rowsAt(old,stock.size()),was));
    // Moved as it is, with our numbers in it: still ours, and the game's numbers are not forgotten.
    World v;
    REQUIRE(v.fades.apply(v.f,true)==Step::hidden);
    auto moved=v.rows();
    moved.push_back({2000,1,2,3,4,0});
    v.build(moved);
    REQUIRE(v.fades.apply(v.f,true)==Step::reasserted && v.fades.held()==kChanged+1);
    REQUIRE(v.fades.apply(v.f,false)==Step::restored);
    auto all=stock;
    all.push_back({2000,1,2,3,4,0});
    REQUIRE(equal(v.rows(),all));
    // Built anew while the view leaves the seat: the game's own numbers stay.
    World u;
    REQUIRE(u.fades.apply(u.f,true)==Step::hidden);
    u.build(stock);
    u.f.writes=0;
    REQUIRE(u.fades.apply(u.f,false)==Step::restored && !u.f.writes && equal(u.rows(),stock));
}
void doubtMeansNoWrite(){
    const auto broken=[](auto&& harm){
        World w;
        harm(w);
        const auto was=w.rows();
        REQUIRE(w.fades.apply(w.f,true)==Step::unresolved && !w.f.writes && equal(w.rows(),was));
    };
    broken([](World& w){w.f.set<uint64_t>(w.f.image+WorldFades::kOwner,0);});
    broken([](World& w){w.f.set<uint64_t>(w.owner+WorldFades::kManager,0);});
    broken([](World& w){w.f.set<uint64_t>(w.owner2+WorldFades::kManager2,w.owner);});
    broken([](World& w){w.f.set<uint64_t>(w.manager+WorldFades::kBegin,w.begin+2);});
    broken([](World& w){w.f.set<uint64_t>(w.manager+WorldFades::kBegin+8,w.begin+46*sizeof(Row)+4);});
    broken([](World& w){w.f.set<uint64_t>(w.manager+WorldFades::kBegin+8,w.begin);});
    broken([](World& w){w.f.set<uint64_t>(w.manager+WorldFades::kBegin+8,w.begin+97*sizeof(Row));});
    broken([](World& w){w.row(6).id=4;});
    broken([](World& w){w.row(922).id=0x10000;});
    broken([](World& w){w.row(40).near0=51;});
    broken([](World& w){w.row(40).a1=-1;});
    broken([](World& w){w.row(40).x=1.5f;});
    broken([](World& w){const uint32_t nan=0x7fc00000;std::memcpy(&w.row(40).near1,&nan,4);});
    // Unreadable for a while: kept, and given back as soon as it can be read again.
    World w;
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden);
    w.f.set<uint64_t>(w.owner+WorldFades::kManager,0);
    REQUIRE(w.fades.apply(w.f,false)==Step::unresolved && w.fades.holding());
    w.f.set<uint64_t>(w.owner+WorldFades::kManager,w.manager);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored && equal(w.rows(),stock));
}
void obeysTheSwitchLingersAndSurvivesFailedWrites(){
    World w;
    w.fades.allow(false);
    REQUIRE(w.fades.apply(w.f,true)==Step::idle && !w.f.reads);
    w.fades.allow(true);
    w.fades.linger(2);
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden);
    REQUIRE(w.fades.apply(w.f,false)==Step::held && w.fades.apply(w.f,false)==Step::held);
    REQUIRE(w.fades.apply(w.f,true)==Step::held);
    REQUIRE(w.fades.apply(w.f,false)==Step::held);
    w.fades.allow(false); // turned off: at once
    REQUIRE(w.fades.apply(w.f,true)==Step::restored && equal(w.rows(),stock));
    World v;
    v.f.refuse=true;
    REQUIRE(v.fades.apply(v.f,true)==Step::refused && equal(v.rows(),stock));
    v.f.refuse=false;
    REQUIRE(v.fades.apply(v.f,true)==Step::reasserted && v.fades.apply(v.f,false)==Step::restored && equal(v.rows(),stock));
    World other;
    other.f.set<uint8_t>(other.f.image+mem::kSignatures[0].rva,uint8_t(mem::kSignatures[0].bytes[0]^0xFF));
    REQUIRE(other.fades.apply(other.f,true)==Step::unsupported && !other.f.writes);
}
// A row of our own (arm_clear.hpp): the distance goes up and down with every frame, nothing is left below it, and the game gets all of it back.
void oneRowOfOurOwn(){
    World w;
    const auto row=[&](uint32_t id)->Row& {return w.row(id);};
    const auto wanted=[&](float a,float b){return row(74).near0==a && row(74).near1==b;};
    // Of the others nothing changes by it, and of row 74 a0 and a1 never do; near0 never stands above near1, whatever was written last.
    const auto rest=[&]{
        const auto now=w.rows();
        for(size_t i=0;i<now.size();++i){
            REQUIRE(now[i].near0<=now[i].near1 && now[i].a0==stock[i].a0 && now[i].a1==stock[i].a1);
            if(now[i].id==74) continue;
            REQUIRE(now[i].x==stock[i].x);
            if(stock[i].near1>1 && stock[i].near1<=60) REQUIRE(now[i].near0==WorldFades::kGone && now[i].near1==WorldFades::kWhole);
        }
    };
    // Another thread may draw between two writes: not even then does it stand the wrong way round.
    bool crossed=false;
    w.f.after=[&]{crossed|=row(74).near0>row(74).near1;};
    w.fades.own(74,2.f,2.2f);
    REQUIRE(w.fades.apply(w.f,false)==Step::idle && equal(w.rows(),stock)); // the ordinary camera: not a thing
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden && wanted(WorldFades::kGone,WorldFades::kWhole) && row(74).x==.5f);
    w.f.writes=0;
    REQUIRE(w.fades.apply(w.f,true)==Step::held && wanted(2.f,2.2f) && row(74).x==0 && w.f.writes==3);
    rest();
    REQUIRE(w.fades.apply(w.f,true)==Step::held && w.f.writes==3);           // the same distance: no write
    for(const auto [a,b]:{std::pair{3.4f,3.6f},{2.1f,2.3f},{.2f,.4f},{2.25f,2.45f},{2.2f,2.4f}}){
        w.f.writes=0;
        w.fades.own(74,a,b);
        REQUIRE(w.fades.apply(w.f,true)==Step::held && wanted(a,b) && row(74).x==0 && w.f.writes==2);
        rest();
    }
    // Over: the row is with the others again, with what is left between as the game has it.
    w.fades.own(74);
    REQUIRE(w.fades.apply(w.f,true)==Step::held && wanted(WorldFades::kGone,WorldFades::kWhole) && row(74).x==.5f);
    rest();
    REQUIRE(w.fades.apply(w.f,false)==Step::restored && equal(w.rows(),stock));
    // The seat is left in the middle of it.
    w.fades.own(74,3.4f,3.6f);
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden && w.fades.apply(w.f,true)==Step::held && wanted(3.4f,3.6f));
    REQUIRE(w.fades.apply(w.f,false)==Step::restored && equal(w.rows(),stock) && !w.fades.holding());
    // Another row instead: the first one goes back to the others.
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden && w.fades.apply(w.f,true)==Step::held && wanted(3.4f,3.6f));
    w.fades.own(75,3.f,3.2f);
    REQUIRE(w.fades.apply(w.f,true)==Step::held && wanted(WorldFades::kGone,WorldFades::kWhole) && row(74).x==.5f && row(75).near0==3.f && row(75).x==0);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored && equal(w.rows(),stock) && !crossed);
    w.f.after={};
    // The game sets the row again meanwhile: that is what it gets back, and the distance is there again a frame later.
    w.fades.own(74,3.4f,3.6f);
    REQUIRE(w.fades.apply(w.f,true)==Step::hidden && w.fades.apply(w.f,true)==Step::held);
    row(74).near0=1.3f;row(74).near1=1.7f;row(74).x=.25f;
    REQUIRE(w.fades.apply(w.f,true)==Step::reasserted && row(74).near1==WorldFades::kWhole);
    REQUIRE(w.fades.apply(w.f,true)==Step::held && wanted(3.4f,3.6f) && row(74).x==0);
    REQUIRE(w.fades.apply(w.f,false)==Step::restored && wanted(1.3f,1.7f) && row(74).x==.25f);
    // One of its numbers only.
    World v;
    v.fades.own(74,3.4f,3.6f);
    REQUIRE(v.fades.apply(v.f,true)==Step::hidden && v.fades.apply(v.f,true)==Step::held);
    v.row(74).near1=5.f;
    REQUIRE(v.fades.apply(v.f,true)==Step::reasserted && v.row(74).near0<=v.row(74).near1);
    REQUIRE(v.fades.apply(v.f,true)==Step::held && v.row(74).near0==3.4f && v.row(74).near1==3.6f);
    REQUIRE(v.fades.apply(v.f,false)==Step::restored && v.row(74).near0==1.04f && v.row(74).near1==5.f && v.row(74).x==.5f);
    World t;
    t.fades.own(74,3.4f,3.6f);
    REQUIRE(t.fades.apply(t.f,true)==Step::hidden && t.fades.apply(t.f,true)==Step::held);
    t.row(74).near0=.9f;
    REQUIRE(t.fades.apply(t.f,true)==Step::reasserted && t.fades.apply(t.f,true)==Step::held && t.row(74).near0==3.4f && t.row(74).near1==3.6f);
    REQUIRE(t.fades.apply(t.f,false)==Step::restored && t.row(74).near0==.9f && t.row(74).near1==1.06f);
    // Numbers that are none: as without.
    for(const auto [a,b]:{std::pair{3.f,2.f},{-1.f,2.f},{0.f,0.f},{2.f,61.f}}){
        World u;
        u.fades.own(74,a,b);
        REQUIRE(u.fades.apply(u.f,true)==Step::hidden && u.fades.apply(u.f,true)==Step::held && u.row(74).near0==WorldFades::kGone && u.row(74).x==.5f);
    }
    // A write that fails: said, and taken up again.
    World s;
    REQUIRE(s.fades.apply(s.f,true)==Step::hidden);
    s.fades.own(74,3.4f,3.6f);
    s.f.refuse=true;
    REQUIRE(s.fades.apply(s.f,true)!=Step::hidden && s.row(74).near1==WorldFades::kWhole);
    s.f.refuse=false;
    REQUIRE(s.fades.apply(s.f,true)==Step::held && s.row(74).near0==3.4f && s.row(74).near1==3.6f && s.row(74).x==0);
    REQUIRE(s.fades.apply(s.f,false)==Step::restored && equal(s.rows(),stock));
}

} // namespace
int main() try {
    changesOnlyTheNearRowsAndGivesThemBack();    oneRowOfOurOwn();
    followsWhatTheGameSets();
    takesUpATableBuiltAnew();
    doubtMeansNoWrite();
    obeysTheSwitchLingersAndSurvivesFailedWrites();
    std::puts("core_fades ok");
    return 0;
} catch(const std::exception& e){
    std::fprintf(stderr,"core_fades FAILED: %s\n",e.what());
    return 1;
}
