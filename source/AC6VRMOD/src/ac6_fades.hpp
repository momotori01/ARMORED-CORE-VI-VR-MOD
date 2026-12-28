#pragma once
// Things close to the camera thin out to a mesh of dots in AC6 1.09 (the "near dither"): the game's camera flies behind
// the AC, and whatever comes between them must not hide it. Seen from inside the core that is wrong: the mesh differs
// between the two eyes and flickers, and enemies and buildings are half gone up to 35 m away.
//
// How the game does it (docs/core_hide.md): a table of 46 rows {u32 id; f32 a0,a1,near0,near1,x}, the vector at
// [[exe+0x4E1AD40]+0x58]+0x1050 (the same manager as [[exe+0x4F71C70]+0xD5F0]). A draw record names its row (0: none).
// Whole from near1 metres on, thinner down to near0; x (0 or .5) is what is left between a1 and near0, and nothing is
// left below a0 (the part below near0 is read from the numbers, not from the shader).
//   1, 2, 102, 104   whole from 18..35 m, nothing below 15..20 m    34       half gone from 40 m
//   100, 101         characters, whole from 1.8 and 6 m             1000+n   whole from 1.5 m
//   10..60 but 34    from 400..2500 m: not about being near, never touched
//
// While the seat is the view, every near row that starts beyond kWhole becomes: whole from kWhole on, gone below kGone.
// So a thing that gets as far as the pilot (a crane, a wall, an enemy) is still cleared away and cannot fill the view
// with its inside. a0, a1 and x stay the game's.
//
// Rules, as in ac6_parts.hpp: only from a game thread (the camera write hook); the chain is looked up again every time;
// any doubt means no write; a number is replaced only while it is still the one just read; a table the game has built
// anew is taken up again, and the old memory is never touched.
#include "ac6_parts.hpp"
#include <bit>
#include <utility>

namespace ac6::parts {
class WorldFades {
public:
    static constexpr float kGone=.8f,kWhole=1.f,kFarthest=60.f;
    static constexpr uint32_t kOwner=0x4E1AD40,kManager=0x58,kOwner2=0x4F71C70,kManager2=0xD5F0,kBegin=0x1050;
    static constexpr unsigned kRows=96; // 1.09 has 46
    struct Row {uint32_t id;float a0,a1,near0,near1,x;};
    static_assert(sizeof(Row)==0x18);

    // Any thread. While false, apply() only gives back. Default true.
    void allow(bool on) noexcept {allowed_.store(on,std::memory_order_relaxed);}
    [[nodiscard]] bool allowed() const noexcept {return allowed_.load(std::memory_order_relaxed);}
    // As CoreSwitch::linger. Set once before use.
    void linger(unsigned writes) noexcept {linger_=writes;}
    // Game thread, before apply(): row `id` is gone below near0, whole from near1, and nothing is left between (x=0). 0: as the others.
    void own(uint32_t id,float near0=0,float near1=0) noexcept {own_=near0>=0 && near1>near0 && near1<=kFarthest?Own{id,near0,near1}:Own{};}

    // Game thread, once per camera write. want: the camera written now is the seat inside the player's own core.
    //   hidden      rows were changed by this call         held       still changed, nothing to do
    //   reasserted  the game had set or built rows again   restored   the game's numbers are back
    //   foreign     no row is ours to change               unresolved the table cannot be identified now: kept
    Step apply(const mem::Memory& m,bool want) noexcept {
        const bool on=allowed();
        want=want && on;
        if(!want && !held_) return Step::idle; // the ordinary case costs nothing
        if(!supported_) supported_=mem::supported(m)?1:2;
        if(supported_!=1) return Step::unsupported;
        if(want) misses_=0;
        else if(on && misses_<linger_){++misses_;return Step::held;}
        else misses_=0;
        Row now[kRows];
        const auto [begin,count]=table(m,now);
        if(!begin) return Step::unresolved;
        const bool fresh=!held_;
        unsigned changed=0;
        bool refused=false;
        for(unsigned i=0;i<count;++i){
            const auto& r=now[i];
            const auto at0=begin+i*sizeof(Row)+12,at1=at0+4,atX=at0+8;
            auto* h=find(r.id);
            const bool our0=h && same(r.near0,h->put0),our1=h && same(r.near1,h->put1);
            if(!want){
                if(!h) continue;
                // So near0 is never above near1: the higher one first on the way up, the lower one on the way down. A number the
                // game has set meanwhile stays.
                refused|=x(m,atX,r,*h,false)==Change::refused;
                const float to0=our0?h->near0:r.near0,to1=our1?h->near1:r.near1;
                if(to0>to1){
                    if(our1) refused|=put(m,at1,r.near1,h->near1)==Change::refused;
                    continue;
                }
                refused|=both(m,at0,at1,r,to0,to1)==Change::refused;
                continue;
            }
            const bool mine=own_.near1>0 && own_.id==r.id;
            const float goal0=mine?own_.near0:kGone,goal1=mine?own_.near1:kWhole;
            if(our0 && our1){
                // Ours already, and only the distance is another one (or the row is back with the others).
                auto step=both(m,at0,at1,r,goal0,goal1);
                if(step==Change::done){h->put0=goal0;h->put1=goal1;step=x(m,atX,r,*h,mine);}
                refused|=step==Change::refused;
                continue;
            }
            if(!our1 && !(r.near1>kWhole && r.near1<=kFarthest)) continue;
            if(!h){
                if(held_==kRows) continue;
                h=&table_[held_++];
                *h={r.id,r.near0,r.near1};
            }
            // What the game wants now is what it gets back. near0 first, for the same reason.
            auto step=Change::done;
            if(!our0){h->near0=r.near0;step=put(m,at0,r.near0,kGone);if(step==Change::done) h->put0=kGone;}
            else if(!same(h->put0,kGone)){step=put(m,at0,r.near0,kGone);if(step==Change::done) h->put0=kGone;}
            if(!our1){h->near1=r.near1;if(step==Change::done) step=put(m,at1,r.near1,kWhole);if(step==Change::done) h->put1=kWhole;}
            else if(!same(h->put1,kWhole) && step==Change::done){step=put(m,at1,r.near1,kWhole);if(step==Change::done) h->put1=kWhole;}
            refused|=step==Change::refused;
            ++changed;
        }
        if(!want) held_=0;
        if(refused) return Step::refused;
        if(!want) return Step::restored;
        if(!held_) return Step::foreign;
        return !changed?Step::held:fresh?Step::hidden:Step::reasserted;
    }
    [[nodiscard]] bool holding() const noexcept {return held_!=0;}
    [[nodiscard]] unsigned held() const noexcept {return held_;}

