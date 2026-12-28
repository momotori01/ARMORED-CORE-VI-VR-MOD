#pragma once
// The fake game of coop_foes_native.cpp and coop_partner_native.cpp: the creator's states and the way the
// game makes AP and stagger values are played as seen in the live runs of 2026-12-22.
#include "coop_foes_hit.hpp"
#include "coop_foes_native.hpp"
#include "coop_put_place.hpp"
#include <map>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <map>
#include <tuple>

#define CHECK(x) do{if(!(x)){std::fprintf(stderr,"%s line %d: %s\n",__FILE__,__LINE__,#x);std::exit(1);}}while(0)

namespace {
using namespace ac6;
namespace cf=coopfoes;

struct Game : mem::Memory {
    mutable std::map<uintptr_t,std::vector<uint8_t>> blocks;
    mutable unsigned writes=0;
    uintptr_t refuse=0; // a write here fails
    static constexpr uintptr_t wcm=0x7FF400000000,creator=0x7FF400100000,list=0x7FF400200000,made=0x7FF400300000,
        repo=0x7FF400400000,file=0x7FF400500000,row=0x7FF400600000,sets=0x7FF400A00000,map=0x7FF400A10000,places=0x7FF400A20000,
        limits=0x7FF400A30000,first=0x7FF410000000;
    static constexpr uint32_t mapSet=0x6A;
    unsigned count=0,placed=0,makes=0,step=0; // characters: all, of the mission, of the creator
    int32_t ofParts=0;                        // the most AP that the parts of every AC give: its base value is set to that in every update,
    uintptr_t charas=0;                       // or to what its row of CharaInitParam says (charaRows): 0x140B6AD30
    std::vector<int32_t> charaIds;
    int32_t bare=0;                           // what an AC has instead until it has its parts: in the game 10000, for some 60 ms after it is out
    std::map<uintptr_t,int> worn;             // updates since then
    // Not in the order of their numbers, as in the game: by halves none of the ACs' is found.
    void charaRows(std::vector<int32_t> ids){for(int i=0;i<100;++i) ids.push_back(9999-i);charaIds=ids;charas=params(cf::kPilotParam,ids);for(size_t i=0;i<ids.size();++i) poke<int32_t>(charas+i*0x400+cf::off::Chara_Ap,-1);}
    bool gives=false;                         // and the AP it has now goes up with its most AP
    // First the row of the number in what it wears, then, of one of the mission's, that of the number it was made with.
    int32_t mostOf(uintptr_t ac) const {
        const auto pilot=peek<uint64_t>(ac+cf::off::Ac_Pilot);
        const bool placed=uint32_t(peek<int32_t>(pilot+cf::off::Pilot_Id)-10000000)<=0x27;
        for(const auto id:{peek<int32_t>(pilot+cf::off::Pilot_Chara),placed?peek<int32_t>(ac+0x20000+cf::off::Data_Chara):-1}){
            const auto k=std::find(charaIds.begin(),charaIds.end(),id);
            if(const auto said=k==charaIds.end()?-1:peek<int32_t>(charas+(k-charaIds.begin())*0x400+cf::off::Chara_Ap);said>=0) return said;
        }
        return ofParts;
    }
    std::function<void(uintptr_t)> removing;  // a character is taken off the map
    std::vector<uintptr_t> removed;
    // One hit on an enemy by whoever has this handle, through the entry of all hits. `work` is what the game does with it.
    void hit(cf::HitWatch* watch,uintptr_t c,uint64_t who,const std::function<void()>& work){
        const auto part=c+0xB0000,by=uintptr_t(0x7FF500800000+(who&0xFFFFFF)*0x10ull);
        const auto alive=[&]{return peek<int32_t>(c+0x20000+cf::off::Data_Ap)>0;};
        const bool stood=alive();
        if(!at(part,8)) block(part,0x300);
        poke<uint64_t>(part+8,c);
        if(!at(by+cf::off::Chr_Handle,8)) block(by+cf::off::Chr_Handle,8);
        poke<uint64_t>(by+cf::off::Chr_Handle,who);
        if(watch) (void)cf::countHit(*this,*watch,part,by,[&]{work();return 0;}); else work();
        // Only the hit that brings it down is noted, and only a hit or the mark does that: AP 0 alone does not.
        if(!alive()){falls(c);if(stood) poke<uint64_t>(c+0x310,who);}
    }
    // Where it is, and the copy of the update before. The body itself is somewhere else (`stands`): what is written to the
    // place without its marks is gone with the next update (fit-foes-2, 2026-12-23).
    mutable std::map<uintptr_t,mem::Vec3> stands;
    void place(uintptr_t c,mem::Vec3 p) const {stands[c]=p;poke(c+0x30000+coopplace::off::Now,p);poke(c+0x30000+mem::off::Phys_Position,p);}
    [[nodiscard]] mem::Vec3 place(uintptr_t c) const {return peek<mem::Vec3>(c+0x30000+coopplace::off::Now);}
    std::vector<uintptr_t> distant;           // the game updates them in every 30th frame only
    std::vector<uintptr_t> fresh;             // just out: not counted in for one frame (-1)
    mutable std::vector<uintptr_t> halfway;     // and brought down like that they never get to the end of their fall
    void falls(uintptr_t c) const {poke<uint8_t>(c+cf::off::Chr_Falls,uint8_t(peek<uint8_t>(c+cf::off::Chr_Falls)|1));}
    [[nodiscard]] bool down(uintptr_t c) const {return cf::fallen(*this,c);}
    void fell(uintptr_t c,uint32_t is) const {const auto state=peek<uint64_t>(peek<uint64_t>(c+cf::off::Chr_Behind)+cf::off::Behind_State);if(state) poke<uint32_t>(state+cf::off::State_Dead,is);}
    bool stuck=false,missing=false,slow=false;
    int32_t level=364;
    uint8_t* at(uintptr_t a,size_t n) const {
        auto i=blocks.upper_bound(a);
        if(i==blocks.begin()) return nullptr;
        --i;
        return a+n<=i->first+i->second.size()?i->second.data()+(a-i->first):nullptr;
    }
    // The private rows are real memory of this process.
    static bool own(uintptr_t a) {return a<0x7FF400000000 && a>0x10000 && a!=0x140000000 && (a<0x140000000||a>0x148000000);}
    bool read(uintptr_t a,void* out,size_t n) const noexcept override {
        if(const auto* p=at(a,n)){std::memcpy(out,p,n);return true;}
        if(!allowed(a,n)) return false;
        std::memcpy(out,reinterpret_cast<const void*>(a),n);
        return true;
    }
    bool write(uintptr_t a,const void* in,size_t n) const noexcept override {
        auto* p=a==refuse || (a>=base() && a<0x148000000)?nullptr:at(a,n);   // nothing into the program, as mem::ProcessMemory
        if(p){std::memcpy(p,in,n);++writes;}
        return p!=nullptr;
    }
    uintptr_t base() const noexcept override {return 0x140000000;}
    mutable std::vector<uintptr_t> rows; // private rows seen in records
    bool allowed(uintptr_t a,size_t n) const {
        for(auto r:rows) if(a>=r && a+n<=r+cf::kNpcRowSize) return true;
        return false;
    }
    void block(uintptr_t a,size_t n){blocks[a]=std::vector<uint8_t>(n);}
    template<class T> void poke(uintptr_t a,const T& v) const {auto* p=at(a,sizeof(T));CHECK(p);std::memcpy(p,&v,sizeof(T));}
    template<class T> T peek(uintptr_t a) const {T v{};CHECK(read(a,&v,sizeof(T)));return v;}

    Game(){
        block(base()+mem::rva::WorldChrMan,8);poke<uint64_t>(base()+mem::rva::WorldChrMan,wcm);
        block(base()+cf::rva::ParamRepository,8);poke<uint64_t>(base()+cf::rva::ParamRepository,repo);
        block(wcm,0xB000);block(creator,0x400);block(list,16*128);block(made,8*8);block(repo,0x5000);block(file,0x200);block(row,cf::kNpcRowSize);
        // Two sets: what the creator has made, inside WorldChrMan, and the enemies of the map.
        block(sets,(cf::kSets+0x38)*8);block(map,0x20);block(places,16*128);block(limits,0x200);
        poke<int32_t>(limits+cf::off::Limits_MoreSets,0x38);poke<uint64_t>(wcm+cf::off::WCM_Limits,limits);
        poke<uint64_t>(wcm+cf::off::WCM_Sets,sets);
        for(const auto& [n,set,room,to]:{std::tuple{cf::kCreatorSet,wcm+cf::off::WCM_CreatorSet,128,list},std::tuple{mapSet,map,128,places}}){
            poke<uint64_t>(sets+n*8ull,set);poke<int32_t>(set+cf::off::Set_Capacity,room);poke<uint64_t>(set+cf::off::Set_Places,to);
        }
        poke<uint64_t>(wcm+cf::off::WCM_MadeBegin,made);poke<uint64_t>(wcm+cf::off::WCM_MadeEnd,made);poke<uint64_t>(wcm+cf::off::WCM_MadeEnd+8,made+8*8);
        poke<uint64_t>(wcm+cf::off::WCM_Creator,creator);
        poke<uint64_t>(creator,base()+cf::rva::CreatorVtable);poke<uint8_t>(creator+cf::off::Cr_Idle,1);
        poke<int32_t>(creator+cf::off::Cr_Chara,77);poke<uint8_t>(creator+cf::off::Cr_Repeat,1);poke(creator+cf::off::Cr_Ring,3.f);
        poke<int32_t>(row+cf::off::Npc_StaggerRow,30200000);poke<int32_t>(row+cf::off::Npc_StaggerBonus,10);
        // One parameter file of three rows, found through three pointers.
        const auto entry=repo+0x1000,holder=repo+0x2000;
        poke<uint64_t>(repo+cf::kStaggerParam*72ull+0x88,entry);poke<uint64_t>(entry+0x80,holder);poke<uint64_t>(holder+0x80,file);
        poke<uint16_t>(file+0x0A,3);
        for(int i=0;i<3;++i){
            poke<int32_t>(file+0x40+i*24,30100000+i*100000);poke<int64_t>(file+0x48+i*24,0x100+i*0x30);
            poke<int32_t>(file+0x100+i*0x30+cf::off::Stagger_Full,i==1?level:1);
        }
    }
    // A parameter file with rows of 0x400 bytes; the first of them.
    uintptr_t params(uint32_t number,const std::vector<int32_t>& ids){
        const uintptr_t entry=0x7FF402000000+number*0x10000ull;
        block(entry,0x1000+ids.size()*0x400);
        poke<uint64_t>(repo+number*72ull+0x88,entry);poke<uint64_t>(entry+0x80,entry+0x100);poke<uint64_t>(entry+0x180,entry+0x200);
        poke<uint16_t>(entry+0x20A,uint16_t(ids.size()));
        for(size_t i=0;i<ids.size();++i){poke<int32_t>(entry+0x240+i*24,ids[i]);poke<int64_t>(entry+0x248+i*24,int64_t(0xE00+i*0x400));}
        return entry+0x1000;
    }
    // Placed by the mission and out, unless it is `made` by the creator. With a `chara` it is an AC.
    uintptr_t spawn(int32_t npc,int32_t think,int32_t model,int32_t ap,mem::Vec3 p,int32_t chara=-1,bool byCreator=false){
        const auto c=first+count*0x100000ull;
        const auto set=byCreator?cf::kCreatorSet:mapSet,place=byCreator?makes++:placed++;
        const auto cell=(byCreator?list:places)+place*16ull;
        block(c,0x5000);block(c+0x10000,0x400);block(c+0x20000,0x400);block(c+0x30000,0x300);block(c+0x40000,16);
        block(c+0x50000,0x100);block(c+0x60000,0x40);
        // Chr_Behind is Chr_ChrCtrl, and Behind_State its Ctrl_Model: both are below.
        const bool ac=chara>=0;
        poke<uint64_t>(c,base()+(ac?mem::rva::PlayerInsVtable:cf::rva::EnemyVtable));poke<uint64_t>(c+cf::off::Chr_Handle,0xFFFFFFFF10000000ull+(uint64_t(set)<<20)+place);
        poke(c+cf::off::Chr_NpcId,ac?0:npc);poke(c+cf::off::Chr_Model,model);poke<int32_t>(c+cf::off::Chr_Side,5);
        poke(c+cf::off::Chr_Team,cf::Team::Enemy1);
        poke<uint64_t>(c+cf::off::Chr_Place,cell);poke<uint64_t>(cell,c);poke<uint32_t>(cell+8,0x404);
        poke<uint64_t>(c+mem::off::Chr_ChrCtrl,c+0x50000);poke<uint64_t>(c+0x50000+cf::off::Ctrl_Model,c+0x60000);
        poke<uint64_t>(c+mem::off::Chr_Modules,c+0x10000);
        poke<uint64_t>(c+0x10000+mem::off::Mod_Data,c+0x20000);poke<uint64_t>(c+0x10000+mem::off::Mod_Physics,c+0x30000);
        poke<uint64_t>(c+0x20000,base()+cf::rva::DataVtable);
        poke<int32_t>(c+0x20000+cf::off::Data_ApBase,ap);this->place(c,p);
        poke(c+0x40000,npc);poke<uint64_t>(c+0x40008,row);
        if(ac){
            block(c+0x70000,0x3C0);poke<uint64_t>(c+cf::off::Ac_Ai,c+0x70000);poke(c+cf::off::Ac_Chara,chara);
            block(c+0xD0000,0x1690);poke<uint64_t>(c+cf::off::Ac_Pilot,c+0xD0000);poke<int32_t>(c+0xD0000+cf::off::Pilot_Chara,-1);poke<int32_t>(c+0xD0000+cf::off::Pilot_Id,10000000+int32_t(count)%40);poke(c+0x20000+cf::off::Data_Chara,chara);
            poke<uint64_t>(c+cf::off::Ac_NpcRecord,c+0x40000);
            // One of the creator's has no NpcParam there (fit-lead-probe-2 of 2026-12-27). What its record says has not been seen.
            poke(c+0x70000+cf::off::Ai_Npc,byCreator?0:npc);poke(c+0x70000+cf::off::Ai_Think,think);
        }else{poke<uint64_t>(c+cf::off::Enemy_NpcRecord,c+0x40000);poke<int32_t>(c+cf::off::Enemy_Think,think);}
        ++count;
        return c;
    }
    // One update of the game.
    void update(){
        auto& g=*this;
        // Both fields are the same while the game works, and 0 when it is told to stop (seen in the live runs).
        const auto state=g.peek<int32_t>(creator+cf::off::Cr_Next);
        g.poke<int32_t>(creator+cf::off::Cr_State,state);
        if(!state) g.poke<uint8_t>(creator+cf::off::Cr_Idle,1);
        auto go=[&](int32_t s){g.poke<int32_t>(creator+cf::off::Cr_Next,s);};
        if(state && !stuck){
            g.poke<uint8_t>(creator+cf::off::Cr_Idle,0);
            if(state==3 && !missing){
                CHECK(g.peek<float>(creator+cf::off::Cr_Timer)<0);
                // Deletes the last `count` entries of the list before creating.
                auto end=g.peek<uint64_t>(wcm+cf::off::WCM_MadeEnd);
                for(auto n=g.peek<int32_t>(creator+cf::off::Cr_Count);n>0 && end>made;--n){
                    end-=8;
                    const auto c=g.peek<uint64_t>(end);
                    if(removing) removing(c);
                    unsigned found=0;
                    for(unsigned i=0;i<128;++i) if(g.peek<uint64_t>(list+i*16ull)==c){g.poke<uint64_t>(list+i*16ull,0);++found;}
                    CHECK(found==1);
                    for(const auto off:{0ull,0x10000ull,0x20000ull,0x30000ull,0x40000ull,0x50000ull,0x60000ull,0x70000ull,0xA0000ull,0xB0000ull,0xD0000ull}) blocks.erase(c+off);
                    removed.push_back(c);
                    g.poke<uint64_t>(wcm+cf::off::WCM_MadeEnd,end);
                }
                const auto model=g.peek<int32_t>(creator+cf::off::Cr_Model)+1;
                g.poke<int32_t>(creator+cf::off::Cr_Model,model);
                if(model<=cf::kLastModel) go(1);     // else it looks for the next one, for ever
            }else if(state==1) go(2);
            else if(state==2 && !slow){
                CHECK(g.peek<uint8_t>(creator+cf::off::Cr_UsePosition)==1 && g.peek<int32_t>(creator+cf::off::Cr_Count)==1);
                const auto p=g.peek<mem::Vec3>(creator+cf::off::Cr_Position);
                const auto c=spawn(g.peek<int32_t>(creator+cf::off::Cr_Npc),g.peek<int32_t>(creator+cf::off::Cr_Think),
                                   g.peek<int32_t>(creator+cf::off::Cr_Model),470,p,g.peek<int32_t>(creator+cf::off::Cr_Chara),true);
                const auto end=g.peek<uint64_t>(wcm+cf::off::WCM_MadeEnd);
                g.poke<uint64_t>(end,c);g.poke<uint64_t>(wcm+cf::off::WCM_MadeEnd,end+8);
                go(0);g.poke<int32_t>(creator+cf::off::Cr_State,0);g.poke<uint8_t>(creator+cf::off::Cr_Idle,1);
            }
        }
        // The maximum follows the base value from the second update on.
        for(unsigned i=0;i<count;++i){
            const auto d=first+i*0x100000ull+0x20000;
            if(std::find(removed.begin(),removed.end(),first+i*0x100000ull)!=removed.end()) continue;
            const auto id=first+i*0x100000ull;
            // The physics: a place with its marks is taken, any other is written over; the place of before is a copy.
            if(g.peek<uint16_t>(id+0x30000+coopplace::off::Marks)==0x0101) g.stands[id]=g.place(id); else g.poke(id+0x30000+coopplace::off::Now,g.stands[id]);
            g.poke(id+0x30000+mem::off::Phys_Position,g.place(id));g.poke<uint16_t>(id+0x30000+coopplace::off::Marks,0);
            // Its own update: who is marked goes down (0x140746B30). Whole again in another form, it is up again.
            const bool rare=g.peek<int32_t>(id+cf::off::Chr_Thinned)!=0;
            if(const auto more=g.peek<int32_t>(id+cf::off::Chr_EveryFrame);more>0 && !distant.empty()) g.poke<int32_t>(id+cf::off::Chr_EveryFrame,more-1);
            if(std::erase(fresh,id)) g.poke<int32_t>(id+cf::off::Chr_Thinned,-1);
            else if(!distant.empty()) g.poke<int32_t>(id+cf::off::Chr_Thinned,std::find(distant.begin(),distant.end(),id)!=distant.end() && g.peek<int32_t>(id+cf::off::Chr_EveryFrame)<=0?30:0);
            if(g.peek<uint8_t>(id+cf::off::Chr_Falls)&1 && rare && std::find(halfway.begin(),halfway.end(),id)==halfway.end()) halfway.push_back(id);
            if(const auto ends=g.peek<uint8_t>(id+cf::off::Chr_Ends);ends&0x40){
                g.poke<uint8_t>(id+cf::off::Chr_Ends,uint8_t(ends&~0x40));g.poke<uint8_t>(id+cf::off::Chr_Falls,0);std::erase(halfway,id);
                g.poke<int32_t>(d+cf::off::Data_Ap,0);g.fell(id,1);
            }
            if(std::find(halfway.begin(),halfway.end(),id)!=halfway.end()) continue;
            if(const auto marks=g.peek<uint8_t>(id+cf::off::Chr_Falls);marks&1){
                g.poke<uint8_t>(id+cf::off::Chr_Falls,uint8_t(marks&~1));
                g.poke<int32_t>(d+cf::off::Data_Ap,0);g.fell(id,1);
            }else if(g.peek<int32_t>(d+cf::off::Data_Ap)>0) g.fell(id,0);
            if(++age[id]<2) continue;
            const bool ac=ofParts && g.peek<uint64_t>(id)==base()+mem::rva::PlayerInsVtable;
            if(ac && bare && g.peek<int32_t>(d+cf::off::Data_Ap)>0) if(auto& n=worn[id];(n=cf::active(g,id)?n+1:0)<=6){
                for(const auto o:{cf::off::Data_ApBase,cf::off::Data_ApMax,cf::off::Data_Ap}) g.poke<int32_t>(d+o,n<6?bare:g.mostOf(id));
                continue;
            }
            if(ac) g.poke<int32_t>(d+cf::off::Data_ApBase,g.mostOf(id));
            const auto base_=g.peek<int32_t>(d+cf::off::Data_ApBase),top=g.peek<int32_t>(d+cf::off::Data_ApMax);
            // By 0x14082AEC0 an AC gets no AP with a new most, but when it is made: it is only cut down to it. The rest of its update is not known.
            if(ac && top && !(gives && base_>top)){g.poke<int32_t>(d+cf::off::Data_ApMax,base_);g.poke<int32_t>(d+cf::off::Data_Ap,std::min(g.peek<int32_t>(d+cf::off::Data_Ap),base_));}
            else if(base_!=top){g.poke<int32_t>(d+cf::off::Data_Ap,g.peek<int32_t>(d+cf::off::Data_Ap)+base_-top);g.poke<int32_t>(d+cf::off::Data_ApMax,base_);}
            const auto r=g.peek<uint64_t>(first+i*0x100000ull+0x40008);
            if(r!=row && std::find(rows.begin(),rows.end(),r)==rows.end()) rows.push_back(r);
        }
    }
    std::map<uintptr_t,int> age;
    std::vector<uint8_t> fields() const {
        std::vector<uint8_t> v(0x400);
        CHECK(read(creator,v.data(),v.size()));
        return v;
    }
};
}