    // The table as the draw code finds it, or {0,0}. Everything about it has to look as it should.
    static std::pair<uintptr_t,unsigned> table(const mem::Memory& m,Row (&out)[kRows]) noexcept {
        uintptr_t owner{},manager{},owner2{},manager2{},span[2]{};
        if(!mem::get(m,m.base()+kOwner,owner) || !owner || !mem::get(m,owner+kManager,manager) || !manager ||
           !mem::get(m,m.base()+kOwner2,owner2) || !owner2 || !mem::get(m,owner2+kManager2,manager2) || manager!=manager2 ||
           !m.read(manager+kBegin,span,sizeof(span)) || (span[0]&3) || span[1]<=span[0]) return {};
        const auto bytes=span[1]-span[0];
        if(bytes%sizeof(Row) || bytes>sizeof(out) || !m.read(span[0],out,size_t(bytes))) return {};
        const auto count=unsigned(bytes/sizeof(Row));
        for(unsigned i=0;i<count;++i){
            const auto& r=out[i];
            if(!r.id || r.id>0xFFFF || (i && r.id<=out[i-1].id)) return {};
            for(float v:{r.a0,r.a1,r.near0,r.near1,r.x}) if(!(v>=0 && v<=1e6f)) return {};
            if(r.a0>r.a1 || r.near0>r.near1 || r.x>1) return {};
        }
        return {span[0],count};
    }
private:
    // The game's numbers, to give back, and what stands there instead (kGone and kWhole but for a row of our own).
    struct Held {uint32_t id;float near0,near1,put0{kGone},put1{kWhole},x{};bool noX{};};
    struct Own {uint32_t id{};float near0{},near1{};};
    static bool same(float a,float b) noexcept {return std::bit_cast<uint32_t>(a)==std::bit_cast<uint32_t>(b);}
    static Change put(const mem::Memory& m,uintptr_t at,float was,float now) noexcept {
        return change(m,at,std::bit_cast<uint32_t>(was),std::bit_cast<uint32_t>(now));
    }
    // Both numbers of a row that stand as `r` says, in the order that keeps near0 below near1.
    static Change both(const mem::Memory& m,uintptr_t at0,uintptr_t at1,const Row& r,float to0,float to1) noexcept {
        const auto one=[&](uintptr_t at,float was,float now){return same(was,now)?Change::done:put(m,at,was,now);};
        if(to0<=r.near1){
            const auto step=one(at0,r.near0,to0);
            return step==Change::done?one(at1,r.near1,to1):step;
        }
        const auto step=one(at1,r.near1,to1);
        return step==Change::done?one(at0,r.near0,to0):step;
    }
    // What is left below near0: nothing while the row is our own.
    static Change x(const mem::Memory& m,uintptr_t at,const Row& r,Held& h,bool none) noexcept {
        if(none){
            if(h.noX && same(r.x,0)) return Change::done;
            h.x=r.x; // the game's, also when it has set the row again
        }else{
            if(!h.noX) return Change::done;
            if(!same(r.x,0)){h.noX=false;return Change::done;} // the game has set it meanwhile
        }
        const float to=none?0.f:h.x;
        const auto step=same(r.x,to)?Change::done:put(m,at,r.x,to);
        if(step==Change::done) h.noX=none;
        return step;
    }
    Held* find(uint32_t id) noexcept {
        for(unsigned i=0;i<held_;++i) if(table_[i].id==id) return &table_[i];
        return nullptr;
    }
    std::atomic<bool> allowed_{true};
    Held table_[kRows]{};
    Own own_{};
    unsigned held_{},linger_{},misses_{};
    unsigned char supported_{}; // 0 unknown, 1 yes, 2 no
};
} // namespace ac6::parts
